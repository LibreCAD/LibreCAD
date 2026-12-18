# SPDX-License-Identifier: GPL-2.0-or-later
"""Update stable LibreCAD via the Microsoft Store submission API, always by exact ID."""

import hashlib
import http.client
import io
import json
import os
from pathlib import Path
import re
import sys
import time
from urllib.parse import parse_qs, urlencode, urlsplit
from uuid import UUID
import zipfile

PRODUCT = "9P5HJRNLTNKR"
HOST = "manage.devcenter.microsoft.com"


class StoreError(RuntimeError):
    """Only messages constructed here are suitable for public logs."""


def require(condition, message):
    if not condition:
        raise StoreError(message)


def request(host, method, path, body, headers):
    # No redirects, automatic retries or logging of responses and signed URLs.
    conn = http.client.HTTPSConnection(host, timeout=180)
    try:
        conn.request(method, path, body, headers)
        response = conn.getresponse()
        if response.status in (408, 429, 500, 502, 503, 504):
            raise OSError("Transient HTTP failure")
        require(200 <= response.status < 300, f"{method} failed with HTTP {response.status}")
        raw = response.read()
        return json.loads(raw) if raw else {}
    finally:
        conn.close()


def store_client():
    tenant = UUID(os.environ["AZURE_AD_TENANT_ID"])
    form = urlencode({
        "grant_type": "client_credentials",
        "client_id": os.environ["AZURE_AD_APPLICATION_CLIENT_ID"],
        "client_secret": os.environ["AZURE_AD_APPLICATION_SECRET"],
        "resource": f"https://{HOST}",
    })
    token = request("login.microsoftonline.com", "POST", f"/{tenant}/oauth2/token", form,
                    {"Content-Type": "application/x-www-form-urlencoded"})["access_token"]

    def api(method, suffix, data=None):
        path = f"/v1.0/my/applications/{PRODUCT}{suffix}"
        headers = {"Authorization": f"Bearer {token}", "Content-Type": "application/json"}
        body = json.dumps(data).encode() if data is not None else None
        # Retry transient reads only. A lost write response is ambiguous.
        for delay in (5, 15) if method == "GET" else ():
            try:
                return request(HOST, method, path, body, headers)
            except (OSError, http.client.HTTPException):
                time.sleep(delay)
        print(method, path, flush=True)
        return request(HOST, method, path, body, headers)
    return api


def upload_blob(url, archive):
    # Use only the upload grant returned by the Store. Never forward the API token.
    blob = urlsplit(url)
    require(blob.scheme == "https" and re.fullmatch(r"[a-z0-9]+\.blob\.core\.windows\.net", blob.netloc)
            and blob.query, "Invalid Store upload destination")
    # Older SAS versions default to a 64 MiB Put Blob limit. Keep the signature intact.
    path = f"{blob.path}?{blob.query}"
    if "api-version" not in parse_qs(blob.query):
        path += "&api-version=2021-12-02"
    request(blob.netloc, "PUT", path, archive,
            {"x-ms-blob-type": "BlockBlob", "Content-Type": "application/zip"})


def report(message):
    print(message, flush=True)
    if os.getenv("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as summary:
            print(message, file=summary, end="\n\n")


def submission_id(record):
    value = record.get("id") if isinstance(record, dict) else None
    require(isinstance(value, str) and re.fullmatch(r"[0-9]+", value), "Missing or invalid submission ID")
    return value


def queue(api):
    app = api("GET", "")
    require(app["id"] == PRODUCT and app["packageIdentityName"] == "LibreCAD.LibreCAD"
            and app["publisherName"] == os.environ["PUBLISHER"], "Unexpected Store product")
    pending = app.get("pendingApplicationSubmission")
    return (submission_id(app.get("lastPublishedApplicationSubmission")),
            None if pending is None else submission_id(pending))


def check_queue(api, published, expected, *, previous=None, after_write=False):
    # Allow the app record to catch up after DELETE and POST only.
    for delay in ((0, 3, 10, 20) if after_write else (0,)):
        if delay:
            time.sleep(delay)
        last, current = queue(api)
        require(last == published, "The published submission changed")
        if current == expected:
            return
        if current != previous:
            break
    raise StoreError("The pending submission changed. Check Partner Center.")


def submission(api, ident, state=None):
    record = api("GET", f"/submissions/{ident}")
    require(submission_id(record) == ident and (state is None or record["status"] == state),
            f"Could not verify submission {ident}")
    return record


def report_details(result):
    # The API may disclose private links in messages and certification reports.
    details = result.get("statusDetails") or {}
    for kind in ("errors", "warnings"):
        for item in details.get(kind) or []:
            code = item.get("code")
            if isinstance(code, str) and re.fullmatch(r"[A-Za-z0-9_.-]{1,80}", code):
                report(f"Store {kind[:-1]} code {code}.")
            if "InvalidPricingAvailabilitySettings" in str(item.get("details")):
                report("The Store reported InvalidPricingAvailabilitySettings.")
    if result["status"].endswith("Failed") and not details.get("errors"):
        report("No error codes returned. Check this submission in Partner Center.")


def status(api, ident):
    result = api("GET", f"/submissions/{ident}/status")
    state = result["status"]
    require(re.fullmatch(r"[A-Za-z]{1,64}", state), "Invalid Store status")
    if state.endswith("Failed") or state == "Canceled":
        report_details(result)
    return state


def describe(ident, state):
    url = f"https://partner.microsoft.com/dashboard/products/{PRODUCT}/submissions/{ident}"
    report(f"Submission [{ident}]({url}) is {state}.")


def version(value):
    require(isinstance(value, str) and re.fullmatch(r"[0-9]{1,5}(\.[0-9]{1,5}){3}", value),
            "Missing or invalid package version")
    parts = tuple(map(int, value.split(".")))
    require(max(parts) <= 65535, "Invalid package version")
    return parts


def previous_package(record):
    packages = record["applicationPackages"]
    require(len(packages) == 1 and packages[0]["fileStatus"] == "Uploaded"
            and packages[0]["fileName"].endswith(".msixupload"), "Unexpected published package")
    require(record["targetPublishMode"] == "Immediate", "Unexpected publishing mode")
    # Retain the stable channel's explicit Free override for missing or unusable Base pricing.
    require((record.get("pricing") or {}).get("priceId") in (None, "", "Base", "Free"),
            "Unexpected Store price")
    return packages[0]


COMMITTING = ("PendingCommit", "CommitStarted")
ACCEPTED = ("PreProcessing", "Certification", "Release", "PendingPublication", "Publishing")


def verify_failed(api, ident, previous):
    failed = submission(api, ident, "CommitFailed")
    if (failed.get("statusDetails") or {}).get("errors"):
        report_details(failed)
    for key in ("targetPublishMode", "visibility", "notesForCertification"):
        require(failed.get(key) == previous.get(key), "Unexpected changes in the failed submission")
    require(failed["applicationPackages"] and all(
        re.fullmatch(r"LibreCAD-2\.2\.[0-9]+\.0-windows\.msixupload", p["fileName"])
        for p in failed["applicationPackages"]), "Unexpected failed package")
    for package in failed["applicationPackages"]:
        report(f"Package listed on failed submission {ident} is {package['fileName']}.")


def monitor(api, ident, target=None):
    # After committing, wait for the exact draft to advance. Subsequent runs
    # observe it once. Never fall back to the last published submission.
    deadline = time.monotonic() + 45 * 60
    while True:
        state = status(api, ident)
        if not target or state not in COMMITTING or time.monotonic() >= deadline:
            break
        print(f"Submission {ident} is {state}", flush=True)
        time.sleep(30)
    describe(ident, state)
    if state == "Published":
        require(queue(api)[0] == ident, "The current publication has a different ID")
        packages = submission(api, ident, state)["applicationPackages"]
        require(packages and all(p.get("fileStatus") == "Uploaded" for p in packages),
                "Missing published packages")
        versions = [p.get("version") for p in packages]
        for value in versions:
            version(value)
        require(not target or versions == [target], "Published package does not match the submitted version")
        report("Published versions " + ", ".join(versions))
    elif state in COMMITTING and target:
        raise StoreError("Commit is still unconfirmed. Inspect this ID before retrying.")
    elif state == "PendingCommit":
        raise StoreError("This draft has not been committed. Inspect it in Partner Center.")
    elif state == "CommitFailed":
        # The failure can arrive days after the upload. Diagnose the original
        # submission even when this run selected a newer package.
        published, pending = queue(api)
        require(pending == ident and pending != published, "This is not the current failed submission")
        previous = submission(api, published, "Published")
        current = previous_package(previous)["version"]
        version(current)
        report(f"Last published version {current} from submission {published}.")
        verify_failed(api, ident, previous)
        report("The failed submission passed the read-only replacement checks.")
        raise StoreError("Review the Store errors before using replace_failed.")
    else:
        require(state in ACCEPTED + COMMITTING, "Unexpected or failed submission. Check Partner Center.")
        report("Publication is pending.")


def submit(api, package, target, replace_id=None, digest=None, *, no_commit=False):
    published, pending = queue(api)
    if replace_id:
        require(pending == replace_id and pending != published, "The requested submission is not pending")
        require(hashlib.sha256(package).hexdigest() == digest, "Unexpected MSIX upload digest")
    elif pending:
        report(f"Did not upload {target}. The Store already has pending submission {pending}.")
        monitor(api, pending)
        return

    previous = submission(api, published, "Published")
    packages = previous["applicationPackages"]
    require(packages, "Missing published package versions")
    if max(version(p.get("version")) for p in packages) >= version(target):
        require(not replace_id, "Replacement must be newer than the published packages")
        report(f"Package {target} is already published or older. No changes made.")
        return

    old = previous_package(previous)
    filename = f"LibreCAD-{target}-windows.msixupload"
    archive = io.BytesIO()
    with zipfile.ZipFile(archive, "w") as bundle:
        bundle.writestr(filename, package)

    if replace_id:
        verify_failed(api, replace_id, previous)
        # The API has no conditional DELETE. Recheck ownership and the exact
        # ID's live status immediately before the only allowed deletion.
        check_queue(api, published, replace_id)
        require(status(api, replace_id) == "CommitFailed", "Submission is no longer CommitFailed")
        api("DELETE", f"/submissions/{replace_id}")

    check_queue(api, published, None, previous=replace_id, after_write=bool(replace_id))
    draft = api("POST", "/submissions")
    new_id = submission_id(draft)
    require(new_id not in (published, replace_id) and draft["status"] == "PendingCommit",
            "Unexpected new submission")
    describe(new_id, "PendingCommit")
    path = f"/submissions/{new_id}"
    check_queue(api, published, new_id, after_write=True)
    cloned = previous_package(draft)
    require(cloned["version"] == old["version"] and cloned["fileName"] == old["fileName"],
            "The cloned package differs from the current publication")
    draft["pricing"] = {**(draft.get("pricing") or {}), "priceId": "Free"}
    draft["applicationPackages"] = [
        {**cloned, "fileStatus": "PendingDelete"},
        {"fileName": filename, "fileStatus": "PendingUpload",
         "minimumDirectXVersion": "None", "minimumSystemRam": "None"},
    ]
    updated = api("PUT", path, draft)
    require(submission_id(updated) == new_id and updated["status"] == "PendingCommit"
            and updated["targetPublishMode"] == "Immediate"
            and [(p["fileName"], p["fileStatus"]) for p in updated["applicationPackages"]
                 if p["fileStatus"] != "PendingDelete"] == [(filename, "PendingUpload")],
            "Unexpected draft update")
    upload_blob(updated.get("fileUploadUrl") or draft["fileUploadUrl"], archive.getvalue())
    check_queue(api, published, new_id)
    if no_commit:
        report(f"Uploaded {filename} to draft {new_id}. Commit it separately.")
        return
    result = api("POST", path + "/commit")
    require(result["status"] == "CommitStarted", "Unexpected commit response")
    monitor(api, new_id, target)


def main():
    mode = os.environ["OPERATION"]
    require(os.environ["MICROSOFT_STORE_PRODUCT_ID"] == PRODUCT
            and os.environ["IDENTITY_NAME"] == "LibreCAD.LibreCAD", "Expected the stable Store product")
    require(os.environ["GITHUB_REPOSITORY"] == "LibreCAD/LibreCAD"
            and os.environ["GITHUB_REF"] == "refs/heads/2.2.1", "Expected the LibreCAD stable branch")
    ident = os.getenv("SUBMISSION_ID")
    event = os.environ["GITHUB_EVENT_NAME"]
    no_commit = os.getenv("NO_COMMIT", "").lower() == "true"
    require(not no_commit or mode == "submit", "Only manual submissions can leave drafts")
    if mode in ("inspect", "replace_failed"):
        require(event == "workflow_dispatch" and re.fullmatch(r"[0-9]+", ident or ""),
                "Specify an exact submission ID in a manual dispatch")
        if mode == "inspect":
            api = store_client()
            queue(api)
            monitor(api, ident)
            return
        require(os.environ["GITHUB_RUN_ATTEMPT"] == "1", "Use a fresh replacement dispatch")
    else:
        require(not ident and (event, mode) in (("push", "automatic"), ("workflow_dispatch", "submit")),
                "Unexpected stable submission operation")

    run = os.environ["RUN_ID"]
    require(re.fullmatch(r"[0-9]+", run), "Invalid build ID")
    if event == "push":
        require(run == os.environ["GITHUB_RUN_ID"], "Expected the calling stable build")
    target = os.environ["package_version"]
    version(target)
    path = Path(os.environ["upload_path"])
    require(path.name == f"LibreCAD-{target}-windows.msixupload", "Package name and manifest differ")
    package = path.read_bytes()
    digest = hashlib.sha256(package).hexdigest()
    require(path.with_suffix(".msixupload.sha256").read_text(encoding="ascii").strip() == f"{digest}  {path.name}",
            "Incorrect upload checksum")
    report(f"Build [{run}](https://github.com/LibreCAD/LibreCAD/actions/runs/{run}), LibreCAD {target}.")
    submit(store_client(), package, target, ident, os.getenv("EXPECTED_SHA256", "").lower(),
           no_commit=no_commit)


if __name__ == "__main__":
    try:
        main()
    except StoreError as error:
        sys.exit(str(error))
    except Exception as error:
        # Transport and parsing exceptions can include private URLs or response text.
        sys.exit(f"Submission stopped ({type(error).__name__}). Check the Store before retrying.")

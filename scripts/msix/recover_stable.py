# SPDX-License-Identifier: GPL-2.0-or-later
"""One-time recovery of the failed LibreCAD 2.2.4227.0 Store submission."""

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
PUBLISHER = "CN=7E5C8E6C-000B-46CC-8154-5024CC7F2AB6"
FAILED = "1152921505702705672"
PUBLISHED = "1152921505702689433"
PREVIOUS = "2.2.4195.0"
VERSION = "2.2.4249.0"
FILENAME = f"LibreCAD-{VERSION}-windows.msixupload"
DIGEST = "d866ac2e867a9805dc028282cedb3b35bd639bb7ab57324ef6054875839f1e4f"
HOST = "manage.devcenter.microsoft.com"


class RecoveryError(RuntimeError):
    """Only messages constructed here are suitable for public logs."""


def require(condition, message):
    if not condition:
        raise RecoveryError(message)


def request(host, method, path, body, headers):
    # No redirects, automatic retries or logging of responses and signed URLs.
    conn = http.client.HTTPSConnection(host, timeout=180)
    try:
        conn.request(method, path, body, headers)
        response = conn.getresponse()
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
        print(method, f"/applications/{PRODUCT}{suffix}", flush=True)
        return request(HOST, method, f"/v1.0/my/applications/{PRODUCT}{suffix}",
                       json.dumps(data).encode() if data is not None else None,
                       {"Authorization": f"Bearer {token}", "Content-Type": "application/json"})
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


def product(api):
    app = api("GET", "")
    require(app["id"] == PRODUCT and app["packageIdentityName"] == "LibreCAD.LibreCAD"
            and app["publisherName"] == PUBLISHER, "Unexpected Store product")
    return app


def check_queue(api, expected, *, after_write=False):
    # Allow the app record to catch up after a delete or create. Never retry a write.
    for delay in ([0, 3, 10, 20] if after_write else [0]):
        if delay:
            time.sleep(delay)
        app = product(api)
        require(app["lastPublishedApplicationSubmission"]["id"] == PUBLISHED,
                "The published submission has changed")
        pending = app.get("pendingApplicationSubmission")
        if pending is not None:
            require(isinstance(pending.get("id"), str) and pending["id"], "Invalid pending submission")
        current = None if pending is None else pending["id"]
        if current == expected:
            return
        if current != (FAILED if expected is None else None):
            break
    raise RecoveryError("Unexpected pending submission. Check Partner Center.")


def status(api, submission):
    result = api("GET", f"/submissions/{submission}/status")
    state = result["status"]
    require(re.fullmatch(r"[A-Za-z]{1,64}", state), "Invalid Store status")
    print(f"Submission {submission} is {state}", flush=True)
    for error in (result.get("statusDetails") or {}).get("errors") or []:
        code = error.get("code")
        if isinstance(code, str) and re.fullmatch(r"[A-Za-z0-9_.-]{1,80}", code):
            print("Store error code", code)
    return state


def previous_package(record):
    packages = record["applicationPackages"]
    require(len(packages) == 1 and packages[0]["version"] == PREVIOUS
            and packages[0]["fileName"] == f"LibreCAD-{PREVIOUS}-windows.msixupload"
            and packages[0]["fileStatus"] == "Uploaded", "Unexpected published package")
    require(record["targetPublishMode"] == "Immediate", "Unexpected publishing mode")
    require((record.get("pricing") or {}).get("priceId") in (None, "", "Free"),
            "Unexpected Store price")
    return packages[0]


def inspect_failed(api):
    check_queue(api, FAILED)
    published = api("GET", f"/submissions/{PUBLISHED}")
    require(published["id"] == PUBLISHED and published["status"] == "Published",
            "Could not verify the previous publication")
    previous_package(published)
    failed = api("GET", f"/submissions/{FAILED}")
    require(failed["id"] == FAILED and failed["status"] == "CommitFailed",
            "The failed submission has changed")
    expected = {f"LibreCAD-{PREVIOUS}-windows.msixupload", "LibreCAD-2.2.4227.0-windows.msixupload"}
    require(failed["applicationPackages"] and all(p["fileName"] in expected
            for p in failed["applicationPackages"]), "Unexpected draft package")
    for key in ("targetPublishMode", "visibility", "notesForCertification"):
        require(failed.get(key) == published.get(key), "Unexpected changes in the failed submission")
    # The last two reads before DELETE check ownership and the exact ID's live status.
    check_queue(api, FAILED)
    require(status(api, FAILED) == "CommitFailed", "Submission is no longer CommitFailed")


def recover(api, package, upload):
    require(hashlib.sha256(package).hexdigest() == DIGEST, "Unexpected MSIX upload digest")
    archive = io.BytesIO()
    with zipfile.ZipFile(archive, "w") as bundle:
        bundle.writestr(FILENAME, package)

    inspect_failed(api)
    # Never use msstore publish here. It can delete a different pending submission.
    api("DELETE", f"/submissions/{FAILED}")
    check_queue(api, None, after_write=True)
    draft = api("POST", "/submissions")
    new_id = draft["id"]
    require(re.fullmatch(r"[0-9]+", new_id) and new_id not in (PUBLISHED, FAILED)
            and draft["status"] == "PendingCommit", "Unexpected new submission")
    print(f"Created submission {new_id} for {VERSION}", flush=True)
    path = f"/submissions/{new_id}"
    check_queue(api, new_id, after_write=True)
    old = previous_package(draft)
    # Keep the published settings, including free pricing as in the stable workflow.
    pricing = draft.get("pricing") or {}
    draft["pricing"] = {**pricing, "priceId": "Free"}
    draft["applicationPackages"] = [
        {**old, "fileStatus": "PendingDelete"},
        {"fileName": FILENAME, "fileStatus": "PendingUpload",
         "minimumDirectXVersion": "None", "minimumSystemRam": "None"},
    ]
    updated = api("PUT", path, draft)
    require(updated["id"] == new_id and updated["status"] == "PendingCommit"
            and [p["fileName"] for p in updated["applicationPackages"]
                 if p["fileStatus"] == "PendingUpload"] == [FILENAME], "Unexpected draft update")
    upload(updated.get("fileUploadUrl") or draft["fileUploadUrl"], archive.getvalue())
    check_queue(api, new_id)
    result = api("POST", path + "/commit")
    require(result["status"] == "CommitStarted", "Unexpected commit response")
    return new_id


def monitor(api, submission):
    # Bound runner use. A later read-only dispatch can check the same ID again.
    for attempt in range(11):
        state = status(api, submission)
        require(not state.endswith("Failed") and state not in ("None", "Canceled"),
                "Microsoft did not accept the replacement")
        if state == "Published":
            app = product(api)
            record = api("GET", f"/submissions/{submission}")
            require(app["lastPublishedApplicationSubmission"]["id"] == submission
                    and record["id"] == submission
                    and any(p.get("version") == VERSION and p["fileName"] == FILENAME
                            for p in record["applicationPackages"]), "Publication does not match the target")
            print(f"Verified publication of LibreCAD {VERSION}")
            return
        if state not in ("PendingCommit", "CommitStarted") or attempt == 10:
            print(f"::warning::Publication is pending. Run monitor again for submission {submission}.")
            return
        time.sleep(30)


def main():
    mode = os.environ["OPERATION"]
    submission = os.environ["SUBMISSION_ID"]
    require(re.fullmatch(r"[0-9]+", submission), "Invalid submission ID")
    if mode == "monitor":
        monitor(store_client(), submission)
        return
    require(submission == FAILED, "Only the authorized failed ID is eligible")
    if mode == "inspect":
        inspect_failed(store_client())
        return
    require(mode == "recover", "Unexpected operation")
    package = (Path(os.environ["RUNNER_TEMP"]) / FILENAME).read_bytes()
    api = store_client()
    monitor(api, recover(api, package, upload_blob))


if __name__ == "__main__":
    try:
        main()
    except RecoveryError as error:
        sys.exit(str(error))
    except Exception as error:
        # Transport and parsing exceptions can include private URLs or response text.
        sys.exit(f"Recovery stopped ({type(error).__name__}). Check the Store before retrying.")

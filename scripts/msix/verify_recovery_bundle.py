#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Stage the reviewed LibreCAD 2.2.4249.0 upload without Store credentials."""

import hashlib
import io
import json
from pathlib import Path
import subprocess
import sys
import xml.etree.ElementTree as ET
import zipfile

REPO = "LibreCAD/LibreCAD"
RUN = 49664899364
BUILD = f"actions/runs/{RUN}"
HEAD = "f019515ed98e28f5f9b1439c2495cdb946eb8a9c"
UPLOAD = "LibreCAD-2.2.4249.0-windows.msixupload"
UPLOAD_SHA = "d866ac2e867a9805dc028282cedb3b35bd639bb7ab57324ef6054875839f1e4f"


def api(path):
    # Avoid logging signed download URLs, even on errors.
    return subprocess.check_output(["gh", "api", f"repos/{REPO}/{path}"], stderr=subprocess.DEVNULL)


def artifact(artifacts, ident, name, digest, member):
    if not any(a["id"] == ident and a["name"] == name and not a["expired"]
               and a["digest"] == f"sha256:{digest}" for a in artifacts):
        raise SystemExit(f"Missing, expired or changed {name} artifact.")
    data = api(f"actions/artifacts/{ident}/zip")
    if hashlib.sha256(data).hexdigest() != digest:
        raise SystemExit(f"Incorrect {name} ZIP digest.")
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        return archive.read(member)


def check_wack(xml):
    report = ET.fromstring(xml)
    tests = report.findall(".//TEST")
    if (report.tag != "REPORT" or not tests or report.get("APP_NAME") != "LibreCAD.LibreCAD"
            or report.get("APP_VERSION") != "2.2.4249.0" or report.get("PARTIAL_RUN") != "FALSE"
            or report.get("OVERALL_RESULT") not in ("PASS", "WARNING")):
        raise SystemExit("Invalid or incomplete App Certification Kit report.")
    results = [(t, t.findtext("RESULT", "").strip()) for t in tests]
    if any(result not in ("PASS", "WARNING", "FAIL") for _, result in results):
        raise SystemExit("Missing or invalid App Certification Kit test result.")
    failures = [t for t, result in results if result == "FAIL"]
    if any(t.get("OPTIONAL") != "TRUE" for t in failures):
        raise SystemExit("A required App Certification Kit test failed.")
    print(f"App Certification Kit checked {len(tests)} tests. Optional failures {len(failures)}, required failures 0.")


def main(output):
    if not output.is_absolute():
        raise SystemExit("Provide an absolute output path.")
    run = json.loads(api(BUILD))
    if (run["id"] != RUN or run["path"] != ".github/workflows/build-all.yml" or run["event"] != "push"
            or run["head_repository"]["full_name"] != REPO or run["head_branch"] != "2.2.1"
            or run["head_sha"] != HEAD or run["status"] != "completed" or run["conclusion"] != "success"):
        raise SystemExit("Unexpected stable build.")
    jobs = json.loads(api(f"{BUILD}/jobs?per_page=100"))["jobs"]
    if [j["conclusion"] for j in jobs if j["name"] == "PackageWindowsMsix"] != ["success"]:
        raise SystemExit("Expected one successful PackageWindowsMsix job.")
    artifacts = json.loads(api(f"{BUILD}/artifacts?per_page=100"))["artifacts"]
    check_wack(artifact(artifacts, 16939262795, "winMsixWackReport",
                        "039196c7a5e3b772730e555707494c7761822d541f4884d4413450fcce76f216", "wack-report.xml"))
    upload = artifact(artifacts, 16939927063, "winMsixBundle",
                      "db4ab4d229b0ad7e5a1d4ef1c2c20517539163375f92da33c81b3bc5b68de63e", UPLOAD)
    if hashlib.sha256(upload).hexdigest() != UPLOAD_SHA:
        raise SystemExit("Unexpected MSIX upload digest.")
    if json.loads(api("branches/2.2.1"))["commit"]["sha"] != HEAD:
        raise SystemExit("The stable branch moved. Refusing a stale build.")
    with output.open("xb") as stream:
        stream.write(upload)


if __name__ == "__main__":
    main(Path(sys.argv[1]))

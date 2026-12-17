# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise the stable Store recovery against an in-memory Partner Center."""

import hashlib
import io
import os
import sys
import unittest
import zipfile
from contextlib import redirect_stdout
from copy import deepcopy
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "msix"))
import recover_stable as recovery

FAILED, PUBLISHED, NEW = "1152921505702705672", "1152921505702689433", "1152921505702705801"
BASE = "/submissions"
OLD, DRAFT = f"{BASE}/{FAILED}", f"{BASE}/{NEW}"
DELETE = ("DELETE", OLD)
PACKAGE = b"verified msixupload"
FILENAME = "LibreCAD-2.2.4249.0-windows.msixupload"
SAS = "https://example.blob.core.windows.net/ingestion/test?sp=w&sig=fake"


class RecoveryTest(unittest.TestCase):
    def setUp(self):
        # Keep simulated Store outcomes out of live dispatch logs.
        self.enterContext(redirect_stdout(io.StringIO()))
        self.app = {
            "id": "9P5HJRNLTNKR", "packageIdentityName": "LibreCAD.LibreCAD",
            "publisherName": "CN=7E5C8E6C-000B-46CC-8154-5024CC7F2AB6",
            "lastPublishedApplicationSubmission": {"id": PUBLISHED},
            "pendingApplicationSubmission": {"id": FAILED},
        }
        self.published = {
            "id": PUBLISHED, "status": "Published", "pricing": {"priceId": "Free"},
            "targetPublishMode": "Immediate", "visibility": "Public",
            "listings": {"en-us": {"baseListing": {"description": "LibreCAD"}}},
            "applicationPackages": [{"version": "2.2.4195.0", "fileStatus": "Uploaded",
                "fileName": "LibreCAD-2.2.4195.0-windows.msixupload",
                "minimumDirectXVersion": "None", "minimumSystemRam": "None"}],
        }
        self.failed = dict(self.published, id=FAILED, status="CommitFailed", statusDetails={"errors": []})
        self.draft = dict(self.published, id=NEW, status="PendingCommit", fileUploadUrl=SAS)
        self.status = {"status": "CommitFailed", "statusDetails": {"errors": []}}
        self.after_delete = None
        self.delete_error = False
        self.writes = []
        self.upload = Mock()

    def api(self, method, suffix, data=None):
        if method == "GET":
            return deepcopy({"": self.app, f"{BASE}/{PUBLISHED}": self.published,
                OLD: self.failed, OLD + "/status": self.status,
                DRAFT: self.draft, DRAFT + "/status": {"status": self.draft["status"]}}[suffix])
        self.writes.append((method, suffix))
        if (method, suffix) == DELETE:
            if self.delete_error:
                raise RuntimeError("delete failed")
            if self.after_delete is None:
                del self.app["pendingApplicationSubmission"]
            else:
                self.app["pendingApplicationSubmission"] = self.after_delete
            return {}
        if (method, suffix) == ("POST", BASE):
            self.assertIsNone(self.app.get("pendingApplicationSubmission"))
            self.app["pendingApplicationSubmission"] = {"id": NEW}
        elif (method, suffix) == ("PUT", DRAFT):
            self.draft = dict(deepcopy(data), id=NEW, status="PendingCommit", fileUploadUrl=SAS)
        elif (method, suffix) == ("POST", DRAFT + "/commit"):
            self.upload.assert_called_once()
            self.draft["status"] = "CommitStarted"
            return {"status": "CommitStarted"}
        else:
            self.fail(f"unexpected {method} {suffix}")
        return deepcopy(self.draft)

    def recover(self, package=PACKAGE):
        with patch.object(recovery, "DIGEST", hashlib.sha256(PACKAGE).hexdigest()):
            return recovery.recover(self.api, package, self.upload)

    def test_replace_only_failed_submission(self):
        self.assertEqual(self.recover(), NEW)
        self.assertEqual(self.writes, [DELETE, ("POST", BASE), ("PUT", DRAFT), ("POST", DRAFT + "/commit")])
        for key in ("pricing", "targetPublishMode", "visibility", "listings"):
            self.assertEqual(self.draft[key], self.published[key])
        before, after = self.draft["applicationPackages"]
        self.assertEqual(before["fileStatus"], "PendingDelete")
        self.assertEqual((after["fileName"], after["fileStatus"]), (FILENAME, "PendingUpload"))
        url, archive = self.upload.call_args.args
        self.assertEqual(url, SAS)
        with zipfile.ZipFile(io.BytesIO(archive)) as bundle:
            self.assertEqual(bundle.namelist(), [FILENAME])
            self.assertEqual(bundle.read(FILENAME), PACKAGE)

    def test_preconditions_fail_before_writes(self):
        for obj, key, value in [(self.app["pendingApplicationSubmission"], "id", NEW),
                                (self.app["lastPublishedApplicationSubmission"], "id", NEW),
                                (self.app, "packageIdentityName", "LibreCAD.Beta"),
                                (self.app, "publisherName", "CN=Other"),
                                (self.published["pricing"], "priceId", "Tier1"),
                                (self.published, "targetPublishMode", "Manual"),
                                (self.published["applicationPackages"][0], "version", "2.2.4249.0"),
                                (self.failed, "applicationPackages", [{"fileName": "other.msixupload"}]),
                                (self.failed, "notesForCertification", "manual changes"),
                                (self.failed, "id", NEW), (self.status, "status", "Certification")]:
            with self.subTest(key=key, value=value), patch.dict(obj, {key: value}):
                self.assertRaises(RuntimeError, self.recover)
                self.assertEqual(self.writes, [])
        self.assertRaises(RuntimeError, self.recover, b"wrong digest")
        self.assertEqual(self.writes, [])
        self.upload.assert_not_called()

    def test_delete_failure_stops(self):
        self.delete_error = True
        self.assertRaises(RuntimeError, self.recover)
        self.assertEqual(self.writes, [DELETE])

    def test_concurrent_submission_untouched(self):
        self.after_delete = {"id": "1152921505702705802"}
        self.assertRaises(RuntimeError, self.recover)
        self.assertEqual(self.writes, [DELETE])

    def test_delayed_queue_update_retries_only_reads(self):
        self.after_delete = {"id": FAILED}
        with patch.object(recovery.time, "sleep", side_effect=lambda _: self.app.pop("pendingApplicationSubmission")):
            self.assertEqual(self.recover(), NEW)
        self.assertEqual(self.writes.count(DELETE), 1)

    def test_failed_upload_leaves_new_draft_uncommitted(self):
        self.upload.side_effect = RuntimeError("upload failed")
        self.assertRaises(RuntimeError, self.recover)
        self.upload.assert_called_once()
        self.assertEqual(self.writes, [DELETE, ("POST", BASE), ("PUT", DRAFT)])

    def test_inspect_is_read_only_and_recovery_rejects_any_other_id(self):
        with patch.object(recovery, "store_client", return_value=self.api):
            with patch.dict(os.environ, OPERATION="inspect", SUBMISSION_ID=FAILED):
                recovery.main()
            with patch.dict(os.environ, OPERATION="recover", SUBMISSION_ID=NEW):
                self.assertRaises(recovery.RecoveryError, recovery.main)
        self.assertEqual(self.writes, [])

    def test_upload_uses_only_the_store_blob_grant(self):
        with patch.object(recovery, "request") as request:
            for invalid in ("http://example.blob.core.windows.net/x?sig=a", "https://example.org/x?sig=a"):
                self.assertRaises(recovery.RecoveryError, recovery.upload_blob, invalid, PACKAGE)
            request.assert_not_called()
            recovery.upload_blob(SAS, PACKAGE)
            host, method, path, body, headers = request.call_args.args
            self.assertEqual((host, method, body), ("example.blob.core.windows.net", "PUT", PACKAGE))
            self.assertIn("sig=fake&api-version=", path)
            self.assertNotIn("Authorization", headers)

    def test_publication_requires_new_id_and_exact_package(self):
        self.draft["status"] = "Published"
        self.assertRaises(recovery.RecoveryError, recovery.monitor, self.api, NEW)
        self.app["lastPublishedApplicationSubmission"] = {"id": NEW}
        self.assertRaises(recovery.RecoveryError, recovery.monitor, self.api, NEW)
        self.draft["applicationPackages"] = [{"version": "2.2.4249.0", "fileName": FILENAME}]
        recovery.monitor(self.api, NEW)
        self.assertEqual(self.writes, [])

    def test_terminal_failure_stops_monitoring(self):
        self.draft["status"] = "CertificationFailed"
        self.assertRaises(recovery.RecoveryError, recovery.monitor, self.api, NEW)
        self.assertEqual(self.writes, [])


if __name__ == "__main__":
    unittest.main()

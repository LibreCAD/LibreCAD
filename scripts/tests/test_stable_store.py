# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise the stable Store workflow against an in-memory Partner Center."""

import hashlib
import io
import os
import sys
import tempfile
import unittest
import zipfile
from contextlib import redirect_stdout
from copy import deepcopy
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import stable_store as store

FAILED, PUBLISHED, NEW = "1152921505702705672", "1152921505702689433", "1152921505702705801"
BASE = "/submissions"
OLD, DRAFT = f"{BASE}/{FAILED}", f"{BASE}/{NEW}"
DELETE = ("DELETE", OLD)
PACKAGE = b"verified msixupload"
TARGET = "2.2.4249.0"
DIGEST = hashlib.sha256(PACKAGE).hexdigest()
FILENAME = "LibreCAD-2.2.4249.0-windows.msixupload"
SAS = "https://example.blob.core.windows.net/ingestion/test?sp=w&sig=fake"


class StableStoreTest(unittest.TestCase):
    def setUp(self):
        # Keep simulated Store outcomes out of live dispatch logs.
        self.log = self.enterContext(redirect_stdout(io.StringIO()))
        self.enterContext(patch.dict(os.environ, GITHUB_STEP_SUMMARY="", PUBLISHER="CN=stable",
            IDENTITY_NAME="LibreCAD.LibreCAD", MICROSOFT_STORE_PRODUCT_ID=store.PRODUCT,
            GITHUB_EVENT_NAME="workflow_dispatch", GITHUB_RUN_ATTEMPT="1", GITHUB_RUN_ID="123",
            GITHUB_REPOSITORY="LibreCAD/LibreCAD", GITHUB_REF="refs/heads/2.2.1", NO_COMMIT="",
            OPERATION="replace_failed", SUBMISSION_ID=FAILED, EXPECTED_SHA256=DIGEST))
        self.app = {
            "id": "9P5HJRNLTNKR", "packageIdentityName": "LibreCAD.LibreCAD",
            "publisherName": "CN=stable",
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
        self.next_state = "PreProcessing"
        self.calls = []

    def api(self, method, suffix, data=None):
        self.calls.append((method, suffix))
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
            self.draft["status"] = self.next_state
            return {"status": "CommitStarted"}
        else:
            self.fail(f"unexpected {method} {suffix}")
        return deepcopy(self.draft)

    def replace(self, package=PACKAGE):
        with patch.object(store, "upload_blob", self.upload):
            store.submit(self.api, package, TARGET, FAILED, DIGEST)

    def automatic(self):
        with patch.object(store, "upload_blob", self.upload):
            store.submit(self.api, PACKAGE, TARGET)

    def test_replace_only_failed_submission(self):
        self.replace()
        self.assertEqual(self.writes, [DELETE, ("POST", BASE), ("PUT", DRAFT), ("POST", DRAFT + "/commit")])
        pos = self.calls.index(DELETE)
        self.assertEqual(self.calls[pos-2:pos], [("GET", ""), ("GET", OLD + "/status")])
        self.assertEqual(self.calls[-1], ("GET", DRAFT + "/status"))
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
                self.assertRaises(RuntimeError, self.replace)
                self.assertEqual(self.writes, [])
        self.assertRaises(RuntimeError, self.replace, b"wrong digest")
        self.assertEqual(self.writes, [])
        self.upload.assert_not_called()

    def test_delete_failure_stops(self):
        self.delete_error = True
        self.assertRaises(RuntimeError, self.replace)
        self.assertEqual(self.writes, [DELETE])

    def test_concurrent_submission_untouched(self):
        self.after_delete = {"id": "1152921505702705802"}
        self.assertRaises(RuntimeError, self.replace)
        self.assertEqual(self.writes, [DELETE])

    def test_delayed_queue_update_retries_only_reads(self):
        self.after_delete = {"id": FAILED}
        with patch.object(store.time, "sleep", side_effect=lambda _: self.app.pop("pendingApplicationSubmission")):
            self.replace()
        self.assertEqual(self.writes.count(DELETE), 1)

    def test_unexpected_package_in_updated_draft_prevents_commit(self):
        def retained_package(method, suffix, data=None):
            result = self.api(method, suffix, data)
            if method == "PUT":
                result["applicationPackages"][0]["fileStatus"] = "Uploaded"
            return result

        with patch.object(store, "upload_blob", self.upload):
            self.assertRaises(store.StoreError, store.submit, retained_package, PACKAGE, TARGET, FAILED, DIGEST)
        self.upload.assert_not_called()
        self.assertEqual(self.writes[-1], ("PUT", DRAFT))

    def test_failed_upload_leaves_new_draft_uncommitted(self):
        self.upload.side_effect = RuntimeError("upload failed")
        self.assertRaises(RuntimeError, self.replace)
        self.upload.assert_called_once()
        self.assertEqual(self.writes, [DELETE, ("POST", BASE), ("PUT", DRAFT)])

    def test_automatic_update_never_deletes(self):
        self.app.pop("pendingApplicationSubmission")
        self.draft["pricing"] = {"priceId": "Base", "trialPeriod": "NoFreeTrial"}
        self.automatic()
        self.assertEqual(self.writes, [("POST", BASE), ("PUT", DRAFT), ("POST", DRAFT + "/commit")])
        self.assertEqual(self.draft["pricing"], {"priceId": "Free", "trialPeriod": "NoFreeTrial"})

    def test_next_push_observes_delayed_failure(self):
        for state in ("CommitStarted", "Certification", "PendingPublication", "Publishing"):
            self.status["status"] = state
            self.automatic()
        for state in ("PendingCommit", "CommitFailed", "CertificationFailed", "Canceled", "Unknown", ""):
            self.status["status"] = state
            self.assertRaises(store.StoreError, self.automatic)
        self.assertEqual(self.writes, [])

    def test_newer_or_already_published_versions_skip(self):
        self.app["pendingApplicationSubmission"] = None
        for versions in ([TARGET], ["2.2.10000.0"], ["2.2.4195.0", "2.2.4250.0"]):
            self.published["applicationPackages"] = [{"version": v} for v in versions]
            self.automatic()
        self.assertEqual(self.writes, [])

    def test_unverified_publication_prevents_writes(self):
        self.app["pendingApplicationSubmission"] = None
        for obj, key, value in [
            (self.app, "id", "wrong"), (self.app, "pendingApplicationSubmission", {"id": ""}),
            (self.app, "lastPublishedApplicationSubmission", None), (self.published, "id", NEW),
            (self.published, "applicationPackages", []), (self.published, "applicationPackages", [{}]),
            (self.published, "applicationPackages", [{"version": "invalid"}]),
            (self.published, "applicationPackages", [{"version": "2.2.65536.0"}]),
        ]:
            with self.subTest(key=key, value=value), patch.dict(obj, {key: value}):
                self.assertRaises(store.StoreError, self.automatic)
        self.assertRaises(store.StoreError, self.replace)
        self.assertEqual(self.writes, [])

    def test_changed_pending_id_before_delete(self):
        with patch.object(store, "queue", side_effect=[(PUBLISHED, FAILED), (PUBLISHED, NEW)]):
            self.assertRaises(store.StoreError, self.replace)
        self.assertEqual(self.writes, [])

    def test_inspect_needs_no_build_and_only_logs_safe_codes(self):
        self.status["statusDetails"]["errors"] = [
            {"code": "InvalidParameterValue", "details": ["InvalidPricingAvailabilitySettings", SAS]},
            {"code": SAS, "message": SAS}]
        with patch.object(store, "store_client", return_value=self.api), patch.dict(os.environ, OPERATION="inspect"):
            self.assertRaisesRegex(store.StoreError, "replace_failed", store.main)
        self.assertIn("Last published version 2.2.4195.0", self.log.getvalue())
        self.assertIn("InvalidParameterValue", self.log.getvalue())
        self.assertIn("InvalidPricingAvailabilitySettings", self.log.getvalue())
        self.assertNotIn(SAS, self.log.getvalue())
        self.assertEqual(self.writes, [])

    def test_first_failed_commit_is_diagnosed_on_a_later_push(self):
        # On Dec 14 the last successful read showed CommitStarted and only a
        # sales warning. The same ID was still pending but failed on Dec 17.
        self.status.update(status="CommitStarted", statusDetails={
            "errors": [], "warnings": [{"code": "SalesUnsupportedWarning"}]})
        self.automatic()
        self.assertIn(f"Did not upload {TARGET}", self.log.getvalue())
        self.assertIn(f"submission {FAILED}", self.log.getvalue())
        self.status["status"] = "CommitFailed"
        self.failed["statusDetails"]["errors"] = [{"code": "ExampleError", "details": SAS}]
        self.assertRaisesRegex(store.StoreError, "replace_failed", self.automatic)
        log = self.log.getvalue()
        self.assertIn(FAILED, log)
        self.assertIn("ExampleError", log)
        self.assertIn("SalesUnsupportedWarning", log)
        self.assertIn("LibreCAD-2.2.4195.0-windows.msixupload", log)
        self.assertNotIn(SAS, log)
        self.assertNotIn(FILENAME, log)
        self.assertEqual(self.writes, [])

    def test_automatic_entry_and_manual_draft(self):
        path = Path(self.enterContext(tempfile.TemporaryDirectory())) / FILENAME
        path.write_bytes(PACKAGE)
        path.with_suffix(".msixupload.sha256").write_text(f"{DIGEST}  {FILENAME}\n")
        os.environ.update(RUN_ID="123", package_version=TARGET, upload_path=str(path),
                          OPERATION="automatic", SUBMISSION_ID="", GITHUB_EVENT_NAME="push")
        with patch.object(store, "store_client", return_value=self.api), patch.object(store, "upload_blob", self.upload):
            for key, value in (("GITHUB_EVENT_NAME", "schedule"), ("GITHUB_RUN_ID", "124"),
                               ("SUBMISSION_ID", FAILED), ("NO_COMMIT", "true")):
                with self.subTest(key=key), patch.dict(os.environ, {key: value}):
                    self.assertRaises(store.StoreError, store.main)
            self.status["status"] = "CommitStarted"
            store.main()
            self.assertEqual(self.writes, [])
            self.app.pop("pendingApplicationSubmission")
            os.environ.update(GITHUB_EVENT_NAME="workflow_dispatch", OPERATION="submit", NO_COMMIT="true")
            store.main()
            self.upload.assert_called_once()
            self.assertEqual(self.writes, [("POST", BASE), ("PUT", DRAFT)])

    def test_manual_input_and_checksum_guards(self):
        directory = self.enterContext(tempfile.TemporaryDirectory())
        path = Path(directory) / FILENAME
        path.write_bytes(PACKAGE)
        os.environ.update(RUN_ID="123", package_version=TARGET, upload_path=str(path))
        with patch.object(store, "store_client", return_value=self.api), patch.object(store, "upload_blob", self.upload):
            sidecar = path.with_suffix(".msixupload.sha256")
            sidecar.write_text("wrong")
            self.assertRaises(store.StoreError, store.main)
            sidecar.write_text(f"{DIGEST}  {FILENAME}\n")
            for key, value in [("GITHUB_EVENT_NAME", "push"), ("GITHUB_RUN_ATTEMPT", "2"),
                               ("GITHUB_REF", "refs/heads/master"), ("GITHUB_REPOSITORY", "fork/LibreCAD"),
                               ("NO_COMMIT", "true"), ("OPERATION", "submit"),
                               ("OPERATION", "automatic"), ("OPERATION", "replace_pending"),
                               ("SUBMISSION_ID", NEW), ("SUBMISSION_ID", ""), ("EXPECTED_SHA256", ""),
                               ("package_version", "2.2.4195.0"), ("RUN_ID", "x"),
                               ("MICROSOFT_STORE_PRODUCT_ID", "9XXXXXXXXXXX")]:
                with self.subTest(key=key), patch.dict(os.environ, {key: value}):
                    self.assertRaises(store.StoreError, store.main)
            self.assertEqual(self.writes, [])
            store.main()
        self.assertEqual(self.writes.count(DELETE), 1)

    def test_poll_timeout_or_error_cannot_fall_back_to_previous_publication(self):
        self.draft["status"] = "CommitStarted"
        with patch.object(store.time, "monotonic", side_effect=[0, 3000]):
            self.assertRaisesRegex(store.StoreError, "unconfirmed", store.monitor, self.api, NEW, TARGET)
        api = Mock(side_effect=OSError())
        self.assertRaises(OSError, store.monitor, api, NEW, TARGET)
        api.assert_called_once_with("GET", DRAFT + "/status")
        self.assertEqual(self.calls, [("GET", DRAFT + "/status")])

    def test_retry_only_reads(self):
        with patch.dict(os.environ, AZURE_AD_TENANT_ID="0"*32, AZURE_AD_APPLICATION_CLIENT_ID="app",
                        AZURE_AD_APPLICATION_SECRET="dummy"), patch.object(store.time, "sleep"), \
                patch.object(store, "request", side_effect=[{"access_token": "mock"}, OSError(), self.app,
                                                           OSError(), OSError(), OSError(), OSError()]) as request:
            api = store.store_client()
            self.assertEqual(api("GET", ""), self.app)
            self.assertRaises(OSError, api, "GET", OLD)
            self.assertRaises(OSError, api, "DELETE", OLD)
            self.assertEqual(request.call_count, 7)

    def test_upload_uses_only_the_store_blob_grant(self):
        with patch.object(store, "request") as request:
            for invalid in ("http://example.blob.core.windows.net/x?sig=a", "https://example.org/x?sig=a"):
                self.assertRaises(store.StoreError, store.upload_blob, invalid, PACKAGE)
            request.assert_not_called()
            store.upload_blob(SAS, PACKAGE)
            host, method, path, body, headers = request.call_args.args
            self.assertEqual((host, method, body), ("example.blob.core.windows.net", "PUT", PACKAGE))
            self.assertIn("sig=fake&api-version=", path)
            self.assertNotIn("Authorization", headers)

    def test_publication_requires_new_id_and_exact_package(self):
        self.draft["status"] = "Published"
        self.assertRaises(store.StoreError, store.monitor, self.api, NEW, TARGET)
        self.app["lastPublishedApplicationSubmission"] = {"id": NEW}
        self.assertRaises(store.StoreError, store.monitor, self.api, NEW, TARGET)
        self.draft["applicationPackages"] = [{"version": TARGET, "fileName": FILENAME, "fileStatus": "Uploaded"}]
        store.monitor(self.api, NEW, TARGET)
        self.assertEqual(self.writes, [])

    def test_terminal_failure_stops_monitoring(self):
        self.draft["status"] = "CertificationFailed"
        self.assertRaises(store.StoreError, store.monitor, self.api, NEW, TARGET)
        self.assertEqual(self.writes, [])


if __name__ == "__main__":
    unittest.main()

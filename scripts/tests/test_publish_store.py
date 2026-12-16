"""Tests for the store publisher, against a portal that exists only here.

The real portal is on the public internet and holds an account credential, so the
tests describe it instead: an HTTP server on localhost that records what the
script sends and answers the way the portal does. What matters is behaviour a
release job depends on — that nothing is sent without credentials, that the
password never appears in an argument list, that a refusal is reported with the
right exit code, and that the final approval is never attempted.

    python3 -m unittest discover -s scripts/tests -t scripts
"""

from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile
import threading
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "scripts" / "publish-store.py"
APP_ID = "390AAE237CD87A65"
TOKEN = "token-for-tests"


class Portal:
    """A recording fake of the developer portal."""

    def __init__(self, *, login_status=200, upload_status=200, release_status=200,
                 upload_body=None):
        self.requests = []
        self.login_status = login_status
        self.upload_status = upload_status
        self.release_status = release_status
        self.upload_body = upload_body if upload_body is not None else {"id": "ver-1"}
        portal = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, format, *args):  # noqa: A002 - the parent's name
                pass  # keep the test output clean

            def _record(self):
                length = int(self.headers.get("Content-Length") or 0)
                body = self.rfile.read(length) if length else b""
                portal.requests.append({
                    "method": self.command,
                    "path": self.path,
                    "headers": dict(self.headers),
                    "body": body,
                })
                return body

            def _answer(self, status, document):
                payload = json.dumps(document).encode()
                self.send_response(status)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(payload)))
                self.end_headers()
                self.wfile.write(payload)

            def do_POST(self):
                body = self._record()
                if self.path == "/developer/auth/login":
                    if portal.login_status != 200:
                        self._answer(portal.login_status, {"message": "Invalid credentials"})
                        return
                    sent = json.loads(body or b"{}")
                    if sent.get("email") != "dev@example.test" or sent.get("password") != "secret":
                        self._answer(401, {"message": "Invalid credentials"})
                        return
                    self._answer(200, {"tokens": {"access_token": TOKEN},
                                       "developer": {"id": 1}})
                    return
                if self.path == f"/developer/app/{APP_ID}/upload":
                    self._answer(portal.upload_status, portal.upload_body)
                    return
                self._answer(404, {"message": "no such route"})

            def do_PUT(self):
                self._record()
                if self.path == f"/developer/app/{APP_ID}/versions/ver-1/release":
                    self._answer(portal.release_status, {})
                    return
                self._answer(404, {"message": "no such route"})

        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()

    @property
    def url(self):
        host, port = self.server.server_address[:2]
        return f"http://{host}:{port}"

    def close(self):
        self.server.shutdown()
        self.server.server_close()

    def paths(self):
        return [(r["method"], r["path"]) for r in self.requests]


class PublishStoreTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.zip = Path(self.tmp.name) / "40C3_Fahrplan_1.1.50.zip"
        self.zip.write_bytes(b"PK\x05\x06" + b"\x00" * 18)  # an empty zip, enough here
        self.portal = None

    def tearDown(self):
        if self.portal:
            self.portal.close()

    def run_script(self, *args, email="dev@example.test", password="secret", **kwargs):
        env = {k: v for k, v in os.environ.items()
               if k not in ("UNASTORE_EMAIL", "UNASTORE_PASSWORD", "UNASTORE_API")}
        if email is not None:
            env["UNASTORE_EMAIL"] = email
        if password is not None:
            env["UNASTORE_PASSWORD"] = password
        return subprocess.run(
            [sys.executable, str(SCRIPT), str(self.zip)] + list(args),
            capture_output=True, text=True, env=env, timeout=60, **kwargs,
        )

    def start_portal(self, **kwargs):
        self.portal = Portal(**kwargs)
        return self.portal

    # ---------------------------------------------------------------- refusals

    def test_no_credentials_means_no_request(self):
        result = self.run_script(email=None, password=None)
        self.assertEqual(result.returncode, 2)
        self.assertIn("UNASTORE_EMAIL", result.stderr)
        self.assertIn("nothing attempted", result.stderr)

    def test_wrong_password_exits_three(self):
        portal = self.start_portal()
        result = self.run_script("--api", portal.url, password="wrong")
        self.assertEqual(result.returncode, 3)
        self.assertIn("rejected", result.stderr)
        self.assertEqual(portal.paths(), [("POST", "/developer/auth/login")])

    def test_password_is_not_in_the_process_argument_list(self):
        portal = self.start_portal()
        captured = []
        original = subprocess.run

        def spy(*args, **kwargs):
            captured.append(list(args[0]) if args else [])
            return original(*args, **kwargs)

        subprocess.run = spy  # type: ignore[assignment]
        try:
            self.run_script("--api", portal.url)
        finally:
            subprocess.run = original
        flat = " ".join(captured[0])
        self.assertNotIn("secret", flat)

    def test_dry_run_sends_nothing(self):
        portal = self.start_portal()
        result = self.run_script("--api", portal.url, "--dry-run")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("nothing sent", result.stdout)
        self.assertEqual(portal.requests, [])

    # ------------------------------------------------------------------ happy

    def test_upload_only(self):
        portal = self.start_portal()
        result = self.run_script("--api", portal.url, "--notes", "40C3 build")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(portal.paths(), [
            ("POST", "/developer/auth/login"),
            ("POST", f"/developer/app/{APP_ID}/upload"),
        ])
        upload = portal.requests[1]
        self.assertEqual(upload["headers"].get("Authorization"), f"Bearer {TOKEN}")
        self.assertIn("multipart/form-data", upload["headers"].get("Content-Type", ""))
        self.assertIn(b'filename="40C3_Fahrplan_1.1.50.zip"', upload["body"])
        self.assertIn(b"40C3 build", upload["body"])
        self.assertIn("not requested for release", result.stdout)

    def test_upload_and_release_request(self):
        portal = self.start_portal()
        result = self.run_script("--api", portal.url, "--release")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(portal.paths(), [
            ("POST", "/developer/auth/login"),
            ("POST", f"/developer/app/{APP_ID}/upload"),
            ("PUT", f"/developer/app/{APP_ID}/versions/ver-1/release"),
        ])
        self.assertIn("still has to approve", result.stdout)

    def test_approval_is_never_attempted(self):
        """The admin route must not be called, even with --release."""
        portal = self.start_portal()
        self.run_script("--api", portal.url, "--release")
        self.assertFalse([p for p in portal.paths() if "approve" in p[1]])

    # ----------------------------------------------------------------- errors

    def test_upload_failure_exits_four(self):
        portal = self.start_portal(upload_status=500)
        result = self.run_script("--api", portal.url)
        self.assertEqual(result.returncode, 4)
        self.assertIn("upload failed", result.stderr)

    def test_upload_without_version_id_is_reported(self):
        portal = self.start_portal(upload_body={"ok": True})
        result = self.run_script("--api", portal.url, "--release")
        self.assertEqual(result.returncode, 4)
        self.assertIn("named no version id", result.stderr)

    def test_release_failure_exits_five(self):
        portal = self.start_portal(release_status=500)
        result = self.run_script("--api", portal.url, "--release")
        self.assertEqual(result.returncode, 5)
        self.assertIn("release request failed", result.stderr)

    def test_missing_file_exits_four(self):
        self.zip.unlink()
        result = self.run_script(email=None, password=None)
        self.assertEqual(result.returncode, 4)
        self.assertIn("is not a file", result.stderr)


if __name__ == "__main__":
    unittest.main()

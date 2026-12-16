#!/usr/bin/env python3
"""Send the packaged app to apps.unawatch.com, up to the point a human must act.

The portal offers no API key. The only way in is the developer account's email and
password, read here from UNASTORE_EMAIL and UNASTORE_PASSWORD and never printed,
never written to disk and never put on a command line (where the process table
would show it).

Three steps exist on the portal. This script does the first two:

    1. upload the zip          POST /developer/app/<id>/upload
    2. request its release     PUT  /developer/app/<id>/versions/<version>/release
    3. approve the release     the portal's admin screen; a person clicks it

Step 3 is absent on purpose: the portal routes release requests to an
administrator, and a token cannot stand in for that click. So a run of this
script ends with "waiting for approval", not with "published".

Exit codes, so CI can tell the failures apart:

    0  uploaded (and release requested, if asked)
    2  credentials missing          - nothing was attempted
    3  login rejected               - wrong email or password
    4  upload failed                - the portal answered with an error
    5  release request failed       - upload succeeded, the request did not
"""

from __future__ import annotations

import argparse
import json
import mimetypes
import os
import sys
import urllib.error
import urllib.request
import uuid

DEFAULT_API = "https://api.unawatch.com"
DEFAULT_APP_ID = "390AAE237CD87A65"  # this app, from the CMakeLists APP_ID
USER_AGENT = "una-fahrplan-publish/1"


class PublishError(Exception):
    """A failure with an exit code attached, so main() stays flat."""

    def __init__(self, message: str, code: int) -> None:
        super().__init__(message)
        self.code = code


def _request(method, url, *, body=None, headers=None, timeout=60):
    """One HTTP call. Returns (status, payload bytes, response headers)."""
    request = urllib.request.Request(url, data=body, method=method)
    request.add_header("User-Agent", USER_AGENT)
    for key, value in (headers or {}).items():
        request.add_header(key, value)
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response:
            return response.status, response.read(), response.headers
    except urllib.error.HTTPError as error:
        # The portal explains refusals in the body; keep it for the message.
        return error.code, error.read(), error.headers
    except urllib.error.URLError as error:
        raise PublishError(f"cannot reach {url}: {error.reason}", 4) from error


def _json(payload):
    try:
        return json.loads(payload.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError):
        return None


def _token_from(document):
    """Find the access token without pinning one spelling of the response.

    The portal returns {"tokens": {"access_token": ...}} today; the fallbacks
    keep a harmless rename from breaking the release job.
    """
    if not isinstance(document, dict):
        return None
    for container in (document.get("tokens"), document, document.get("data")):
        if isinstance(container, dict):
            for key in ("access_token", "accessToken", "token"):
                value = container.get(key)
                if isinstance(value, str) and value:
                    return value
    return None


def login(api, email, password, timeout):
    status, payload, _ = _request(
        "POST",
        f"{api}/developer/auth/login",
        body=json.dumps({"email": email, "password": password}).encode(),
        headers={"Content-Type": "application/json", "Accept": "application/json"},
        timeout=timeout,
    )
    if status in (401, 403):
        raise PublishError("the portal rejected the email or password", 3)
    if status >= 300:
        detail = _json(payload) or {}
        reason = detail.get("message") if isinstance(detail, dict) else None
        raise PublishError(f"login failed: HTTP {status}{' - ' + reason if reason else ''}", 3)
    token = _token_from(_json(payload))
    if not token:
        raise PublishError("login succeeded but the reply carried no access token", 3)
    return token


def _multipart(path, filename, description):
    """Build a multipart/form-data body: the file plus its description."""
    boundary = f"----fahrplan{uuid.uuid4().hex}"
    content_type = mimetypes.guess_type(filename)[0] or "application/zip"
    parts = []
    parts.append(f"--{boundary}\r\n".encode())
    parts.append(
        (
            f'Content-Disposition: form-data; name="description"\r\n\r\n'
            f"{description}\r\n"
        ).encode()
    )
    parts.append(f"--{boundary}\r\n".encode())
    parts.append(
        (
            f'Content-Disposition: form-data; name="file"; filename="{filename}"\r\n'
            f"Content-Type: {content_type}\r\n\r\n"
        ).encode()
    )
    with open(path, "rb") as handle:
        parts.append(handle.read())
    parts.append(f"\r\n--{boundary}--\r\n".encode())
    return b"".join(parts), f"multipart/form-data; boundary={boundary}"


def upload(api, app_id, token, path, description, timeout):
    body, content_type = _multipart(path, os.path.basename(path), description)
    status, payload, _ = _request(
        "POST",
        f"{api}/developer/app/{app_id}/upload",
        body=body,
        headers={"Authorization": f"Bearer {token}", "Content-Type": content_type,
                 "Accept": "application/json"},
        timeout=timeout,
    )
    detail = _json(payload) or {}
    if status >= 300:
        reason = detail.get("message") if isinstance(detail, dict) else None
        raise PublishError(f"upload failed: HTTP {status}{' - ' + reason if reason else ''}", 4)
    version = _version_id(detail)
    if not version:
        raise PublishError(
            "upload succeeded but the reply named no version id; open the portal to release it",
            4,
        )
    return version, detail


def _version_id(document):
    """Find the version id, again without pinning one spelling."""
    if not isinstance(document, dict):
        return None
    for container in (document, document.get("data"), document.get("version")):
        if isinstance(container, dict):
            for key in ("id", "versionId", "version_id"):
                value = container.get(key)
                if isinstance(value, (str, int)) and str(value):
                    return str(value)
    return None


def request_release(api, app_id, token, version, timeout):
    status, payload, _ = _request(
        "PUT",
        f"{api}/developer/app/{app_id}/versions/{version}/release",
        body=b"",
        headers={"Authorization": f"Bearer {token}", "Accept": "application/json"},
        timeout=timeout,
    )
    if status >= 300:
        detail = _json(payload) or {}
        reason = detail.get("message") if isinstance(detail, dict) else None
        raise PublishError(
            f"release request failed: HTTP {status}{' - ' + reason if reason else ''}", 5
        )
    return status


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Upload a packaged app to apps.unawatch.com and request its release.",
        epilog="Reads UNASTORE_EMAIL and UNASTORE_PASSWORD from the environment. "
               "The final approval is a person's click in the portal.",
    )
    parser.add_argument("zip", help="the package built by scripts/package-app.sh")
    parser.add_argument("--app-id", default=DEFAULT_APP_ID,
                        help=f"portal app id (default: {DEFAULT_APP_ID})")
    parser.add_argument("--api", default=os.environ.get("UNASTORE_API", DEFAULT_API),
                        help=f"API base (default: {DEFAULT_API})")
    parser.add_argument("--notes", default="", help="description shown against the version")
    parser.add_argument("--release", action="store_true",
                        help="also request the release, which still needs an admin's approval")
    parser.add_argument("--dry-run", action="store_true",
                        help="print the plan and stop; no request is made")
    parser.add_argument("--timeout", type=int, default=120, help="per-request timeout, seconds")
    args = parser.parse_args(argv)

    if not os.path.isfile(args.zip):
        print(f"publish-store: {args.zip} is not a file", file=sys.stderr)
        return 4
    email = os.environ.get("UNASTORE_EMAIL", "").strip()
    password = os.environ.get("UNASTORE_PASSWORD", "")
    if not email or not password:
        print(
            "publish-store: UNASTORE_EMAIL and UNASTORE_PASSWORD must be set; nothing attempted",
            file=sys.stderr,
        )
        return 2

    size = os.path.getsize(args.zip)
    print(f"publish-store: {os.path.basename(args.zip)} ({size} bytes) -> app {args.app_id}")
    if args.dry_run:
        print(f"  would log in to {args.api} as {email}")
        print(f"  would upload to {args.api}/developer/app/{args.app_id}/upload")
        if args.release:
            print("  would request the release; approval stays with an administrator")
        print("  --dry-run: nothing sent")
        return 0

    try:
        token = login(args.api, email, password, args.timeout)
        print("  logged in")
        version, _ = upload(args.api, args.app_id, token, args.zip, args.notes, args.timeout)
        print(f"  uploaded as version {version}")
        if args.release:
            request_release(args.api, args.app_id, token, version, args.timeout)
            print("  release requested - an administrator still has to approve it")
        else:
            print("  not requested for release (--release was not given)")
    except PublishError as error:
        print(f"publish-store: {error}", file=sys.stderr)
        return error.code
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

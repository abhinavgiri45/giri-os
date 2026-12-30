#!/usr/bin/env python3
"""Unit tests for tools/giri-b2-presign.py (mock loopback HTTP only — zero live B2 calls)."""

from __future__ import annotations

import datetime as dt
import hashlib
import hmac
import http.server
import importlib.util
import json
import os
import subprocess
import sys
import tempfile
import threading
import unittest
import urllib.parse
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SCRIPT = ROOT / "tools" / "giri-b2-presign.py"

_SPEC = importlib.util.spec_from_file_location("giri_b2_presign", SCRIPT)
assert _SPEC and _SPEC.loader
bp = importlib.util.module_from_spec(_SPEC)
_SPEC.loader.exec_module(bp)

TEST_KEY_ID = "TEST_B2_KEY_ID_VALUE"
TEST_APP_KEY = "TEST_B2_APP_KEY_ULTRA_SECRET"
TEST_BODY = b"Giri OS mock ISO payload bytes"
TEST_SHA = hashlib.sha256(TEST_BODY).hexdigest()
TEST_KEY = "giri-os/v1/beta/0.1.0-beta.1/giri-os-0.1-genesis-v6-amd64.iso"


class _MockB2Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    expected_sha = TEST_SHA

    def log_message(self, fmt: str, *args: object) -> None:
        return

    def do_HEAD(self) -> None:
        auth = self.headers.get("Authorization", "")
        if not auth.startswith(f"AWS4-HMAC-SHA256 Credential={TEST_KEY_ID}/"):
            self.send_response(403)
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        self.send_response(200)
        self.send_header("Content-Length", str(len(TEST_BODY)))
        self.send_header("x-amz-meta-sha256", self.expected_sha)
        self.send_header("x-amz-server-side-encryption", "AES256")
        self.end_headers()

    def do_GET(self) -> None:
        parsed = urllib.parse.urlsplit(self.path)
        qs = urllib.parse.parse_qs(parsed.query, keep_blank_values=True)
        required = ("X-Amz-Algorithm", "X-Amz-Credential", "X-Amz-Date", "X-Amz-Expires", "X-Amz-SignedHeaders", "X-Amz-Signature")
        if any(k not in qs for k in required):
            self.send_response(403)
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        amz_dt = dt.datetime.strptime(qs["X-Amz-Date"][0], "%Y%m%dT%H%M%SZ").replace(tzinfo=dt.timezone.utc)
        expires = int(qs["X-Amz-Expires"][0])
        if dt.datetime.now(dt.timezone.utc) > amz_dt + dt.timedelta(seconds=expires):
            self.send_response(403)
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        # Recompute SigV4 signature to verify correctness
        host = self.headers.get("Host", "")
        date_stamp = qs["X-Amz-Date"][0][:8]
        cred_scope = f"{date_stamp}/us-west-004/s3/aws4_request"
        signed_params = {k: v[0] for k, v in qs.items() if k != "X-Amz-Signature"}
        canon_qs = "&".join(f"{bp._uri_encode(k)}={bp._uri_encode(signed_params[k])}" for k in sorted(signed_params))
        canon_req = "\n".join(["GET", parsed.path, canon_qs, f"host:{host}\n", "host", "UNSIGNED-PAYLOAD"])
        s2s = "\n".join(["AWS4-HMAC-SHA256", qs["X-Amz-Date"][0], cred_scope, hashlib.sha256(canon_req.encode()).hexdigest()])
        expected_sig = hmac.new(bp._signing_key(TEST_APP_KEY, date_stamp, "us-west-004", "s3"), s2s.encode(), hashlib.sha256).hexdigest()
        if not hmac.compare_digest(expected_sig, qs["X-Amz-Signature"][0]):
            self.send_response(403)
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        self.send_response(200)
        self.send_header("Content-Length", str(len(TEST_BODY)))
        self.end_headers()
        self.wfile.write(TEST_BODY)


class TestB2Presign(unittest.TestCase):
    def setUp(self) -> None:
        self.base_cfg = {
            "GIRI_B2_KEY_ID": TEST_KEY_ID,
            "GIRI_B2_APPLICATION_KEY": TEST_APP_KEY,
            "GIRI_B2_BUCKET": "giri-os-releases",
            "GIRI_B2_REGION": "us-west-004",
            "GIRI_B2_ENDPOINT": "https://s3.us-west-004.backblazeb2.com",
        }

    def test_config_and_key_and_ttl_validation(self) -> None:
        cfg = bp.validate_b2_config(self.base_cfg)
        self.assertEqual(cfg["GIRI_B2_BUCKET"], "giri-os-releases")

        # Reject deprecated alias
        alias_cfg = dict(self.base_cfg)
        alias_cfg.pop("GIRI_B2_BUCKET")
        alias_cfg["GIRI_B2_BUCKET_NAME"] = "giri-os-releases"
        with self.assertRaises(bp.PresignError):
            bp.validate_b2_config(alias_cfg)

        # Reject mismatched region/endpoint & non-HTTPS
        bad_ep = dict(self.base_cfg, GIRI_B2_ENDPOINT="https://evil.example.com")
        with self.assertRaises(bp.PresignError):
            bp.validate_b2_config(bad_ep)
        http_ep = dict(self.base_cfg, GIRI_B2_ENDPOINT="http://s3.us-west-004.backblazeb2.com")
        with self.assertRaises(bp.PresignError):
            bp.validate_b2_config(http_ep)

        # Reject unsafe keys
        for bad_key in (
            "/giri-os/v1/beta/0.1.0/a.iso",
            "giri-os/v1/beta/0.1.0/../secret",
            "giri-os/v1/beta/0.1.0/a.iso?x=1",
            "other/prefix/a.iso",
            "giri-os/v1/beta/0.1.0/a\\b.iso",
        ):
            with self.assertRaises(bp.PresignError):
                bp.validate_object_key(bad_key)

        # Reject permanent or too-short TTLs
        for bad_ttl in (0, 59, 86401, 604800):
            with self.assertRaises(bp.PresignError):
                bp.validate_ttl(bad_ttl)

    def test_live_loopback_head_presign_expiry_and_no_secret_leak(self) -> None:
        srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), _MockB2Handler)
        port = srv.server_address[1]
        th = threading.Thread(target=srv.serve_forever, daemon=True)
        th.start()
        try:
            loop_cfg = dict(self.base_cfg, GIRI_B2_ENDPOINT=f"http://127.0.0.1:{port}")
            _MockB2Handler.expected_sha = TEST_SHA

            # Valid HEAD + presigned GET succeeds
            head = bp.signed_head_verify(loop_cfg, TEST_KEY, expected_sha256=TEST_SHA)
            self.assertEqual(head["content_length"], len(TEST_BODY))
            self.assertEqual(head["sse"], "AES256")
            url, _, _ = bp.build_presigned_get_url(loop_cfg, TEST_KEY, expires_seconds=300)
            with urllib.request.urlopen(url, timeout=5) as resp:
                self.assertEqual(resp.status, 200)
                self.assertEqual(resp.read(), TEST_BODY)

            # Expired presigned URL is rejected with HTTP 403
            past = dt.datetime.now(dt.timezone.utc) - dt.timedelta(seconds=600)
            expired_url, _, _ = bp.build_presigned_get_url(loop_cfg, TEST_KEY, expires_seconds=60, now_utc=past)
            with self.assertRaises(urllib.error.HTTPError) as ctx:
                urllib.request.urlopen(expired_url, timeout=5)
            try:
                self.assertEqual(ctx.exception.code, 403)
            finally:
                ctx.exception.close()

            # CLI end-to-end with SHA mismatch fails closed without leaking secret
            with tempfile.TemporaryDirectory() as td:
                tdp = Path(td)
                url_file = tdp / "dl.url"
                meta_file = tdp / "meta.json"
                env = {**os.environ, **loop_cfg}
                r_bad = subprocess.run(
                    [
                        sys.executable, str(SCRIPT),
                        "--key", TEST_KEY,
                        "--expected-sha256", "0" * 64,
                        "--out-url", str(url_file),
                        "--metadata-out", str(meta_file),
                        "--allow-loopback-http",
                    ],
                    env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, check=False,
                )
                self.assertEqual(r_bad.returncode, 74)
                self.assertFalse(url_file.exists())
                self.assertNotIn(TEST_APP_KEY, r_bad.stdout + r_bad.stderr)
                self.assertNotIn(TEST_KEY_ID, r_bad.stdout + r_bad.stderr)

                r_ok = subprocess.run(
                    [
                        sys.executable, str(SCRIPT),
                        "--key", TEST_KEY,
                        "--expected-sha256", TEST_SHA,
                        "--expires-seconds", "900",
                        "--download-name", "giri-os-0.1.0-beta.1-amd64.iso",
                        "--out-url", str(url_file),
                        "--metadata-out", str(meta_file),
                        "--allow-loopback-http",
                    ],
                    env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, check=False,
                )
                self.assertEqual(r_ok.returncode, 0, r_ok.stderr)
                self.assertNotIn("X-Amz-Signature=", r_ok.stdout + r_ok.stderr)
                self.assertNotIn(TEST_APP_KEY, r_ok.stdout + r_ok.stderr)
                meta = json.loads(meta_file.read_text(encoding="utf-8"))
                self.assertEqual(meta["meta_sha256"], TEST_SHA)
                self.assertTrue(meta["head_verified"])
                self.assertNotIn("X-Amz-Signature=", meta_file.read_text(encoding="utf-8"))
                emitted_url = url_file.read_text(encoding="utf-8").strip()
                with urllib.request.urlopen(emitted_url, timeout=5) as resp:
                    self.assertEqual(resp.status, 200)
                    self.assertEqual(resp.read(), TEST_BODY)
        finally:
            srv.shutdown()
            srv.server_close()


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
"""Offline unit & loopback mock tests for tools/giri-dual-publish.py and tools/giri-b2-publish.sh.

MOCK ONLY — zero real Backblaze B2 calls, zero real GitHub App private keys,
zero live uploads, zero network access outside 127.0.0.1.
"""

from __future__ import annotations

import base64
import datetime as dt
import hashlib
import http.server
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import unittest
import urllib.parse
from pathlib import Path
from typing import Any, Dict, List, Optional

REPO_ROOT = Path(__file__).resolve().parent.parent
TOOL_PATH = REPO_ROOT / "tools" / "giri-dual-publish.py"
B2_SCRIPT = REPO_ROOT / "tools" / "giri-b2-publish.sh"
WORKFLOW_CI = REPO_ROOT / ".github" / "workflows" / "native-build-test.yml"

SPEC = importlib.util.spec_from_file_location("giri_dual_publish", TOOL_PATH)
assert SPEC and SPEC.loader
dp = importlib.util.module_from_spec(SPEC)
sys.modules["giri_dual_publish"] = dp
SPEC.loader.exec_module(dp)

DUMMY_PEM = "-----BEGIN " + "RSA PRIVATE KEY-----\nDISPOSABLE-MOCK-KEY-NOT-REAL\n-----END " + "RSA PRIVATE KEY-----\n"


def _find_posix_sh() -> Optional[str]:
    found = shutil.which("sh")
    if found:
        return found
    candidate = Path(
        r"C:\Users\abhin\AppData\Local\Microsoft\WinGet\Packages"
        r"\Git.MinGit_Microsoft.Winget.Source_8wekyb3d8bbwe\usr\bin\sh.exe"
    )
    if candidate.is_file():
        return str(candidate)
    return None


class _MockGitHubServer:
    def __init__(self) -> None:
        self.repo_private = True
        self.repo_status = 200
        self.repo_full_name_override = ""
        self.list_releases_status = 200
        self.token_status = 201
        self.token_expires = "2027-06-01T00:00:00Z"
        self.issued_token = "ghs_DISPOSABLE_MOCK_TOKEN_0123456789"
        self.fail_asset_name = ""
        self.fail_asset_status = 500
        self.fail_once_status = 0
        self.corrupt_digest_for = ""
        self.releases: Dict[int, Dict[str, Any]] = {}
        self.release_assets: Dict[int, List[Dict[str, Any]]] = {}
        self.assets: Dict[str, bytes] = {}
        self.upload_order: List[str] = []
        self.requests: List[Dict[str, Any]] = []
        self._next_id = 100
        self._lock = threading.Lock()
        parent = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, format: str, *args: Any) -> None:
                return

            def _send(self, code: int, body: Any) -> None:
                raw = json.dumps(body).encode("utf-8") if not isinstance(body, (bytes, bytearray)) else body
                self.send_response(code)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(raw)))
                self.end_headers()
                self.wfile.write(raw)

            def _record(self, length: int) -> bytes:
                data = self.rfile.read(length) if length > 0 else b""
                with parent._lock:
                    parent.requests.append({
                        "method": self.command,
                        "path": self.path,
                        "auth": self.headers.get("Authorization", ""),
                        "len": len(data),
                    })
                return data

            def do_GET(self) -> None:
                self._record(0)
                path = urllib.parse.urlsplit(self.path).path
                if path.endswith("/releases"):
                    if parent.list_releases_status != 200:
                        self._send(parent.list_releases_status, {"message": "list failed"})
                        return
                    with parent._lock:
                        self._send(200, list(parent.releases.values()))
                    return
                m_assets = re.fullmatch(r"/repos/[^/]+/[^/]+/releases/(\d+)/assets", path)
                if m_assets:
                    rid = int(m_assets.group(1))
                    with parent._lock:
                        self._send(200, list(parent.release_assets.get(rid, [])))
                    return
                m_rel = re.fullmatch(r"/repos/[^/]+/[^/]+/releases/(\d+)", path)
                if m_rel:
                    rid = int(m_rel.group(1))
                    with parent._lock:
                        rel = parent.releases.get(rid)
                    if rel is None:
                        self._send(404, {"message": "not found"})
                    else:
                        self._send(200, rel)
                    return
                if path.startswith("/repos/"):
                    if parent.repo_status != 200:
                        self._send(parent.repo_status, {"message": "denied"})
                        return
                    full_name = parent.repo_full_name_override or path[7:]
                    self._send(200, {"full_name": full_name, "private": parent.repo_private})
                    return
                self._send(404, {"message": "not found"})

            def do_POST(self) -> None:
                clen = int(self.headers.get("Content-Length", "0"))
                data = self._record(clen)
                if parent.fail_once_status:
                    st = parent.fail_once_status
                    parent.fail_once_status = 0
                    self._send(st, {"message": "transient"})
                    return
                if self.path.endswith("/access_tokens"):
                    if parent.token_status not in (200, 201):
                        self._send(parent.token_status, {"message": "bad jwt"})
                        return
                    self._send(parent.token_status, {"token": parent.issued_token, "expires_at": parent.token_expires})
                    return
                if self.path.endswith("/releases"):
                    body = json.loads(data.decode("utf-8"))
                    repo = self.path[len("/repos/"):-len("/releases")]
                    with parent._lock:
                        parent._next_id += 1
                        rid = parent._next_id
                        rel = {
                            "id": rid,
                            "tag_name": body["tag_name"],
                            "name": body.get("name", ""),
                            "body": body.get("body", ""),
                            "draft": body.get("draft", True),
                            "prerelease": body.get("prerelease", False),
                            "html_url": f"https://github.com/{repo}/releases/tag/{body['tag_name']}",
                            "upload_url": f"http://127.0.0.1:{parent.port}/upload/{rid}{{?name,label}}",
                        }
                        parent.releases[rid] = rel
                        parent.release_assets[rid] = []
                    self._send(201, rel)
                    return
                if self.path.startswith("/upload/"):
                    rid = int(self.path.split("/upload/", 1)[1].split("?", 1)[0])
                    name = self.path.split("name=", 1)[1].split("&", 1)[0]
                    if name == parent.fail_asset_name:
                        self._send(parent.fail_asset_status, {"message": "upload failed"})
                        return
                    digest = hashlib.sha256(data).hexdigest()
                    if name == parent.corrupt_digest_for:
                        digest = "0" * 64
                    asset_obj = {"name": name, "size": len(data), "digest": f"sha256:{digest}"}
                    with parent._lock:
                        parent.assets[name] = data
                        parent.upload_order.append(name)
                        parent.release_assets.setdefault(rid, []).append(asset_obj)
                    self._send(201, asset_obj)
                    return
                self._send(404, {"message": "not found"})

            def do_PATCH(self) -> None:
                clen = int(self.headers.get("Content-Length", "0"))
                data = self._record(clen)
                rid = int(self.path.rsplit("/", 1)[1])
                body = json.loads(data.decode("utf-8"))
                with parent._lock:
                    parent.releases[rid]["draft"] = body.get("draft", False)
                    rel = dict(parent.releases[rid])
                self._send(200, rel)

        self._srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.port = self._srv.server_address[1]
        self.base_url = f"http://127.0.0.1:{self.port}"
        self._thread = threading.Thread(target=self._srv.serve_forever, daemon=True)
        self._thread.start()

    def close(self) -> None:
        self._srv.shutdown()
        self._srv.server_close()


def _make_release_dir(root: Path, include_secret: bool = False) -> Dict[str, Any]:
    root.mkdir(parents=True, exist_ok=True)
    p1 = b"giri-os-test-pkg-payload-alpha"
    p2 = b"giri-os-test-iso-metadata-beta"
    (root / "giri-pkg.deb").write_bytes(p1)
    (root / "notes.txt").write_bytes(p2)
    manifest: Dict[str, Any] = {
        "schema_version": 1,
        "product": "giri-os",
        "channel": "beta",
        "arch": "amd64",
        "version": "0.1.0-beta.1",
        "release_serial": 1,
        "issued_at_utc": "2026-12-30T10:00:00Z",
        "expires_at_utc": "2027-06-01T00:00:00Z",
        "backend_locations": {
            "primary": "b2://giri-os-releases/giri-os/v1/beta/0.1.0-beta.1",
            "secondary": "github://abhinavgiri45/giri-os-private-releases@v0.1.0-beta.1",
        },
        "artifacts": [
            {"name": "giri-pkg", "version": "0.1", "arch": "amd64", "kind": "deb",
             "relative_path": "giri-pkg.deb", "size_bytes": len(p1), "sha256": hashlib.sha256(p1).hexdigest()},
            {"name": "notes", "version": "0.1", "arch": "amd64", "kind": "notes",
             "relative_path": "notes.txt", "size_bytes": len(p2), "sha256": hashlib.sha256(p2).hexdigest()},
        ],
    }
    if include_secret:
        manifest["backend_locations"]["primary"] += "?X-Amz-Signature=deadbeef"
    (root / "manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    (root / "manifest.json.asc").write_text("-----BEGIN PGP SIGNATURE-----\nMOCK\n-----END PGP SIGNATURE-----\n", encoding="utf-8")
    return manifest


class TestDualPrivateDistribution(unittest.TestCase):
    def test_exact_canonical_config_names_and_reject_alias(self) -> None:
        self.assertEqual(dp.SECRET_NAMES, (
            "GIRI_B2_KEY_ID",
            "GIRI_B2_APPLICATION_KEY",
            "GIRI_GITHUB_FALLBACK_PRIVATE_KEY",
        ))
        self.assertEqual(dp.VARIABLE_NAMES, (
            "GIRI_B2_BUCKET",
            "GIRI_B2_ENDPOINT",
            "GIRI_B2_REGION",
            "GIRI_GITHUB_FALLBACK_APP_ID",
            "GIRI_GITHUB_FALLBACK_INSTALLATION_ID",
            "GIRI_GITHUB_FALLBACK_REPOSITORY",
        ))
        ok, err = dp.validate_b2_config({
            "GIRI_B2_KEY_ID": "k",
            "GIRI_B2_APPLICATION_KEY": "s",
            "GIRI_B2_BUCKET_NAME": "giri-os-releases",
            "GIRI_B2_REGION": "us-west-004",
            "GIRI_B2_ENDPOINT": "https://s3.us-west-004.backblazeb2.com",
        })
        self.assertFalse(ok)
        self.assertIn("GIRI_B2_BUCKET", err)

        ok2, err2 = dp.validate_b2_config({
            "GIRI_B2_KEY_ID": "k",
            "GIRI_B2_APPLICATION_KEY": "s",
            "GIRI_B2_BUCKET": "giri-os-releases",
            "GIRI_B2_REGION": "us-west-004",
            "GIRI_B2_ENDPOINT": "https://s3.us-west-004.backblazeb2.com",
        })
        self.assertTrue(ok2, err2)

        ok_pub, _ = dp.validate_private_fallback_repo("abhinavgiri45/giri-os")
        self.assertFalse(ok_pub)
        ok_priv, _ = dp.validate_private_fallback_repo("abhinavgiri45/giri-os-private-releases")
        self.assertTrue(ok_priv)

        ok_gh, _ = dp.validate_github_fallback_config({
            "GIRI_GITHUB_FALLBACK_APP_ID": "12345",
            "GIRI_GITHUB_FALLBACK_INSTALLATION_ID": "",
            "GIRI_GITHUB_FALLBACK_REPOSITORY": "abhinavgiri45/giri-os-private-releases",
            "GIRI_GITHUB_FALLBACK_PRIVATE_KEY": DUMMY_PEM,
        })
        self.assertFalse(ok_gh)

    def test_jwt_generation_and_token_exchange_mock(self) -> None:
        jwt_tok = dp.build_github_app_jwt(
            "987654", DUMMY_PEM, now_epoch=1798624800, lifetime_sec=540,
            signer=lambda data, pem: hashlib.sha256(data).digest(),
        )
        parts = jwt_tok.split(".")
        self.assertEqual(len(parts), 3)
        pad = parts[1] + "=" * ((4 - len(parts[1]) % 4) % 4)
        payload = json.loads(base64.urlsafe_b64decode(pad).decode("utf-8"))
        self.assertEqual(payload["iss"], "987654")
        self.assertEqual(payload["exp"] - payload["iat"], 600)

        with self.assertRaises(dp.PublishError):
            dp.build_github_app_jwt("987654", DUMMY_PEM, lifetime_sec=700, signer=lambda d, p: b"sig")

        srv = _MockGitHubServer()
        try:
            tok, exp = dp.exchange_installation_token(
                srv.base_url, jwt_tok, "555666", "abhinavgiri45/giri-os-private-releases",
                allow_loopback=True,
                now_utc=dt.datetime(2026, 12, 30, 12, 0, tzinfo=dt.timezone.utc),
            )
            self.assertEqual(tok, srv.issued_token)
            self.assertEqual(exp, "2027-06-01T00:00:00Z")

            srv.token_expires = "2026-01-01T00:00:00Z"
            with self.assertRaises(dp.PublishError) as ctx:
                dp.exchange_installation_token(
                    srv.base_url, jwt_tok, "555666", "abhinavgiri45/giri-os-private-releases",
                    allow_loopback=True,
                    now_utc=dt.datetime(2026, 12, 30, 12, 0, tzinfo=dt.timezone.utc),
                )
            self.assertEqual(ctx.exception.code, "TOKEN_EXPIRED")
        finally:
            srv.close()

    def test_openssl_rs256_jwt_sign_and_verify(self) -> None:
        if shutil.which("openssl") is None:
            self.skipTest("openssl CLI unavailable on this host (runs live in Debian 12 CI)")
        with tempfile.TemporaryDirectory() as td:
            priv_p = Path(td) / "test-priv.pem"
            pub_p = Path(td) / "test-pub.pem"
            subprocess.run(
                ["openssl", "genpkey", "-algorithm", "RSA", "-pkeyopt", "rsa_keygen_bits:2048", "-out", str(priv_p)],
                check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
            )
            subprocess.run(
                ["openssl", "pkey", "-in", str(priv_p), "-pubout", "-out", str(pub_p)],
                check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
            )
            jwt_tok = dp.build_github_app_jwt("6464687", priv_p.read_text(encoding="ascii"))
            h_b64, p_b64, s_b64 = jwt_tok.split(".")
            sig = base64.urlsafe_b64decode(s_b64 + "=" * ((4 - len(s_b64) % 4) % 4))
            sig_p = Path(td) / "jwt.sig"
            sig_p.write_bytes(sig)
            ver = subprocess.run(
                ["openssl", "dgst", "-sha256", "-verify", str(pub_p), "-signature", str(sig_p)],
                input=f"{h_b64}.{p_b64}".encode("ascii"),
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False,
            )
            self.assertEqual(ver.returncode, 0, ver.stderr.decode("utf-8", errors="replace"))

    def test_private_github_publish_atomic_draft_and_guards(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            rdir = Path(td) / "rel"
            ldir = Path(td) / "locks"
            manifest = _make_release_dir(rdir)
            srv = _MockGitHubServer()
            try:
                # 1. Public repo flagged by API is strictly refused
                srv.repo_private = False
                refused = dp.publish_private_github_release(
                    rdir, manifest, srv.base_url, "abhinavgiri45/giri-os-private-releases",
                    srv.issued_token, allow_loopback=True, max_retries=1, lock_dir=ldir,
                )
                self.assertFalse(refused["ok"])
                self.assertEqual(refused["error_code"], "REFUSING_PUBLIC_FALLBACK_REPO")
                self.assertEqual(len(srv.releases), 0)

                # 2. Access denied (403) fails cleanly without leaking token
                srv.repo_private = True
                srv.repo_status = 403
                denied = dp.publish_private_github_release(
                    rdir, manifest, srv.base_url, "abhinavgiri45/giri-os-private-releases",
                    srv.issued_token, allow_loopback=True, max_retries=1, lock_dir=ldir,
                )
                self.assertFalse(denied["ok"])
                self.assertEqual(denied["error_code"], "ACCESS_DENIED")
                self.assertNotIn(srv.issued_token, json.dumps(denied))

                # 3. Interrupted upload on 2nd asset leaves release as DRAFT (never published!)
                srv.repo_status = 200
                srv.fail_asset_name = "notes.txt"
                partial = dp.publish_private_github_release(
                    rdir, manifest, srv.base_url, "abhinavgiri45/giri-os-private-releases",
                    srv.issued_token, allow_loopback=True, max_retries=1, lock_dir=ldir,
                )
                self.assertFalse(partial["ok"])
                self.assertEqual(partial["error_code"], "ASSET_UPLOAD_FAILED")
                self.assertTrue(list(srv.releases.values())[0]["draft"])

                # 4. Retry on the orphaned draft SUCCEEDS cleanly, skips already-verified asset 1!
                srv.fail_asset_name = ""
                srv.upload_order.clear()
                retry_ok = dp.publish_private_github_release(
                    rdir, manifest, srv.base_url, "abhinavgiri45/giri-os-private-releases",
                    srv.issued_token, allow_loopback=True, max_retries=2, lock_dir=ldir,
                )
                self.assertTrue(retry_ok["ok"], retry_ok)
                self.assertTrue(retry_ok["reused_draft"])
                self.assertEqual(retry_ok["skipped_verified_assets"], ["giri-pkg.deb"])
                self.assertEqual(srv.upload_order, ["notes.txt", "manifest.json.asc", "manifest.json"])
                self.assertEqual(len(srv.releases), 1)
                self.assertFalse(list(srv.releases.values())[0]["draft"])
                self.assertTrue(list(srv.releases.values())[0]["prerelease"])

                # 5. Retrying against an already PUBLISHED release is refused!
                pub_block = dp.publish_private_github_release(
                    rdir, manifest, srv.base_url, "abhinavgiri45/giri-os-private-releases",
                    srv.issued_token, allow_loopback=True, max_retries=1, lock_dir=ldir,
                )
                self.assertFalse(pub_block["ok"])
                self.assertEqual(pub_block["error_code"], "RELEASE_ALREADY_PUBLISHED")

                # 6. Digest mismatch on fresh draft leaves release as DRAFT
                srv.releases.clear()
                srv.release_assets.clear()
                srv.corrupt_digest_for = "giri-pkg.deb"
                bad_dig = dp.publish_private_github_release(
                    rdir, manifest, srv.base_url, "abhinavgiri45/giri-os-private-releases",
                    srv.issued_token, allow_loopback=True, max_retries=1, lock_dir=ldir,
                )
                self.assertFalse(bad_dig["ok"])
                self.assertEqual(bad_dig["error_code"], "ASSET_SHA256_MISMATCH")
                self.assertTrue(list(srv.releases.values())[0]["draft"])

                # 7. Independent health check passes when private repo reachable
                hc = dp.check_private_github_health(srv.base_url, "abhinavgiri45/giri-os-private-releases", srv.issued_token, allow_loopback=True)
                self.assertTrue(hc["reachable"])
            finally:
                srv.close()

    def test_orphaned_draft_conflict_and_concurrency_guards(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            rdir = Path(td) / "rel"
            ldir = Path(td) / "locks"
            manifest = _make_release_dir(rdir)
            man_sha = dp.sha256_file(rdir / "manifest.json")
            srv = _MockGitHubServer()
            try:
                # 1. Wrong repository identity from API
                srv.repo_full_name_override = "evil/other-repo"
                r_repo = dp.publish_private_github_release(
                    rdir, manifest, srv.base_url, "abhinavgiri45/giri-os-private-releases",
                    srv.issued_token, allow_loopback=True, max_retries=1, lock_dir=ldir,
                )
                self.assertEqual(r_repo["error_code"], "REPO_IDENTITY_MISMATCH")
                srv.repo_full_name_override = ""

                # 2. Releases list API error (500) fails closed
                srv.list_releases_status = 500
                r_list = dp.publish_private_github_release(
                    rdir, manifest, srv.base_url, "abhinavgiri45/giri-os-private-releases",
                    srv.issued_token, allow_loopback=True, max_retries=1, lock_dir=ldir,
                )
                self.assertEqual(r_list["error_code"], "RELEASE_LIST_FAILED")
                srv.list_releases_status = 200

                # 3. Wrong html_url repo on existing draft
                srv.releases[10] = {
                    "id": 10, "tag_name": "v0.1.0-beta.1", "draft": True,
                    "body": f"Canonical release manifest SHA-256: {man_sha}",
                    "html_url": "https://github.com/other/repo/releases/tag/v0.1.0-beta.1",
                    "upload_url": f"{srv.base_url}/upload/10{{?name}}",
                }
                r_url = dp.publish_private_github_release(
                    rdir, manifest, srv.base_url, "abhinavgiri45/giri-os-private-releases",
                    srv.issued_token, allow_loopback=True, max_retries=1, lock_dir=ldir,
                )
                self.assertEqual(r_url["error_code"], "RELEASE_REPO_MISMATCH")

                # 4. Existing draft with conflicting manifest SHA-256
                srv.releases[10]["html_url"] = "https://github.com/abhinavgiri45/giri-os-private-releases/releases/tag/v0.1.0-beta.1"
                srv.releases[10]["body"] = "Canonical release manifest SHA-256: " + ("f" * 64)
                r_mconf = dp.publish_private_github_release(
                    rdir, manifest, srv.base_url, "abhinavgiri45/giri-os-private-releases",
                    srv.issued_token, allow_loopback=True, max_retries=1, lock_dir=ldir,
                )
                self.assertEqual(r_mconf["error_code"], "DRAFT_MANIFEST_CONFLICT")

                # 5. Unexpected extra asset on draft
                srv.releases[10]["body"] = f"Canonical release manifest SHA-256: {man_sha}"
                srv.release_assets[10] = [{"name": "rogue.bin", "size": 5, "digest": "sha256:" + ("a" * 64)}]
                r_extra = dp.publish_private_github_release(
                    rdir, manifest, srv.base_url, "abhinavgiri45/giri-os-private-releases",
                    srv.issued_token, allow_loopback=True, max_retries=1, lock_dir=ldir,
                )
                self.assertEqual(r_extra["error_code"], "DRAFT_UNEXPECTED_ASSET")

                # 6. Conflicting asset digest on draft
                srv.release_assets[10] = [{"name": "giri-pkg.deb", "size": len(b"giri-os-test-pkg-payload-alpha"), "digest": "sha256:" + ("0" * 64)}]
                r_aconf = dp.publish_private_github_release(
                    rdir, manifest, srv.base_url, "abhinavgiri45/giri-os-private-releases",
                    srv.issued_token, allow_loopback=True, max_retries=1, lock_dir=ldir,
                )
                self.assertEqual(r_aconf["error_code"], "DRAFT_ASSET_CONFLICT")

                # 7. Unverifiable asset (missing digest) on draft
                srv.release_assets[10] = [{"name": "giri-pkg.deb", "size": len(b"giri-os-test-pkg-payload-alpha")}]
                r_unv = dp.publish_private_github_release(
                    rdir, manifest, srv.base_url, "abhinavgiri45/giri-os-private-releases",
                    srv.issued_token, allow_loopback=True, max_retries=1, lock_dir=ldir,
                )
                self.assertEqual(r_unv["error_code"], "DRAFT_ASSET_UNVERIFIABLE")

                # 8. Duplicate draft releases for same tag
                srv.release_assets[10] = []
                srv.releases[11] = dict(srv.releases[10], id=11)
                r_dup = dp.publish_private_github_release(
                    rdir, manifest, srv.base_url, "abhinavgiri45/giri-os-private-releases",
                    srv.issued_token, allow_loopback=True, max_retries=1, lock_dir=ldir,
                )
                self.assertEqual(r_dup["error_code"], "DUPLICATE_DRAFT_RELEASES")
                del srv.releases[11]

                # 9. Concurrent invocation lock blocks overlapping publisher
                lock_p = dp._acquire_publish_lock(ldir, "abhinavgiri45/giri-os-private-releases", "v0.1.0-beta.1")
                try:
                    r_lock = dp.publish_private_github_release(
                        rdir, manifest, srv.base_url, "abhinavgiri45/giri-os-private-releases",
                        srv.issued_token, allow_loopback=True, max_retries=1, lock_dir=ldir,
                    )
                    self.assertEqual(r_lock["error_code"], "CONCURRENT_PUBLISH_LOCKED")
                finally:
                    dp._release_publish_lock(lock_p)
            finally:
                srv.close()

    def test_b2_publish_script_manifest_overwrite_and_resume_end_to_end(self) -> None:
        sh_exe = _find_posix_sh()
        if not sh_exe:
            self.skipTest("POSIX sh unavailable on this host")
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            rdir = root / "rel"
            _make_release_dir(rdir)
            keyring = root / "pub.gpg"
            keyring.write_bytes(b"mock-keyring")
            store_dir = root / "mock-b2"
            store_dir.mkdir()
            log_file = root / "aws.log"
            bin_dir = root / "bin"
            bin_dir.mkdir()

            py_exe = Path(sys.executable).as_posix()
            # Python-backed shims for gpgv, sha256sum, jq, and stateful mock aws
            (bin_dir / "gpgv").write_text("#!/bin/sh\nexit 0\n", encoding="utf-8")
            (bin_dir / "sha256sum").write_text(
                f"#!/bin/sh\nexec '{py_exe}' -c \"import hashlib,sys; sys.stdout.reconfigure(newline='\\n'); "
                f"p=[a for a in sys.argv[1:] if a!='--'][0]; "
                f"print(hashlib.sha256(open(p,'rb').read()).hexdigest()+'  '+p)\" \"$@\"\n",
                encoding="utf-8",
            )
            jq_py = root / "jq_shim.py"
            jq_py.write_text(
                "import json, sys\n"
                "sys.stdout.reconfigure(newline='\\n')\n"
                "args = [a for a in sys.argv[1:] if a != '-r']\n"
                "expr, path = args[0], (args[1] if len(args) > 1 else None)\n"
                "data = json.load(open(path, encoding='utf-8') if path else sys.stdin)\n"
                "if expr == '.channel // empty': print(data.get('channel',''))\n"
                "elif expr == '.version // empty': print(data.get('version',''))\n"
                "elif expr == '.ContentLength // -1': print(data.get('ContentLength', -1))\n"
                "elif expr == '.Metadata.sha256 // empty': print(data.get('Metadata',{}).get('sha256',''))\n"
                "elif '(.size_bytes|tostring), (.kind' in expr:\n"
                "    for a in data.get('artifacts', []):\n"
                "        print(f\"{a['relative_path']}\\t{a['size_bytes']}\\t{a.get('kind','deb')}\\t{a['sha256']}\")\n"
                "elif '(.size_bytes|tostring), .sha256' in expr:\n"
                "    for a in data.get('artifacts', []):\n"
                "        print(f\"{a['relative_path']}\\t{a['size_bytes']}\\t{a['sha256']}\")\n"
                "else: sys.exit(2)\n",
                encoding="utf-8",
            )
            (bin_dir / "jq").write_text(f"#!/bin/sh\nexec '{py_exe}' '{jq_py.as_posix()}' \"$@\"\n", encoding="utf-8")

            aws_py = root / "aws_shim.py"
            aws_py.write_text(
                "import hashlib, json, os, sys\n"
                "from pathlib import Path\n"
                "sys.stdout.reconfigure(newline='\\n')\n"
                "store = Path(os.environ['MOCK_B2_STORE'])\n"
                "logf = Path(os.environ['MOCK_B2_LOG'])\n"
                "args = sys.argv[1:]\n"
                "with logf.open('a', encoding='utf-8') as lf: lf.write(' '.join(args) + '\\n')\n"
                "if args[:2] == ['s3api', 'head-object']:\n"
                "    key = args[args.index('--key') + 1]\n"
                "    if os.environ.get('MOCK_B2_HEAD_403') == key:\n"
                "        sys.stderr.write('An error occurred (403) when calling HeadObject: Forbidden\\n')\n"
                "        sys.exit(254)\n"
                "    p = store / key.replace('/', '__')\n"
                "    if not p.is_file():\n"
                "        sys.stderr.write('An error occurred (404) when calling HeadObject: Not Found\\n')\n"
                "        sys.exit(254)\n"
                "    print(p.read_text(encoding='utf-8'))\n"
                "    sys.exit(0)\n"
                "if args[:2] == ['s3', 'cp']:\n"
                "    src, dst = args[2], args[3]\n"
                "    key = dst.split('/', 3)[3]\n"
                "    if os.environ.get('MOCK_B2_FAIL_CP') == key:\n"
                "        sys.stderr.write('injected upload interruption\\n')\n"
                "        sys.exit(1)\n"
                "    meta = args[args.index('--metadata') + 1].split('=', 1)[1]\n"
                "    sz = Path(src).stat().st_size\n"
                "    p = store / key.replace('/', '__')\n"
                "    p.write_text(json.dumps({'ContentLength': sz, 'Metadata': {'sha256': meta}}), encoding='utf-8')\n"
                "    sys.exit(0)\n"
                "sys.exit(2)\n",
                encoding="utf-8",
            )
            (bin_dir / "aws").write_text(f"#!/bin/sh\nexec '{py_exe}' '{aws_py.as_posix()}' \"$@\"\n", encoding="utf-8", newline="\n")
            for _shim in ("gpgv", "sha256sum", "jq", "aws"):
                (_sp := bin_dir / _shim).write_text(_sp.read_text(encoding="utf-8").replace("\r\n", "\n"), encoding="utf-8", newline="\n")
                _sp.chmod(0o755)

            base_env = {
                **os.environ,
                "PATH": f"{bin_dir.as_posix()}{os.pathsep}{Path(sh_exe).parent.as_posix()}{os.pathsep}{os.environ.get('PATH', '')}",
                "GIRI_B2_KEY_ID": "MOCK_KEY_ID_SECRET",
                "GIRI_B2_APPLICATION_KEY": "MOCK_APP_KEY_SECRET",
                "GIRI_B2_BUCKET": "giri-os-releases",
                "GIRI_B2_REGION": "us-west-004",
                "GIRI_B2_ENDPOINT": "https://s3.us-west-004.backblazeb2.com",
                "MOCK_B2_STORE": str(store_dir),
                "MOCK_B2_LOG": str(log_file),
            }

            def run_b2(extra_env: Optional[Dict[str, str]] = None) -> subprocess.CompletedProcess[str]:
                env = {**base_env, **(extra_env or {})}
                return subprocess.run(
                    [sh_exe, B2_SCRIPT.as_posix(), "--release-dir", rdir.as_posix(), "--keyring", keyring.as_posix(), "--no-dry-run", "--approve-publish"],
                    env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, check=False,
                )

            # 1. Interrupted upload on notes.txt -> manifest must NOT be uploaded
            r_int = run_b2({"MOCK_B2_FAIL_CP": "giri-os/v1/beta/0.1.0-beta.1/notes.txt"})
            self.assertNotEqual(r_int.returncode, 0)
            self.assertNotIn("MOCK_APP_KEY_SECRET", r_int.stdout + r_int.stderr)
            self.assertFalse((store_dir / "giri-os__v1__beta__0.1.0-beta.1__manifest.json").exists())

            # 2. Resume completes: skips giri-pkg.deb, uploads notes.txt, .asc, manifest.json LAST
            log_file.write_text("", encoding="utf-8")
            r_ok = run_b2()
            self.assertEqual(r_ok.returncode, 0, r_ok.stderr)
            self.assertIn("GIRI_B2_SKIP_VERIFIED key=giri-os/v1/beta/0.1.0-beta.1/giri-pkg.deb", r_ok.stdout)
            cp_lines = [l for l in log_file.read_text(encoding="utf-8").splitlines() if l.startswith("s3 cp ")]
            self.assertEqual(len(cp_lines), 3)
            self.assertIn("notes.txt", cp_lines[0])
            self.assertIn("manifest.json.asc", cp_lines[1])
            self.assertIn("manifest.json ", cp_lines[2])

            # 3. Identical rerun is idempotent (zero s3 cp uploads!)
            log_file.write_text("", encoding="utf-8")
            r_idem = run_b2()
            self.assertEqual(r_idem.returncode, 0, r_idem.stderr)
            cp_lines = [l for l in log_file.read_text(encoding="utf-8").splitlines() if l.startswith("s3 cp ")]
            self.assertEqual(cp_lines, [])

            # 4. Conflicting existing manifest is NEVER overwritten (exit 73!)
            man_obj = store_dir / "giri-os__v1__beta__0.1.0-beta.1__manifest.json"
            conflict_blob = json.dumps({"ContentLength": 999, "Metadata": {"sha256": "0" * 64}})
            man_obj.write_text(conflict_blob, encoding="utf-8")
            log_file.write_text("", encoding="utf-8")
            r_conf = run_b2()
            self.assertEqual(r_conf.returncode, 73, r_conf.stdout + r_conf.stderr)
            self.assertEqual(man_obj.read_text(encoding="utf-8"), conflict_blob)
            self.assertEqual([l for l in log_file.read_text(encoding="utf-8").splitlines() if l.startswith("s3 cp ")], [])

            # 5. Existing manifest lacking Metadata.sha256 fails closed (exit 73!)
            man_obj.write_text(json.dumps({"ContentLength": (rdir / "manifest.json").stat().st_size, "Metadata": {}}), encoding="utf-8")
            r_unv = run_b2()
            self.assertEqual(r_unv.returncode, 73, r_unv.stdout + r_unv.stderr)

            # 6. Non-404 head-object error (403) fails closed (exit 74!) without uploading
            man_obj.unlink()
            log_file.write_text("", encoding="utf-8")
            r_403 = run_b2({"MOCK_B2_HEAD_403": "giri-os/v1/beta/0.1.0-beta.1/manifest.json"})
            self.assertEqual(r_403.returncode, 74, r_403.stdout + r_403.stderr)
            self.assertEqual([l for l in log_file.read_text(encoding="utf-8").splitlines() if l.startswith("s3 cp ")], [])

    def test_ci_workflow_path_filters_deps_and_pins(self) -> None:
        raw = WORKFLOW_CI.read_text(encoding="utf-8")
        try:
            import yaml  # type: ignore
            wf = yaml.safe_load(raw)
            on_blk = wf.get("on") or wf.get(True)
            for ev in ("push", "pull_request"):
                paths = set(on_blk[ev]["paths"])
                for req in ("CMakeLists.txt", "native/**", "tools/**", "tests/**", "debian/**", ".github/workflows/**"):
                    self.assertIn(req, paths, f"Missing {req} in {ev}.paths")
        except ImportError:
            for req in ("'CMakeLists.txt'", "'native/**'", "'tools/**'", "'tests/**'", "'debian/**'", "'.github/workflows/**'"):
                self.assertGreaterEqual(raw.count(req), 2, f"Expected {req} in both push & pull_request paths")
        self.assertIn(" python3 ", raw)
        self.assertIn(" openssl ", raw)
        self.assertIn("build-san/native/tests/giri_test_giri_dual_storage", raw)
        for m in re.finditer(r"uses:\s*([^\s#]+)", raw):
            ref = m.group(1)
            self.assertRegex(ref, r"@[0-9a-f]{40}$", f"Unpinned action: {ref}")

    def test_orchestration_order_partial_failure_and_redaction(self) -> None:
        order: List[str] = []

        def b2_ok() -> Dict[str, Any]:
            order.append("b2")
            return {"backend_id": "backblaze-b2", "attempted": True, "ok": True}

        def gh_ok() -> Dict[str, Any]:
            order.append("gh")
            return {"backend_id": "github-releases", "attempted": True, "ok": True}

        def b2_fail() -> Dict[str, Any]:
            order.append("b2")
            return {"backend_id": "backblaze-b2", "attempted": True, "ok": False, "error_code": "B2_OUTAGE"}

        def gh_fail() -> Dict[str, Any]:
            order.append("gh")
            return {"backend_id": "github-releases", "attempted": True, "ok": False, "error_code": "GH_OUTAGE"}

        r_both = dp.orchestrate_dual_publish("both", b2_ok, gh_ok)
        self.assertEqual(order, ["b2", "gh"])
        self.assertEqual(r_both["overall"], "COMPLETE")
        self.assertEqual(r_both["exit_code"], dp.EXIT_OK)

        r_p1 = dp.orchestrate_dual_publish("both", b2_fail, gh_ok)
        self.assertEqual(r_p1["overall"], "PARTIAL")
        self.assertEqual(r_p1["exit_code"], dp.EXIT_PARTIAL)
        self.assertTrue(r_p1["secondary_github"]["ok"])
        self.assertFalse(r_p1["primary_b2"]["ok"])

        r_p2 = dp.orchestrate_dual_publish("both", b2_ok, gh_fail)
        self.assertEqual(r_p2["overall"], "PARTIAL")
        self.assertEqual(r_p2["exit_code"], dp.EXIT_PARTIAL)
        self.assertTrue(r_p2["primary_b2"]["ok"])

        r_pri = dp.orchestrate_dual_publish("primary-only", b2_ok, gh_fail)
        self.assertEqual(r_pri["overall"], "COMPLETE")
        self.assertFalse(r_pri["secondary_github"]["attempted"])

        r_sec = dp.orchestrate_dual_publish("secondary-only", b2_fail, gh_ok)
        self.assertEqual(r_sec["overall"], "COMPLETE")
        self.assertFalse(r_sec["primary_b2"]["attempted"])

        leaked = f"err {DUMMY_PEM} https://s3.us-west-004.backblazeb2.com/giri-os-releases/a.iso?X-Amz-Signature=supersecret123"
        clean = dp.redact_secrets(leaked, ["supersecret123"])
        self.assertNotIn("DISPOSABLE-MOCK-KEY", clean)
        self.assertNotIn("supersecret123", clean)
        self.assertIn("[REDACTED-PEM-PRIVATE-KEY]", clean)
        self.assertEqual(
            dp.strip_url_query("https://s3.us-west-004.backblazeb2.com/x?X-Amz-Signature=abc"),
            "https://s3.us-west-004.backblazeb2.com/x?[REDACTED]",
        )

    def test_manifest_rejects_secret_query_leak(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            rdir = Path(td)
            _make_release_dir(rdir, include_secret=True)
            with self.assertRaises(dp.PublishError) as ctx:
                dp.load_and_verify_release_dir(rdir, rdir / "unused.gpg", skip_gpg_for_mock=True)
            self.assertEqual(ctx.exception.code, "MANIFEST_SECRET_LEAK")


if __name__ == "__main__":
    unittest.main()

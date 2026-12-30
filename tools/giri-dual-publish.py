#!/usr/bin/env python3
"""Giri OS — Dual Private Release Publisher (B2 PRIMARY + Private GitHub SECONDARY).

Architecture (owner-approved 2026-12-30):
  PRIMARY:   Backblaze B2 private bucket (`giri-os-releases`, `us-west-004`,
             `https://s3.us-west-004.backblazeb2.com`, SSE-B2 AES256, Object Lock OFF).
  SECONDARY: Separate private GitHub repository (`abhinavgiri45/giri-os-private-releases`)
             for emergency fallback only, authenticated via dedicated GitHub App
             `Giri OS Private Release Publisher` (short-lived installation access tokens).

Exact canonical environment contract (NO alternate aliases):
  Secrets:
    - GIRI_B2_KEY_ID
    - GIRI_B2_APPLICATION_KEY
    - GIRI_GITHUB_FALLBACK_PRIVATE_KEY
  Variables:
    - GIRI_B2_BUCKET
    - GIRI_B2_ENDPOINT
    - GIRI_B2_REGION
    - GIRI_GITHUB_FALLBACK_APP_ID
    - GIRI_GITHUB_FALLBACK_INSTALLATION_ID
    - GIRI_GITHUB_FALLBACK_REPOSITORY

Safety invariants:
  - Safe default: --dry-run (live uploads require BOTH --no-dry-run AND --approve-publish).
  - Never prints/logs secrets, PEM private keys, JWTs, installation tokens, or signed URL queries.
  - Refuses public source repository `abhinavgiri45/giri-os` AND verifies `private == true` via API.
  - Verifies canonical manifest + gpgv signature + exact file sizes + SHA-256 before any upload.
  - Uploads artifacts FIRST into a draft release, verifies uploaded size/SHA-256, uploads
    manifest.json.asc + manifest.json LAST, and flips draft=false only after every asset passes.
  - Reports B2 and GitHub independently; a one-sided failure is reported as PARTIAL (exit 75),
    never as a complete dual-backend release.
"""

from __future__ import annotations

import argparse
import base64
import datetime as dt
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path
from typing import Any, Callable, Dict, List, Optional, Tuple

GITHUB_APP_NAME = "Giri OS Private Release Publisher"
PUBLIC_SOURCE_REPO = "abhinavgiri45/giri-os"
DEFAULT_FALLBACK_REPO = "abhinavgiri45/giri-os-private-releases"
GITHUB_MAX_ASSET_BYTES = 2 * 1024 * 1024 * 1024  # Strictly < 2 GiB
ALLOWED_GITHUB_HOSTS = {
    "api.github.com",
    "uploads.github.com",
    "github.com",
    "objects.githubusercontent.com",
    "release-assets.githubusercontent.com",
}
ALLOWED_CHANNELS = {"stable", "beta", "preview"}
TRANSIENT_HTTP_CODES = {408, 429, 500, 502, 503, 504}
CREDENTIAL_PATTERNS = re.compile(
    r"(-----BEGIN |X-Amz-Signature=|AKIA[0-9A-Z]{16}|gh[ps]_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{20,})"
)

# Exact canonical names — NO aliases!
SECRET_NAMES = (
    "GIRI_B2_KEY_ID",
    "GIRI_B2_APPLICATION_KEY",
    "GIRI_GITHUB_FALLBACK_PRIVATE_KEY",
)
VARIABLE_NAMES = (
    "GIRI_B2_BUCKET",
    "GIRI_B2_ENDPOINT",
    "GIRI_B2_REGION",
    "GIRI_GITHUB_FALLBACK_APP_ID",
    "GIRI_GITHUB_FALLBACK_INSTALLATION_ID",
    "GIRI_GITHUB_FALLBACK_REPOSITORY",
)

EXIT_OK = 0
EXIT_USAGE = 64
EXIT_DATA = 65
EXIT_NOINPUT = 66
EXIT_UNAVAILABLE = 69
EXIT_VERIFY_FAIL = 74
EXIT_PARTIAL = 75
EXIT_REFUSED_PUBLIC = 77
EXIT_CONFIG = 78


class PublishError(RuntimeError):
    def __init__(self, code: str, message: str, exit_code: int = EXIT_DATA, http_status: int = 0) -> None:
        super().__init__(message)
        self.code = code
        self.exit_code = exit_code
        self.http_status = http_status


def b64url_encode(data: bytes) -> str:
    return base64.urlsafe_b64encode(data).rstrip(b"=").decode("ascii")


def strip_url_query(url: str) -> str:
    parsed = urllib.parse.urlsplit(url)
    if not parsed.query:
        return url
    return urllib.parse.urlunsplit((parsed.scheme, parsed.netloc, parsed.path, "[REDACTED]", ""))


def redact_secrets(text: str, secrets: List[str]) -> str:
    out = text or ""
    for sec in secrets:
        if sec:
            out = out.replace(sec, "[REDACTED]")
    out = re.sub(
        r"-----BEGIN [A-Z0-9 ]*PRIVATE KEY-----.*?-----END [A-Z0-9 ]*PRIVATE KEY-----",
        "[REDACTED-PEM-PRIVATE-KEY]",
        out,
        flags=re.DOTALL,
    )
    out = re.sub(r"(\?|&)(X-Amz-Signature|X-Amz-Credential|X-Amz-Security-Token|token|sig)=[^&\s]+", r"\1\2=[REDACTED]", out, flags=re.IGNORECASE)
    return out


def parse_utc_iso8601(raw: str) -> Optional[dt.datetime]:
    s = (raw or "").strip()
    m = re.fullmatch(r"(\d{4})-(\d{2})-(\d{2})T(\d{2}):(\d{2}):(\d{2})(?:\.\d+)?Z", s)
    if not m:
        return None
    try:
        return dt.datetime(
            int(m.group(1)), int(m.group(2)), int(m.group(3)),
            int(m.group(4)), int(m.group(5)), int(m.group(6)),
            tzinfo=dt.timezone.utc,
        )
    except ValueError:
        return None


def is_timestamp_expired(expires_at_utc: str, now_utc: Optional[dt.datetime] = None) -> Tuple[bool, str]:
    exp = parse_utc_iso8601(expires_at_utc)
    if exp is None:
        return True, "Missing or malformed expiry timestamp (fail closed)."
    now = now_utc or dt.datetime.now(dt.timezone.utc)
    if now > exp:
        return True, f"Token/metadata expired at {expires_at_utc}."
    return False, ""


def is_safe_relative_path(rel: str) -> bool:
    if not rel or rel.startswith("/") or "\\" in rel:
        return False
    parts = rel.split("/")
    if any(p in ("", ".", "..") for p in parts):
        return False
    return bool(re.fullmatch(r"[A-Za-z0-9._+/~-]+", rel))


def is_allowed_github_url(url: str, allow_loopback: bool = False) -> bool:
    parsed = urllib.parse.urlsplit(url)
    host = (parsed.hostname or "").lower()
    if allow_loopback and parsed.scheme in ("http", "https") and host in ("127.0.0.1", "localhost"):
        return True
    if parsed.scheme != "https":
        return False
    return host in ALLOWED_GITHUB_HOSTS


def validate_b2_config(env: Dict[str, str]) -> Tuple[bool, str]:
    if "GIRI_B2_BUCKET_NAME" in env and "GIRI_B2_BUCKET" not in env:
        return False, "Deprecated alias GIRI_B2_BUCKET_NAME is not accepted; use canonical GIRI_B2_BUCKET."
    req = ("GIRI_B2_KEY_ID", "GIRI_B2_APPLICATION_KEY", "GIRI_B2_BUCKET", "GIRI_B2_REGION", "GIRI_B2_ENDPOINT")
    missing = [k for k in req if not env.get(k, "").strip()]
    if missing:
        return False, f"Missing canonical B2 configuration: {', '.join(missing)}"
    bucket = env["GIRI_B2_BUCKET"].strip()
    region = env["GIRI_B2_REGION"].strip()
    endpoint = env["GIRI_B2_ENDPOINT"].strip()
    if not re.fullmatch(r"[a-z0-9][a-z0-9-]{4,61}[a-z0-9]", bucket):
        return False, "Invalid GIRI_B2_BUCKET format."
    if not re.fullmatch(r"[a-z0-9-]+", region):
        return False, "Invalid GIRI_B2_REGION format."
    expected = f"https://s3.{region}.backblazeb2.com"
    if endpoint.rstrip("/") != expected:
        return False, f"GIRI_B2_ENDPOINT must equal {expected} (matches GIRI_B2_REGION)."
    return True, ""


def validate_private_fallback_repo(repo: str) -> Tuple[bool, str]:
    r = (repo or "").strip()
    if not re.fullmatch(r"[A-Za-z0-9._-]+/[A-Za-z0-9._-]+", r):
        return False, "GIRI_GITHUB_FALLBACK_REPOSITORY must have format 'owner/repo'."
    if r.lower() == PUBLIC_SOURCE_REPO.lower():
        return False, f"Refusing public source repository '{PUBLIC_SOURCE_REPO}' as private fallback target."
    return True, ""


def validate_github_fallback_config(env: Dict[str, str]) -> Tuple[bool, str]:
    req = (
        "GIRI_GITHUB_FALLBACK_APP_ID",
        "GIRI_GITHUB_FALLBACK_INSTALLATION_ID",
        "GIRI_GITHUB_FALLBACK_REPOSITORY",
        "GIRI_GITHUB_FALLBACK_PRIVATE_KEY",
    )
    missing = [k for k in req if not env.get(k, "").strip()]
    if missing:
        return False, f"Missing canonical GitHub fallback configuration: {', '.join(missing)}"
    app_id = env["GIRI_GITHUB_FALLBACK_APP_ID"].strip()
    inst_id = env["GIRI_GITHUB_FALLBACK_INSTALLATION_ID"].strip()
    repo = env["GIRI_GITHUB_FALLBACK_REPOSITORY"].strip()
    pem = env["GIRI_GITHUB_FALLBACK_PRIVATE_KEY"]
    if not re.fullmatch(r"[0-9]{1,20}", app_id):
        return False, "GIRI_GITHUB_FALLBACK_APP_ID must be numeric."
    if not re.fullmatch(r"[0-9]{1,20}", inst_id):
        return False, "GIRI_GITHUB_FALLBACK_INSTALLATION_ID must be numeric."
    ok_repo, err_repo = validate_private_fallback_repo(repo)
    if not ok_repo:
        return False, err_repo
    if "-----BEGIN " not in pem or "PRIVATE KEY-----" not in pem or "-----END " not in pem:
        return False, "GIRI_GITHUB_FALLBACK_PRIVATE_KEY must be a valid PEM private key."
    return True, ""


def build_github_app_jwt(
    app_id: str,
    pem_private_key: str,
    now_epoch: Optional[int] = None,
    lifetime_sec: int = 540,
    signer: Optional[Callable[[bytes, str], bytes]] = None,
) -> str:
    if not re.fullmatch(r"[0-9]{1,20}", (app_id or "").strip()):
        raise PublishError("INVALID_APP_ID", "GIRI_GITHUB_FALLBACK_APP_ID must be numeric.", EXIT_CONFIG)
    if lifetime_sec <= 0 or lifetime_sec > 540:
        # GitHub rejects JWTs with (exp - iat) > 600s; include 60s iat skew backdate => <= 540s future.
        raise PublishError("INVALID_JWT_LIFETIME", "JWT lifetime must be between 1 and 540 seconds.", EXIT_CONFIG)
    now = int(now_epoch if now_epoch is not None else time.time())
    iat = now - 60
    exp = now + lifetime_sec
    header = {"alg": "RS256", "typ": "JWT"}
    payload = {"iat": iat, "exp": exp, "iss": app_id.strip()}
    signing_input = (
        f"{b64url_encode(json.dumps(header, separators=(',', ':')).encode('ascii'))}."
        f"{b64url_encode(json.dumps(payload, separators=(',', ':')).encode('ascii'))}"
    ).encode("ascii")

    if signer is not None:
        sig = signer(signing_input, pem_private_key)
    else:
        sig = _openssl_rs256_sign(signing_input, pem_private_key)
    return f"{signing_input.decode('ascii')}.{b64url_encode(sig)}"


def _openssl_rs256_sign(data: bytes, pem_private_key: str) -> bytes:
    if shutil.which("openssl") is None:
        raise PublishError("MISSING_OPENSSL", "openssl CLI is required to sign GitHub App RS256 JWTs.", EXIT_UNAVAILABLE)
    fd, key_path = tempfile.mkstemp(prefix="giri-ghapp-", suffix=".pem")
    try:
        os.chmod(key_path, 0o600)
        with os.fdopen(fd, "w", encoding="ascii") as fh:
            fh.write(pem_private_key)
        proc = subprocess.run(
            ["openssl", "dgst", "-sha256", "-sign", key_path],
            input=data,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=False,
        )
        if proc.returncode != 0 or not proc.stdout:
            raise PublishError("JWT_SIGN_FAILED", "OpenSSL failed signing GitHub App JWT.", EXIT_CONFIG)
        return proc.stdout
    finally:
        try:
            sz = os.path.getsize(key_path)
            with open(key_path, "wb") as wf:
                wf.write(b"\x00" * sz)
        except OSError:
            pass
        try:
            os.unlink(key_path)
        except OSError:
            pass


class _SafeRedirectHandler(urllib.request.HTTPRedirectHandler):
    def __init__(self, allow_loopback: bool) -> None:
        super().__init__()
        self._allow_loopback = allow_loopback

    def redirect_request(self, req, fp, code, msg, headers, newurl):
        if not is_allowed_github_url(newurl, self._allow_loopback):
            raise PublishError("REDIRECT_DISALLOWED", "Refused untrusted redirect target from GitHub API.", EXIT_DATA, code)
        new_req = super().redirect_request(req, fp, code, msg, headers, newurl)
        if new_req is None:
            return None
        old_host = (urllib.parse.urlsplit(req.full_url).hostname or "").lower()
        new_host = (urllib.parse.urlsplit(newurl).hostname or "").lower()
        if old_host != new_host and "Authorization" in new_req.headers:
            del new_req.headers["Authorization"]
        return new_req


def _http_request(
    method: str,
    url: str,
    headers: Dict[str, str],
    body: Optional[bytes] = None,
    allow_loopback: bool = False,
    max_retries: int = 3,
    base_backoff_s: float = 0.25,
    timeout_s: int = 60,
    secrets_to_redact: Optional[List[str]] = None,
) -> Tuple[int, Dict[str, str], bytes]:
    if not is_allowed_github_url(url, allow_loopback):
        raise PublishError("DISALLOWED_URL", f"Disallowed GitHub URL host: {strip_url_query(url)}", EXIT_CONFIG)
    opener = urllib.request.build_opener(_SafeRedirectHandler(allow_loopback))
    redact_list = secrets_to_redact or []
    last_err = ""
    last_status = 0
    for attempt in range(max(1, max_retries)):
        req = urllib.request.Request(url, data=body, headers=headers, method=method)
        try:
            with opener.open(req, timeout=timeout_s) as resp:
                resp_headers = {k.lower(): v for k, v in resp.headers.items()}
                return int(resp.status), resp_headers, resp.read()
        except urllib.error.HTTPError as exc:
            last_status = int(exc.code)
            err_body = exc.read().decode("utf-8", errors="replace")
            resp_headers = {k.lower(): v for k, v in exc.headers.items()} if exc.headers else {}
            exc.close()
            last_err = redact_secrets(err_body[:400], redact_list)
            if last_status in TRANSIENT_HTTP_CODES and attempt + 1 < max_retries:
                time.sleep(min(4.0, base_backoff_s * (2 ** attempt)))
                continue
            return last_status, resp_headers, err_body.encode("utf-8", errors="replace")
        except urllib.error.URLError as exc:
            last_err = redact_secrets(str(exc.reason), redact_list)
            if attempt + 1 < max_retries:
                time.sleep(min(4.0, base_backoff_s * (2 ** attempt)))
                continue
            raise PublishError("NETWORK_ERROR", f"Network failure calling GitHub API: {last_err}", EXIT_UNAVAILABLE)
    raise PublishError("HTTP_ERROR", f"GitHub API request failed (HTTP {last_status}): {last_err}", EXIT_UNAVAILABLE, last_status)


def exchange_installation_token(
    api_base: str,
    app_jwt: str,
    installation_id: str,
    repository: str,
    allow_loopback: bool = False,
    now_utc: Optional[dt.datetime] = None,
    max_retries: int = 3,
) -> Tuple[str, str]:
    ok_repo, err_repo = validate_private_fallback_repo(repository)
    if not ok_repo:
        raise PublishError("REFUSED_PUBLIC_REPO", err_repo, EXIT_REFUSED_PUBLIC)
    repo_name = repository.split("/", 1)[1]
    url = f"{api_base.rstrip('/')}/app/installations/{installation_id.strip()}/access_tokens"
    payload = json.dumps({
        "repositories": [repo_name],
        "permissions": {"contents": "write", "metadata": "read"},
    }).encode("utf-8")
    status, _, raw = _http_request(
        "POST",
        url,
        {
            "Accept": "application/vnd.github+json",
            "Authorization": f"Bearer {app_jwt}",
            "Content-Type": "application/json",
            "User-Agent": "giri-os-dual-publisher/1.0",
        },
        body=payload,
        allow_loopback=allow_loopback,
        max_retries=max_retries,
        secrets_to_redact=[app_jwt],
    )
    if status not in (200, 201):
        raise PublishError(
            "TOKEN_EXCHANGE_FAILED",
            f"GitHub App installation token exchange failed (HTTP {status}).",
            EXIT_CONFIG if status in (401, 403, 404) else EXIT_UNAVAILABLE,
            status,
        )
    data = json.loads(raw.decode("utf-8"))
    token = data.get("token", "")
    expires_at = data.get("expires_at", "")
    if not token:
        raise PublishError("TOKEN_MISSING", "GitHub App token response omitted token.", EXIT_CONFIG, status)
    expired, reason = is_timestamp_expired(expires_at, now_utc=now_utc)
    if expired:
        raise PublishError("TOKEN_EXPIRED", redact_secrets(reason, [app_jwt, token]), EXIT_CONFIG, status)
    return token, expires_at


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        while True:
            chunk = fh.read(1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def load_and_verify_release_dir(release_dir: Path, keyring_path: Path, skip_gpg_for_mock: bool = False) -> Dict[str, Any]:
    if not release_dir.is_dir() or release_dir.is_symlink():
        raise PublishError("MISSING_RELEASE_DIR", "Release directory missing or symlink.", EXIT_NOINPUT)
    manifest_path = release_dir / "manifest.json"
    sig_path = release_dir / "manifest.json.asc"
    if not manifest_path.is_file() or manifest_path.is_symlink() or not sig_path.is_file() or sig_path.is_symlink():
        raise PublishError("MISSING_MANIFEST", "Non-symlink manifest.json and manifest.json.asc are required.", EXIT_NOINPUT)
    raw_manifest = manifest_path.read_text(encoding="utf-8")
    if CREDENTIAL_PATTERNS.search(raw_manifest):
        raise PublishError("MANIFEST_SECRET_LEAK", "Refusing manifest.json containing credential-like patterns.", EXIT_DATA)

    if not skip_gpg_for_mock:
        if not keyring_path.is_file() or keyring_path.is_symlink():
            raise PublishError("MISSING_KEYRING", "Public keyring missing or symlink.", EXIT_NOINPUT)
        if shutil.which("gpgv") is None:
            raise PublishError("MISSING_GPGV", "gpgv is required to verify signed release manifest.", EXIT_UNAVAILABLE)
        proc = subprocess.run(
            ["gpgv", "--keyring", str(keyring_path), str(sig_path), str(manifest_path)],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=False,
        )
        if proc.returncode != 0:
            raise PublishError("INVALID_SIGNATURE", "Detached GPG signature verification failed.", EXIT_DATA)

    manifest = json.loads(raw_manifest)
    if manifest.get("schema_version") != 1:
        raise PublishError("INVALID_SCHEMA", "manifest.json schema_version must be 1.", EXIT_DATA)
    channel = manifest.get("channel", "")
    version = manifest.get("version", "")
    if channel not in ALLOWED_CHANNELS:
        raise PublishError("INVALID_CHANNEL", f"Unsupported channel: {channel}", EXIT_DATA)
    if not re.fullmatch(r"[A-Za-z0-9._+~-]+", version) or ".." in version:
        raise PublishError("INVALID_VERSION", f"Unsafe release version: {version}", EXIT_DATA)

    # Check backend_locations metadata contains zero credentials/query strings
    locs = manifest.get("backend_locations")
    if isinstance(locs, dict):
        loc_dump = json.dumps(locs)
        if "?" in loc_dump or CREDENTIAL_PATTERNS.search(loc_dump):
            raise PublishError("UNSAFE_BACKEND_LOCATION", "backend_locations must contain non-secret logical prefixes only.", EXIT_DATA)

    artifacts = manifest.get("artifacts")
    if artifacts is None:
        artifacts = manifest.get("packages")
    if not isinstance(artifacts, list) or not artifacts:
        raise PublishError("EMPTY_ARTIFACTS", "manifest.json must list at least one artifact.", EXIT_DATA)

    seen: set[str] = set()
    for art in artifacts:
        rel = art.get("relative_path") or art.get("object_path") or ""
        if not is_safe_relative_path(rel):
            raise PublishError("UNSAFE_PATH", f"Unsafe artifact relative_path: {rel}", EXIT_DATA)
        if rel in seen:
            raise PublishError("DUPLICATE_PATH", f"Duplicate artifact path in manifest: {rel}", EXIT_DATA)
        seen.add(rel)
        full = release_dir / rel
        if not full.is_file() or full.is_symlink():
            raise PublishError("MISSING_ARTIFACT", f"Missing or symlink artifact: {rel}", EXIT_NOINPUT)
        expected_sz = int(art.get("size_bytes", -1))
        actual_sz = full.stat().st_size
        kind = art.get("kind", "deb")
        if actual_sz != expected_sz or (kind in ("deb", "iso") and actual_sz <= 0):
            raise PublishError("SIZE_MISMATCH", f"Size mismatch for {rel} (expected {expected_sz}, got {actual_sz}).", EXIT_DATA)
        expected_sha = str(art.get("sha256", "")).lower()
        if not re.fullmatch(r"[0-9a-f]{64}", expected_sha):
            raise PublishError("INVALID_SHA256", f"Invalid SHA-256 in manifest for {rel}.", EXIT_DATA)
        actual_sha = sha256_file(full)
        if actual_sha != expected_sha:
            raise PublishError("HASH_MISMATCH", f"SHA-256 mismatch for {rel}.", EXIT_DATA)

    return manifest


def _acquire_publish_lock(lock_dir: Path, repository: str, tag: str) -> Path:
    lock_dir.mkdir(parents=True, exist_ok=True)
    digest = hashlib.sha256(f"{repository.lower()}@{tag}".encode("utf-8")).hexdigest()[:24]
    lock_path = lock_dir / f"giri-gh-publish-{digest}.lock"
    try:
        fd = os.open(str(lock_path), os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
    except FileExistsError:
        raise PublishError(
            "CONCURRENT_PUBLISH_LOCKED",
            f"Another publish attempt already holds lock for {repository}@{tag}.",
            EXIT_PARTIAL,
            409,
        )
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as fh:
            fh.write(json.dumps({"pid": os.getpid(), "repository": repository, "tag": tag}) + "\n")
    except Exception:
        try:
            lock_path.unlink()
        except OSError:
            pass
        raise
    return lock_path


def _release_publish_lock(lock_path: Optional[Path]) -> None:
    if lock_path is None:
        return
    try:
        lock_path.unlink()
    except OSError:
        pass


def _url_matches_repo(url: str, repository: str) -> bool:
    if not url:
        return True
    needle = f"/{repository.lower()}/"
    low = url.lower()
    return needle in low or low.endswith(f"/{repository.lower()}")


def publish_private_github_release(
    release_dir: Path,
    manifest: Dict[str, Any],
    api_base: str,
    repository: str,
    installation_token: str,
    allow_loopback: bool = False,
    max_retries: int = 3,
    upload_base_override: Optional[str] = None,
    lock_dir: Optional[Path] = None,
) -> Dict[str, Any]:
    """Upload identical manifest + artifacts into a PRIVATE GitHub draft release,
    safely resume orphaned drafts for the same tag/manifest, verify uploaded asset
    sizes & SHA-256 digests, and publish (draft=false) ONLY after every check passes."""
    tag = f"v{manifest['version']}"
    status_out: Dict[str, Any] = {
        "backend_id": "github-releases",
        "attempted": True,
        "ok": False,
        "verified_size": False,
        "verified_sha256": False,
        "reused_draft": False,
        "skipped_verified_assets": [],
        "http_status": 0,
        "error_code": "",
        "error": "",
        "location_ref": f"{repository}@{tag}",
    }
    secrets = [installation_token]
    lock_path: Optional[Path] = None
    try:
        ok_repo, err_repo = validate_private_fallback_repo(repository)
        if not ok_repo:
            raise PublishError("REFUSED_PUBLIC_REPO", err_repo, EXIT_REFUSED_PUBLIC)

        base = api_base.rstrip("/")
        auth_headers = {
            "Accept": "application/vnd.github+json",
            "Authorization": f"Bearer {installation_token}",
            "User-Agent": "giri-os-dual-publisher/1.0",
        }

        # Step 1: Hard-verify target repository identity & private visibility before uploading any byte!
        st, _, raw = _http_request(
            "GET", f"{base}/repos/{repository}", auth_headers,
            allow_loopback=allow_loopback, max_retries=max_retries, secrets_to_redact=secrets,
        )
        status_out["http_status"] = st
        if st != 200:
            code = "ACCESS_DENIED" if st in (401, 403, 404) else "REPO_CHECK_FAILED"
            raise PublishError(code, f"Private fallback repository check failed (HTTP {st}).", EXIT_CONFIG, st)
        repo_meta = json.loads(raw.decode("utf-8"))
        if repo_meta.get("private") is not True:
            raise PublishError(
                "REFUSING_PUBLIC_FALLBACK_REPO",
                f"Repository '{repository}' is NOT private (private={repo_meta.get('private')}). Refusing upload.",
                EXIT_REFUSED_PUBLIC,
                st,
            )
        full_name = str(repo_meta.get("full_name", "")).strip()
        if full_name and full_name.lower() != repository.lower():
            raise PublishError(
                "REPO_IDENTITY_MISMATCH",
                f"Repository identity mismatch: expected '{repository}', API returned '{full_name}'.",
                EXIT_CONFIG,
                st,
            )

        # Step 2: Check artifact sizes (< 2 GiB GitHub limit) & build deterministic queue (manifest LAST).
        artifacts = manifest.get("artifacts") if manifest.get("artifacts") is not None else manifest.get("packages", [])
        for art in artifacts:
            sz = int(art["size_bytes"])
            if sz <= 0 or sz >= GITHUB_MAX_ASSET_BYTES:
                raise PublishError(
                    "ASSET_TOO_LARGE_FOR_GITHUB",
                    f"Artifact {art.get('relative_path')} ({sz} bytes) violates GitHub < 2 GiB asset limit.",
                    EXIT_DATA,
                )

        sig_p = release_dir / "manifest.json.asc"
        man_p = release_dir / "manifest.json"
        manifest_sha = sha256_file(man_p)
        upload_queue: List[Tuple[str, Path, int, str]] = []
        for art in artifacts:
            rel = art.get("relative_path") or art.get("object_path")
            upload_queue.append((Path(rel).name, release_dir / rel, int(art["size_bytes"]), str(art["sha256"]).lower()))
        upload_queue.append(("manifest.json.asc", sig_p, sig_p.stat().st_size, sha256_file(sig_p)))
        upload_queue.append(("manifest.json", man_p, man_p.stat().st_size, manifest_sha))
        expected_names = {name for name, _, _, _ in upload_queue}

        # Acquire per-(repo, tag) atomic lock to block duplicate/concurrent local runs.
        eff_lock_dir = lock_dir if lock_dir is not None else Path(tempfile.gettempdir()) / "giri-os-publish-locks"
        lock_path = _acquire_publish_lock(eff_lock_dir, repository, tag)

        # Step 3: Inspect existing releases for this tag (never overwrite published or duplicate drafts!).
        tag_matches: List[Dict[str, Any]] = []
        for page in range(1, 11):
            st, _, raw = _http_request(
                "GET", f"{base}/repos/{repository}/releases?per_page=100&page={page}", auth_headers,
                allow_loopback=allow_loopback, max_retries=max_retries, secrets_to_redact=secrets,
            )
            status_out["http_status"] = st
            if st != 200:
                raise PublishError("RELEASE_LIST_FAILED", f"Failed listing releases for {repository} (HTTP {st}).", EXIT_UNAVAILABLE, st)
            page_items = json.loads(raw.decode("utf-8"))
            if not isinstance(page_items, list):
                raise PublishError("RELEASE_LIST_INVALID", "Releases API response is not a JSON list.", EXIT_UNAVAILABLE, st)
            for item in page_items:
                if str(item.get("tag_name", "")) == tag:
                    tag_matches.append(item)
            if len(page_items) < 100:
                break

        published_matches = [r for r in tag_matches if r.get("draft") is not True]
        if published_matches:
            raise PublishError(
                "RELEASE_ALREADY_PUBLISHED",
                f"Published release already exists for tag {tag}; refusing to overwrite.",
                EXIT_DATA,
                409,
            )
        if len(tag_matches) > 1:
            raise PublishError(
                "DUPLICATE_DRAFT_RELEASES",
                f"Multiple draft releases ({len(tag_matches)}) exist for tag {tag}; refusing ambiguous retry.",
                EXIT_DATA,
                409,
            )

        is_pre = manifest["channel"] in ("beta", "preview")
        existing_assets: Dict[str, Dict[str, Any]] = {}
        if len(tag_matches) == 1:
            rel_obj = tag_matches[0]
            if not _url_matches_repo(str(rel_obj.get("html_url", "")), repository):
                raise PublishError(
                    "RELEASE_REPO_MISMATCH",
                    f"Existing draft release URL does not match repository '{repository}'.",
                    EXIT_CONFIG,
                    409,
                )
            existing_body = str(rel_obj.get("body", ""))
            m_sha = re.search(r"Canonical release manifest SHA-256:\s*([0-9a-fA-F]{64})", existing_body)
            if m_sha and m_sha.group(1).lower() != manifest_sha:
                raise PublishError(
                    "DRAFT_MANIFEST_CONFLICT",
                    f"Existing draft {tag} belongs to a different manifest SHA-256; refusing overwrite.",
                    EXIT_DATA,
                    409,
                )
            if not m_sha:
                raise PublishError(
                    "DRAFT_UNVERIFIABLE_IDENTITY",
                    f"Existing draft {tag} lacks canonical manifest SHA-256 marker; refusing unsafe reuse.",
                    EXIT_DATA,
                    409,
                )
            release_id = rel_obj.get("id")
            upload_tmpl = upload_base_override or rel_obj.get("upload_url", "")
            upload_base = upload_tmpl.split("{", 1)[0]
            if not release_id or not upload_base:
                raise PublishError("DRAFT_INVALID_RESPONSE", "Existing draft release missing id/upload_url.", EXIT_UNAVAILABLE, st)
            st, _, raw = _http_request(
                "GET", f"{base}/repos/{repository}/releases/{release_id}/assets?per_page=100", auth_headers,
                allow_loopback=allow_loopback, max_retries=max_retries, secrets_to_redact=secrets,
            )
            status_out["http_status"] = st
            if st != 200:
                raise PublishError("DRAFT_ASSETS_FETCH_FAILED", f"Failed reading existing draft assets (HTTP {st}).", EXIT_UNAVAILABLE, st)
            asset_list = json.loads(raw.decode("utf-8"))
            if not isinstance(asset_list, list):
                raise PublishError("DRAFT_ASSETS_INVALID", "Draft assets API response is not a JSON list.", EXIT_UNAVAILABLE, st)
            for asset in asset_list:
                aname = str(asset.get("name", ""))
                if aname in existing_assets:
                    raise PublishError("DRAFT_DUPLICATE_ASSET", f"Draft {tag} contains duplicate asset '{aname}'.", EXIT_DATA, 409)
                if aname not in expected_names:
                    raise PublishError("DRAFT_UNEXPECTED_ASSET", f"Draft {tag} contains unexpected asset '{aname}'; refusing publish.", EXIT_DATA, 409)
                existing_assets[aname] = asset
            status_out["reused_draft"] = True
        else:
            create_body = json.dumps({
                "tag_name": tag,
                "name": f"Giri OS {manifest['version']} ({manifest['channel']})",
                "body": f"Canonical release manifest SHA-256: {manifest_sha}\n\n"
                        f"Emergency private fallback mirror for primary Backblaze B2 (`giri-os-releases`).",
                "draft": True,
                "prerelease": is_pre,
            }).encode("utf-8")
            st, _, raw = _http_request(
                "POST", f"{base}/repos/{repository}/releases",
                {**auth_headers, "Content-Type": "application/json"},
                body=create_body,
                allow_loopback=allow_loopback, max_retries=max_retries, secrets_to_redact=secrets,
            )
            status_out["http_status"] = st
            if st not in (200, 201):
                raise PublishError("DRAFT_CREATE_FAILED", f"Failed creating draft release {tag} (HTTP {st}).", EXIT_UNAVAILABLE, st)
            rel_obj = json.loads(raw.decode("utf-8"))
            release_id = rel_obj.get("id")
            upload_tmpl = upload_base_override or rel_obj.get("upload_url", "")
            upload_base = upload_tmpl.split("{", 1)[0]
            if not release_id or not upload_base:
                raise PublishError("DRAFT_INVALID_RESPONSE", "GitHub draft release response missing id/upload_url.", EXIT_UNAVAILABLE, st)

        # Step 4: Upload missing artifacts FIRST, signature + manifest LAST; skip already-verified draft assets.
        all_digest_verified = True
        for asset_name, local_path, exp_sz, exp_sha in upload_queue:
            if asset_name in existing_assets:
                ex = existing_assets[asset_name]
                ex_sz = int(ex.get("size", -1))
                ex_dig = str(ex.get("digest", "")).lower()
                if ex_sz != exp_sz:
                    raise PublishError(
                        "DRAFT_ASSET_CONFLICT",
                        f"Existing draft asset {asset_name} size mismatch (expected {exp_sz}, got {ex_sz}); refusing overwrite.",
                        EXIT_VERIFY_FAIL,
                        409,
                    )
                if not ex_dig.startswith("sha256:"):
                    raise PublishError(
                        "DRAFT_ASSET_UNVERIFIABLE",
                        f"Existing draft asset {asset_name} lacks sha256 digest; refusing unsafe reuse.",
                        EXIT_VERIFY_FAIL,
                        409,
                    )
                if ex_dig[7:] != exp_sha:
                    raise PublishError(
                        "DRAFT_ASSET_CONFLICT",
                        f"Existing draft asset {asset_name} SHA-256 digest conflict; refusing overwrite.",
                        EXIT_VERIFY_FAIL,
                        409,
                    )
                status_out["skipped_verified_assets"].append(asset_name)
                continue

            sep = "&" if "?" in upload_base else "?"
            up_url = f"{upload_base}{sep}name={urllib.parse.quote(asset_name, safe='')}"
            data = local_path.read_bytes()
            st, _, raw = _http_request(
                "POST", up_url,
                {**auth_headers, "Content-Type": "application/octet-stream"},
                body=data,
                allow_loopback=allow_loopback, max_retries=max_retries, secrets_to_redact=secrets,
            )
            status_out["http_status"] = st
            if st not in (200, 201):
                raise PublishError("ASSET_UPLOAD_FAILED", f"Failed uploading {asset_name} (HTTP {st}); release left as draft.", EXIT_UNAVAILABLE, st)
            asset_resp = json.loads(raw.decode("utf-8"))
            got_sz = int(asset_resp.get("size", -1))
            if got_sz != exp_sz:
                raise PublishError(
                    "ASSET_SIZE_MISMATCH",
                    f"Post-upload GitHub size mismatch for {asset_name} (expected {exp_sz}, got {got_sz}); left as draft.",
                    EXIT_VERIFY_FAIL,
                    st,
                )
            digest = str(asset_resp.get("digest", "")).lower()
            if digest.startswith("sha256:"):
                if digest[7:] != exp_sha:
                    raise PublishError(
                        "ASSET_SHA256_MISMATCH",
                        f"Post-upload GitHub SHA-256 digest mismatch for {asset_name}; left as draft.",
                        EXIT_VERIFY_FAIL,
                        st,
                    )
            else:
                all_digest_verified = False

        # Step 5: Re-verify release identity & complete asset set immediately before publishing draft!
        st, _, raw = _http_request(
            "GET", f"{base}/repos/{repository}/releases/{release_id}", auth_headers,
            allow_loopback=allow_loopback, max_retries=max_retries, secrets_to_redact=secrets,
        )
        status_out["http_status"] = st
        if st != 200:
            raise PublishError("PRE_PUBLISH_CHECK_FAILED", f"Failed re-checking draft release {tag} (HTTP {st}).", EXIT_UNAVAILABLE, st)
        pre_rel = json.loads(raw.decode("utf-8"))
        if pre_rel.get("draft") is not True or str(pre_rel.get("tag_name", "")) != tag or not _url_matches_repo(str(pre_rel.get("html_url", "")), repository):
            raise PublishError("PRE_PUBLISH_STATE_CONFLICT", f"Draft release {tag} changed unexpectedly before finalization.", EXIT_DATA, 409)

        st, _, raw = _http_request(
            "GET", f"{base}/repos/{repository}/releases/{release_id}/assets?per_page=100", auth_headers,
            allow_loopback=allow_loopback, max_retries=max_retries, secrets_to_redact=secrets,
        )
        status_out["http_status"] = st
        if st != 200:
            raise PublishError("PRE_PUBLISH_ASSETS_FAILED", f"Failed re-verifying draft assets before publish (HTTP {st}).", EXIT_UNAVAILABLE, st)
        final_assets = {str(a.get("name", "")): a for a in json.loads(raw.decode("utf-8"))}
        if set(final_assets.keys()) != expected_names:
            raise PublishError("PRE_PUBLISH_ASSET_SET_MISMATCH", f"Draft {tag} asset set does not match manifest.", EXIT_VERIFY_FAIL, 409)
        for asset_name, _, exp_sz, exp_sha in upload_queue:
            fa = final_assets[asset_name]
            if int(fa.get("size", -1)) != exp_sz:
                raise PublishError("PRE_PUBLISH_SIZE_MISMATCH", f"Final size mismatch for {asset_name}.", EXIT_VERIFY_FAIL, 409)
            fdig = str(fa.get("digest", "")).lower()
            if fdig.startswith("sha256:") and fdig[7:] != exp_sha:
                raise PublishError("PRE_PUBLISH_DIGEST_MISMATCH", f"Final SHA-256 mismatch for {asset_name}.", EXIT_VERIFY_FAIL, 409)

        # Flip draft=false ONLY after every artifact & manifest check passes!
        st, _, _ = _http_request(
            "PATCH", f"{base}/repos/{repository}/releases/{release_id}",
            {**auth_headers, "Content-Type": "application/json"},
            body=json.dumps({"draft": False, "prerelease": is_pre}).encode("utf-8"),
            allow_loopback=allow_loopback, max_retries=max_retries, secrets_to_redact=secrets,
        )
        status_out["http_status"] = st
        if st not in (200, 201):
            raise PublishError("RELEASE_FINALIZE_FAILED", f"Failed finalizing release {tag} (HTTP {st}).", EXIT_UNAVAILABLE, st)

        status_out["ok"] = True
        status_out["verified_size"] = True
        status_out["verified_sha256"] = all_digest_verified
        return status_out

    except PublishError as exc:
        status_out["error_code"] = exc.code
        status_out["error"] = redact_secrets(str(exc), secrets)
        if exc.http_status:
            status_out["http_status"] = exc.http_status
        return status_out
    except Exception as exc:  # pragma: no cover - defensive redaction
        status_out["error_code"] = "UNEXPECTED_ERROR"
        status_out["error"] = redact_secrets(str(exc), secrets)
        return status_out
    finally:
        _release_publish_lock(lock_path)


def check_private_github_health(
    api_base: str,
    repository: str,
    installation_token: str,
    allow_loopback: bool = False,
) -> Dict[str, Any]:
    out = {"backend_id": "github-releases", "configured": True, "reachable": False, "http_status": 0, "error_code": "", "error": ""}
    ok_repo, err_repo = validate_private_fallback_repo(repository)
    if not ok_repo:
        out["error_code"] = "REFUSED_PUBLIC_REPO"
        out["error"] = err_repo
        return out
    try:
        st, _, raw = _http_request(
            "GET", f"{api_base.rstrip('/')}/repos/{repository}",
            {
                "Accept": "application/vnd.github+json",
                "Authorization": f"Bearer {installation_token}",
                "User-Agent": "giri-os-dual-publisher/1.0",
            },
            allow_loopback=allow_loopback,
            max_retries=1,
            secrets_to_redact=[installation_token],
        )
        out["http_status"] = st
        if st == 200:
            meta = json.loads(raw.decode("utf-8"))
            if meta.get("private") is True:
                out["reachable"] = True
            else:
                out["error_code"] = "REFUSING_PUBLIC_FALLBACK_REPO"
                out["error"] = f"Fallback repo '{repository}' is not private."
        else:
            out["error_code"] = "ACCESS_DENIED" if st in (401, 403, 404) else "UNREACHABLE"
            out["error"] = f"Private fallback health check failed (HTTP {st})."
    except PublishError as exc:
        out["error_code"] = exc.code
        out["error"] = redact_secrets(str(exc), [installation_token])
    return out


def orchestrate_dual_publish(
    mode: str,
    b2_runner: Callable[[], Dict[str, Any]],
    github_runner: Callable[[], Dict[str, Any]],
) -> Dict[str, Any]:
    """Run B2 FIRST (PRIMARY), then private GitHub (SECONDARY emergency fallback).
    Never reports a partial dual-backend release as complete."""
    if mode not in ("both", "primary-only", "secondary-only"):
        raise PublishError("INVALID_MODE", f"Invalid mode: {mode}", EXIT_USAGE)
    report: Dict[str, Any] = {
        "mode": mode,
        "primary_b2": {"backend_id": "backblaze-b2", "attempted": False, "ok": False},
        "secondary_github": {"backend_id": "github-releases", "attempted": False, "ok": False},
        "overall": "FAILED",
        "exit_code": EXIT_UNAVAILABLE,
    }
    if mode in ("both", "primary-only"):
        report["primary_b2"] = b2_runner()
    if mode in ("both", "secondary-only"):
        report["secondary_github"] = github_runner()

    b2_ok = bool(report["primary_b2"].get("ok"))
    gh_ok = bool(report["secondary_github"].get("ok"))
    if mode == "primary-only":
        report["overall"] = "COMPLETE" if b2_ok else "FAILED"
        report["exit_code"] = EXIT_OK if b2_ok else EXIT_UNAVAILABLE
    elif mode == "secondary-only":
        report["overall"] = "COMPLETE" if gh_ok else "FAILED"
        report["exit_code"] = EXIT_OK if gh_ok else EXIT_UNAVAILABLE
    else:
        if b2_ok and gh_ok:
            report["overall"] = "COMPLETE"
            report["exit_code"] = EXIT_OK
        elif b2_ok or gh_ok:
            report["overall"] = "PARTIAL"
            report["exit_code"] = EXIT_PARTIAL
        else:
            report["overall"] = "FAILED"
            report["exit_code"] = EXIT_UNAVAILABLE
    return report


def _run_b2_script(release_dir: Path, keyring: Path, env: Dict[str, str], dry_run: bool, approve: bool, health_only: bool) -> Dict[str, Any]:
    script = Path(__file__).resolve().parent / "giri-b2-publish.sh"
    res: Dict[str, Any] = {
        "backend_id": "backblaze-b2",
        "attempted": True,
        "ok": False,
        "verified_size": False,
        "verified_sha256": False,
        "error_code": "",
        "error": "",
        "location_ref": f"b2://{env.get('GIRI_B2_BUCKET', '<unconfigured>')}",
    }
    secrets = [env.get("GIRI_B2_KEY_ID", ""), env.get("GIRI_B2_APPLICATION_KEY", "")]
    if not script.is_file():
        res["error_code"] = "MISSING_B2_SCRIPT"
        res["error"] = "tools/giri-b2-publish.sh not found."
        return res
    cmd = ["sh", str(script)]
    if health_only:
        cmd.append("--health-check")
    else:
        cmd.extend(["--release-dir", str(release_dir), "--keyring", str(keyring)])
        if not dry_run and approve:
            cmd.extend(["--no-dry-run", "--approve-publish"])
    proc = subprocess.run(cmd, env={**os.environ, **env}, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, check=False)
    if proc.returncode == 0:
        res["ok"] = True
        res["verified_size"] = not health_only and not dry_run and approve
        res["verified_sha256"] = not health_only and not dry_run and approve
    else:
        res["error_code"] = f"B2_EXIT_{proc.returncode}"
        res["error"] = redact_secrets((proc.stderr or proc.stdout).strip()[:400], secrets)
    return res


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Giri OS Dual Private Release Publisher (B2 primary + private GitHub secondary)")
    parser.add_argument("--mode", choices=("both", "primary-only", "secondary-only"), default="both")
    parser.add_argument("--release-dir", default="")
    parser.add_argument("--keyring", default="")
    parser.add_argument("--health-check", action="store_true")
    parser.add_argument("--approve-publish", action="store_true")
    parser.add_argument("--no-dry-run", action="store_true")
    parser.add_argument("--report-json", default="")
    args = parser.parse_args(argv)

    env = dict(os.environ)
    dry_run = not args.no_dry_run
    live_upload = (not dry_run) and args.approve_publish

    if args.health_check:
        b2_ok_cfg, b2_err = validate_b2_config(env)
        gh_ok_cfg, gh_err = validate_github_fallback_config(env)
        report: Dict[str, Any] = {"mode": "health-check"}
        if args.mode in ("both", "primary-only"):
            if b2_ok_cfg:
                report["primary_b2"] = _run_b2_script(Path("."), Path("."), env, True, False, True)
            else:
                report["primary_b2"] = {"backend_id": "backblaze-b2", "configured": False, "ok": False, "error_code": "CONFIG_INVALID", "error": b2_err}
        if args.mode in ("both", "secondary-only"):
            if gh_ok_cfg:
                try:
                    jwt_tok = build_github_app_jwt(env["GIRI_GITHUB_FALLBACK_APP_ID"], env["GIRI_GITHUB_FALLBACK_PRIVATE_KEY"])
                    inst_tok, _ = exchange_installation_token(
                        "https://api.github.com", jwt_tok,
                        env["GIRI_GITHUB_FALLBACK_INSTALLATION_ID"],
                        env["GIRI_GITHUB_FALLBACK_REPOSITORY"],
                    )
                    report["secondary_github"] = check_private_github_health("https://api.github.com", env["GIRI_GITHUB_FALLBACK_REPOSITORY"], inst_tok)
                except PublishError as exc:
                    report["secondary_github"] = {"backend_id": "github-releases", "configured": True, "ok": False, "error_code": exc.code, "error": str(exc)}
            else:
                report["secondary_github"] = {"backend_id": "github-releases", "configured": False, "ok": False, "error_code": "CONFIG_INVALID", "error": gh_err}
        print(json.dumps(report, indent=2))
        if args.report_json:
            Path(args.report_json).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        return EXIT_OK

    if not args.release_dir or not args.keyring:
        print("ERROR: --release-dir and --keyring are required.", file=sys.stderr)
        return EXIT_USAGE

    release_dir = Path(args.release_dir)
    keyring = Path(args.keyring)
    try:
        manifest = load_and_verify_release_dir(release_dir, keyring)
    except PublishError as exc:
        print(f"ERROR [{exc.code}]: {exc}", file=sys.stderr)
        return exc.exit_code

    if not live_upload:
        out = {
            "mode": args.mode,
            "overall": "DRY_RUN_OK",
            "version": manifest["version"],
            "channel": manifest["channel"],
            "b2_config_valid": validate_b2_config(env)[0],
            "github_fallback_config_valid": validate_github_fallback_config(env)[0],
            "note": "No upload performed. Pass --no-dry-run --approve-publish for live dual publishing.",
        }
        print(json.dumps(out, indent=2))
        if args.report_json:
            Path(args.report_json).write_text(json.dumps(out, indent=2) + "\n", encoding="utf-8")
        return EXIT_OK

    def run_b2() -> Dict[str, Any]:
        ok_cfg, err_cfg = validate_b2_config(env)
        if not ok_cfg:
            return {"backend_id": "backblaze-b2", "attempted": False, "ok": False, "error_code": "CONFIG_INVALID", "error": err_cfg}
        return _run_b2_script(release_dir, keyring, env, False, True, False)

    def run_gh() -> Dict[str, Any]:
        ok_cfg, err_cfg = validate_github_fallback_config(env)
        if not ok_cfg:
            return {"backend_id": "github-releases", "attempted": False, "ok": False, "error_code": "CONFIG_INVALID", "error": err_cfg}
        try:
            jwt_tok = build_github_app_jwt(env["GIRI_GITHUB_FALLBACK_APP_ID"], env["GIRI_GITHUB_FALLBACK_PRIVATE_KEY"])
            inst_tok, _ = exchange_installation_token(
                "https://api.github.com", jwt_tok,
                env["GIRI_GITHUB_FALLBACK_INSTALLATION_ID"],
                env["GIRI_GITHUB_FALLBACK_REPOSITORY"],
            )
            return publish_private_github_release(
                release_dir, manifest, "https://api.github.com",
                env["GIRI_GITHUB_FALLBACK_REPOSITORY"], inst_tok,
            )
        except PublishError as exc:
            return {"backend_id": "github-releases", "attempted": True, "ok": False, "error_code": exc.code, "error": str(exc)}

    result = orchestrate_dual_publish(args.mode, run_b2, run_gh)
    print(json.dumps(result, indent=2))
    if args.report_json:
        Path(args.report_json).write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    return int(result["exit_code"])


if __name__ == "__main__":
    raise SystemExit(main())

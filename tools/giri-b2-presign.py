#!/usr/bin/env python3
"""Giri OS — Short-Lived Backblaze B2 Presigned GET URL Generator.

Owner-selected private beta delivery mechanism:
  - Backblaze B2 bucket (`giri-os-releases`) remains strictly PRIVATE.
  - Testers receive short-lived SigV4 presigned GET URLs (60s..86400s, default 900s).
  - Never prints/logs B2 credentials or `X-Amz-Signature=` values in errors or metadata.
  - Standard library only (zero extra runtime dependencies).

Exact canonical environment contract (NO alternate aliases):
  - GIRI_B2_KEY_ID
  - GIRI_B2_APPLICATION_KEY
  - GIRI_B2_BUCKET
  - GIRI_B2_REGION
  - GIRI_B2_ENDPOINT
"""

from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import hmac
import json
import os
import re
import sys
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path
from typing import Dict, Mapping, Optional, Tuple

MIN_EXPIRES_SECONDS = 60
MAX_EXPIRES_SECONDS = 86400
DEFAULT_EXPIRES_SECONDS = 900

_BUCKET_RE = re.compile(r"^[a-z0-9][a-z0-9-]{1,61}[a-z0-9]$")
_REGION_RE = re.compile(r"^[a-z0-9-]+$")
_SHA256_RE = re.compile(r"^[0-9a-f]{64}$")
_SAFE_KEY_RE = re.compile(r"^giri-os/v1/(stable|beta|preview)/[A-Za-z0-9._+~-]+/[A-Za-z0-9._/+~-]+$")

EXIT_OK = 0
EXIT_USAGE = 64
EXIT_DATA = 65
EXIT_VERIFY_FAIL = 74
EXIT_CONFIG = 78


class PresignError(RuntimeError):
    def __init__(self, code: str, message: str, exit_code: int = EXIT_DATA) -> None:
        super().__init__(message)
        self.code = code
        self.exit_code = exit_code


def _hmac_sha256(key: bytes, msg: str) -> bytes:
    return hmac.new(key, msg.encode("utf-8"), hashlib.sha256).digest()


def _signing_key(secret_key: str, date_stamp: str, region: str, service: str = "s3") -> bytes:
    k_date = _hmac_sha256(("AWS4" + secret_key).encode("utf-8"), date_stamp)
    k_region = _hmac_sha256(k_date, region)
    k_service = _hmac_sha256(k_region, service)
    return _hmac_sha256(k_service, "aws4_request")


def _uri_encode(value: str, encode_slash: bool = True) -> str:
    safe = "-._~" if encode_slash else "-._~/"
    return urllib.parse.quote(value, safe=safe)


def validate_b2_config(
    env: Mapping[str, str],
    allow_loopback_http: bool = False,
) -> Dict[str, str]:
    required = (
        "GIRI_B2_KEY_ID",
        "GIRI_B2_APPLICATION_KEY",
        "GIRI_B2_BUCKET",
        "GIRI_B2_REGION",
        "GIRI_B2_ENDPOINT",
    )
    cfg: Dict[str, str] = {}
    for k in required:
        val = (env.get(k) or "").strip()
        if not val:
            raise PresignError("CONFIG_MISSING", f"Missing required canonical env var: {k}", EXIT_CONFIG)
        cfg[k] = val

    bucket = cfg["GIRI_B2_BUCKET"]
    region = cfg["GIRI_B2_REGION"]
    endpoint = cfg["GIRI_B2_ENDPOINT"].rstrip("/")
    if not _BUCKET_RE.match(bucket):
        raise PresignError("CONFIG_INVALID", "Unsafe GIRI_B2_BUCKET value.", EXIT_CONFIG)
    if not _REGION_RE.match(region):
        raise PresignError("CONFIG_INVALID", "Unsafe GIRI_B2_REGION value.", EXIT_CONFIG)

    parsed = urllib.parse.urlsplit(endpoint)
    expected_host = f"s3.{region}.backblazeb2.com"
    if allow_loopback_http and parsed.scheme in ("http", "https") and parsed.hostname in ("127.0.0.1", "localhost"):
        pass
    elif parsed.scheme != "https" or parsed.netloc.lower() != expected_host or parsed.path not in ("", "/"):
        raise PresignError(
            "ENDPOINT_INVALID",
            f"GIRI_B2_ENDPOINT must be https://{expected_host} matching GIRI_B2_REGION.",
            EXIT_CONFIG,
        )
    if parsed.query or parsed.fragment or parsed.username or parsed.password:
        raise PresignError("ENDPOINT_INVALID", "GIRI_B2_ENDPOINT must not carry credentials, query, or fragment.", EXIT_CONFIG)

    cfg["GIRI_B2_ENDPOINT"] = endpoint
    return cfg


def validate_object_key(key: str) -> str:
    k = (key or "").strip()
    if (
        not k
        or k.startswith("/")
        or "\\" in k
        or ".." in k.split("/")
        or "//" in k
        or "?" in k
        or "#" in k
        or any(ord(c) < 32 or ord(c) == 127 for c in k)
        or not _SAFE_KEY_RE.match(k)
    ):
        raise PresignError("UNSAFE_KEY", "Object key must match giri-os/v1/<channel>/<version>/<rel> with no traversal.", EXIT_DATA)
    return k


def validate_ttl(expires_seconds: int) -> int:
    if expires_seconds < MIN_EXPIRES_SECONDS or expires_seconds > MAX_EXPIRES_SECONDS:
        raise PresignError(
            "TTL_OUT_OF_RANGE",
            f"--expires-seconds must be between {MIN_EXPIRES_SECONDS} and {MAX_EXPIRES_SECONDS} (permanent links forbidden).",
            EXIT_DATA,
        )
    return int(expires_seconds)


def build_presigned_get_url(
    cfg: Mapping[str, str],
    object_key: str,
    expires_seconds: int = DEFAULT_EXPIRES_SECONDS,
    now_utc: Optional[dt.datetime] = None,
    response_content_disposition: Optional[str] = None,
) -> Tuple[str, str, str]:
    """Return (presigned_url, issued_at_utc_iso, expires_at_utc_iso)."""
    key = validate_object_key(object_key)
    ttl = validate_ttl(expires_seconds)
    now = now_utc.astimezone(dt.timezone.utc) if now_utc else dt.datetime.now(dt.timezone.utc)
    expires_dt = now + dt.timedelta(seconds=ttl)
    amz_date = now.strftime("%Y%m%dT%H%M%SZ")
    date_stamp = now.strftime("%Y%m%d")

    parsed = urllib.parse.urlsplit(cfg["GIRI_B2_ENDPOINT"])
    host = parsed.netloc
    region = cfg["GIRI_B2_REGION"]
    bucket = cfg["GIRI_B2_BUCKET"]
    canonical_uri = f"/{_uri_encode(bucket)}/{_uri_encode(key, encode_slash=False)}"
    credential_scope = f"{date_stamp}/{region}/s3/aws4_request"

    query_params: Dict[str, str] = {
        "X-Amz-Algorithm": "AWS4-HMAC-SHA256",
        "X-Amz-Credential": f"{cfg['GIRI_B2_KEY_ID']}/{credential_scope}",
        "X-Amz-Date": amz_date,
        "X-Amz-Expires": str(ttl),
        "X-Amz-SignedHeaders": "host",
    }
    if response_content_disposition:
        if any(ch in response_content_disposition for ch in ("\r", "\n")):
            raise PresignError("HEADER_INVALID", "Invalid response-content-disposition header.", EXIT_DATA)
        query_params["response-content-disposition"] = response_content_disposition

    canonical_qs = "&".join(
        f"{_uri_encode(k)}={_uri_encode(query_params[k])}"
        for k in sorted(query_params.keys())
    )
    canonical_headers = f"host:{host}\n"
    canonical_request = "\n".join([
        "GET",
        canonical_uri,
        canonical_qs,
        canonical_headers,
        "host",
        "UNSIGNED-PAYLOAD",
    ])
    string_to_sign = "\n".join([
        "AWS4-HMAC-SHA256",
        amz_date,
        credential_scope,
        hashlib.sha256(canonical_request.encode("utf-8")).hexdigest(),
    ])
    sig = hmac.new(
        _signing_key(cfg["GIRI_B2_APPLICATION_KEY"], date_stamp, region, "s3"),
        string_to_sign.encode("utf-8"),
        hashlib.sha256,
    ).hexdigest()

    url = f"{parsed.scheme}://{host}{canonical_uri}?{canonical_qs}&X-Amz-Signature={sig}"
    return url, now.strftime("%Y-%m-%dT%H:%M:%SZ"), expires_dt.strftime("%Y-%m-%dT%H:%M:%SZ")


def signed_head_verify(
    cfg: Mapping[str, str],
    object_key: str,
    expected_sha256: Optional[str] = None,
    now_utc: Optional[dt.datetime] = None,
    timeout: int = 20,
) -> Dict[str, object]:
    """Perform a SigV4-signed HEAD request confirming existence, size, and SHA-256 metadata."""
    key = validate_object_key(object_key)
    now = now_utc.astimezone(dt.timezone.utc) if now_utc else dt.datetime.now(dt.timezone.utc)
    amz_date = now.strftime("%Y%m%dT%H%M%SZ")
    date_stamp = now.strftime("%Y%m%d")

    parsed = urllib.parse.urlsplit(cfg["GIRI_B2_ENDPOINT"])
    host = parsed.netloc
    region = cfg["GIRI_B2_REGION"]
    bucket = cfg["GIRI_B2_BUCKET"]
    canonical_uri = f"/{_uri_encode(bucket)}/{_uri_encode(key, encode_slash=False)}"
    payload_hash = hashlib.sha256(b"").hexdigest()
    credential_scope = f"{date_stamp}/{region}/s3/aws4_request"

    canonical_headers = f"host:{host}\nx-amz-content-sha256:{payload_hash}\nx-amz-date:{amz_date}\n"
    signed_headers = "host;x-amz-content-sha256;x-amz-date"
    canonical_request = "\n".join([
        "HEAD",
        canonical_uri,
        "",
        canonical_headers,
        signed_headers,
        payload_hash,
    ])
    string_to_sign = "\n".join([
        "AWS4-HMAC-SHA256",
        amz_date,
        credential_scope,
        hashlib.sha256(canonical_request.encode("utf-8")).hexdigest(),
    ])
    sig = hmac.new(
        _signing_key(cfg["GIRI_B2_APPLICATION_KEY"], date_stamp, region, "s3"),
        string_to_sign.encode("utf-8"),
        hashlib.sha256,
    ).hexdigest()
    auth = (
        f"AWS4-HMAC-SHA256 Credential={cfg['GIRI_B2_KEY_ID']}/{credential_scope}, "
        f"SignedHeaders={signed_headers}, Signature={sig}"
    )

    url = f"{parsed.scheme}://{host}{canonical_uri}"
    req = urllib.request.Request(
        url,
        method="HEAD",
        headers={
            "x-amz-date": amz_date,
            "x-amz-content-sha256": payload_hash,
            "Authorization": auth,
            "User-Agent": "giri-os-b2-presign/1.0",
        },
    )
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            status = getattr(resp, "status", 200)
            hdrs = {k.lower(): v for k, v in resp.headers.items()}
    except urllib.error.HTTPError as exc:
        raise PresignError("HEAD_FAILED", f"B2 HEAD check failed with HTTP {exc.code} for {key}.", EXIT_VERIFY_FAIL) from None
    except urllib.error.URLError:
        raise PresignError("HEAD_FAILED", f"B2 HEAD request failed (network error) for {key}.", EXIT_VERIFY_FAIL) from None

    if status != 200:
        raise PresignError("HEAD_FAILED", f"Unexpected B2 HEAD status {status} for {key}.", EXIT_VERIFY_FAIL)

    content_len = int(hdrs.get("content-length", "0") or "0")
    meta_sha = (hdrs.get("x-amz-meta-sha256") or "").strip().lower()
    if expected_sha256:
        exp = expected_sha256.strip().lower()
        if not _SHA256_RE.match(exp):
            raise PresignError("BAD_SHA256", "--expected-sha256 must be 64 hex chars.", EXIT_DATA)
        if not meta_sha or meta_sha != exp:
            raise PresignError("SHA256_MISMATCH", f"Remote B2 x-amz-meta-sha256 mismatch or missing for {key}.", EXIT_VERIFY_FAIL)

    return {
        "object_key": key,
        "content_length": content_len,
        "meta_sha256": meta_sha,
        "sse": hdrs.get("x-amz-server-side-encryption", ""),
    }


def _write_0600(path: Path, text: str) -> None:
    if path.is_symlink():
        raise PresignError("UNSAFE_OUTPUT", f"Refusing to write to symlink: {path}", EXIT_DATA)
    path.parent.mkdir(parents=True, exist_ok=True)
    fd = os.open(str(path), os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    try:
        os.write(fd, text.encode("utf-8"))
    finally:
        os.close(fd)


def main(argv: Optional[list[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="Generate short-lived Backblaze B2 presigned GET URLs for Giri OS private beta.")
    ap.add_argument("--key", required=True, help="B2 object key under giri-os/v1/<channel>/<version>/<rel>")
    ap.add_argument("--expires-seconds", type=int, default=DEFAULT_EXPIRES_SECONDS, help="TTL in seconds (60..86400, default 900)")
    ap.add_argument("--expected-sha256", help="Require remote x-amz-meta-sha256 to match before presigning")
    ap.add_argument("--download-name", help="Optional safe attachment filename for Content-Disposition")
    ap.add_argument("--out-url", type=Path, help="Write presigned URL to a 0600 file instead of stdout")
    ap.add_argument("--print-url", action="store_true", help="Explicitly emit the presigned URL on stdout")
    ap.add_argument("--metadata-out", type=Path, help="Write non-secret audit JSON (no signature or credentials)")
    ap.add_argument("--skip-head", action="store_true", help="Skip remote HEAD verification (offline/test only)")
    ap.add_argument("--allow-loopback-http", action="store_true", help="Allow 127.0.0.1/localhost HTTP endpoint (tests only)")
    args = ap.parse_args(argv)

    try:
        cfg = validate_b2_config(os.environ, allow_loopback_http=args.allow_loopback_http)
        key = validate_object_key(args.key)
        ttl = validate_ttl(args.expires_seconds)
        if not args.out_url and not args.print_url:
            raise PresignError("OUTPUT_REQUIRED", "Specify --out-url PATH (0600 file) or --print-url.", EXIT_USAGE)

        head_info: Optional[Dict[str, object]] = None
        if not args.skip_head:
            head_info = signed_head_verify(cfg, key, expected_sha256=args.expected_sha256)

        disp: Optional[str] = None
        if args.download_name:
            if not re.match(r"^[A-Za-z0-9._-]+$", args.download_name):
                raise PresignError("BAD_FILENAME", "Unsafe --download-name value.", EXIT_DATA)
            disp = f'attachment; filename="{args.download_name}"'

        url, issued_utc, expires_utc = build_presigned_get_url(
            cfg, key, expires_seconds=ttl, response_content_disposition=disp
        )
        if args.out_url:
            _write_0600(args.out_url, url + "\n")

        meta = {
            "bucket": cfg["GIRI_B2_BUCKET"],
            "region": cfg["GIRI_B2_REGION"],
            "object_key": key,
            "issued_at_utc": issued_utc,
            "expires_at_utc": expires_utc,
            "expires_seconds": ttl,
            "head_verified": head_info is not None,
            "content_length": head_info["content_length"] if head_info else None,
            "meta_sha256": head_info["meta_sha256"] if head_info else None,
            "sse": head_info["sse"] if head_info else None,
        }
        if args.metadata_out:
            _write_0600(args.metadata_out, json.dumps(meta, indent=2) + "\n")

        if args.print_url:
            sys.stdout.write(url + "\n")
        else:
            print(f"GIRI_B2_PRESIGN_OK key={key} expires_at_utc={expires_utc} out={args.out_url}")
        return EXIT_OK
    except PresignError as exc:
        sys.stderr.write(f"ERROR [{exc.code}]: {exc}\n")
        return exc.exit_code


if __name__ == "__main__":
    raise SystemExit(main())

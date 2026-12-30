#!/bin/sh
# ====================================================================
# Giri OS — PRIMARY Backblaze B2 Private Release Publisher
#
# - PRIMARY destination: private Backblaze B2 bucket (`giri-os-releases`,
#   region `us-west-004`, endpoint `https://s3.us-west-004.backblazeb2.com`,
#   SSE-B2 AES256 encryption, Object Lock disabled).
# - Secondary emergency fallback is handled separately via the private
#   GitHub repository (`tools/giri-dual-publish.py`).
# - Safe default: --dry-run (never uploads without --no-dry-run --approve-publish).
# - Exact canonical GitHub Actions configuration (NO alternate aliases):
#     Secrets:
#       GIRI_B2_KEY_ID           (bucket-restricted application key ID)
#       GIRI_B2_APPLICATION_KEY  (bucket-restricted application key)
#     Variables:
#       GIRI_B2_BUCKET           (expected: giri-os-releases)
#       GIRI_B2_REGION           (expected: us-west-004)
#       GIRI_B2_ENDPOINT         (expected: https://s3.us-west-004.backblazeb2.com)
# ====================================================================

set -eu
umask 077

RELEASE_DIR=""
KEYRING=""
APPROVE="false"
DRY_RUN="true"
HEALTH_CHECK="false"

usage() {
    printf 'Usage: %s [--release-dir DIR --keyring PUBKEY.gpg] [--health-check] [--approve-publish] [--no-dry-run]\n' "$0" >&2
    exit 64
}

while [ $# -gt 0 ]; do
    case "$1" in
        --release-dir)
            [ $# -ge 2 ] || usage
            RELEASE_DIR="$2"
            shift 2
            ;;
        --keyring)
            [ $# -ge 2 ] || usage
            KEYRING="$2"
            shift 2
            ;;
        --health-check)
            HEALTH_CHECK="true"
            shift
            ;;
        --approve-publish)
            APPROVE="true"
            shift
            ;;
        --no-dry-run)
            DRY_RUN="false"
            shift
            ;;
        *)
            usage
            ;;
    esac
done

validate_b2_env() {
    [ -n "${GIRI_B2_KEY_ID:-}" ] || { printf 'ERROR: Missing GIRI_B2_KEY_ID (use bucket-restricted key, NOT master key).\n' >&2; exit 78; }
    [ -n "${GIRI_B2_APPLICATION_KEY:-}" ] || { printf 'ERROR: Missing GIRI_B2_APPLICATION_KEY.\n' >&2; exit 78; }
    [ -n "${GIRI_B2_BUCKET:-}" ] || { printf 'ERROR: Missing GIRI_B2_BUCKET.\n' >&2; exit 78; }
    [ -n "${GIRI_B2_REGION:-}" ] || { printf 'ERROR: Missing GIRI_B2_REGION.\n' >&2; exit 78; }
    [ -n "${GIRI_B2_ENDPOINT:-}" ] || { printf 'ERROR: Missing GIRI_B2_ENDPOINT.\n' >&2; exit 78; }

    case "$GIRI_B2_BUCKET" in
        *[!a-z0-9-]*|""|-*|*-)
            printf 'ERROR: Unsafe GIRI_B2_BUCKET value.\n' >&2
            exit 78
            ;;
    esac
    case "$GIRI_B2_REGION" in
        *[!a-z0-9-]*|"")
            printf 'ERROR: Unsafe GIRI_B2_REGION value.\n' >&2
            exit 78
            ;;
    esac
    EXPECTED_HOST="s3.${GIRI_B2_REGION}.backblazeb2.com"
    case "$GIRI_B2_ENDPOINT" in
        "https://${EXPECTED_HOST}"|"https://${EXPECTED_HOST}/") ;;
        *)
            printf 'ERROR: GIRI_B2_ENDPOINT must be https://%s (matches GIRI_B2_REGION).\n' "$EXPECTED_HOST" >&2
            exit 78
            ;;
    esac
}

if [ "$HEALTH_CHECK" = "true" ]; then
    command -v aws >/dev/null 2>&1 || {
        printf 'ERROR: Missing required publisher tool: aws\n' >&2
        exit 69
    }
    validate_b2_env
    export AWS_ACCESS_KEY_ID="$GIRI_B2_KEY_ID"
    export AWS_SECRET_ACCESS_KEY="$GIRI_B2_APPLICATION_KEY"
    export AWS_DEFAULT_REGION="$GIRI_B2_REGION"
    aws s3api head-bucket --bucket "$GIRI_B2_BUCKET" --endpoint-url "$GIRI_B2_ENDPOINT" >/dev/null
    printf 'GIRI_B2_HEALTH_OK bucket=%s region=%s\n' "$GIRI_B2_BUCKET" "$GIRI_B2_REGION"
    exit 0
fi

[ -n "$RELEASE_DIR" ] && [ -d "$RELEASE_DIR" ] && [ ! -L "$RELEASE_DIR" ] || {
    printf 'ERROR: --release-dir missing or symlink.\n' >&2
    exit 66
}
[ -n "$KEYRING" ] && [ -f "$KEYRING" ] && [ ! -L "$KEYRING" ] || {
    printf 'ERROR: --keyring public keyring missing or symlink.\n' >&2
    exit 66
}

for tool in gpgv sha256sum jq aws; do
    command -v "$tool" >/dev/null 2>&1 || {
        if [ "$tool" = "aws" ] && [ "$DRY_RUN" = "true" ]; then
            continue
        fi
        printf 'ERROR: Missing required publisher tool: %s\n' "$tool" >&2
        exit 69
    }
done

MANIFEST="$RELEASE_DIR/manifest.json"
SIG="$RELEASE_DIR/manifest.json.asc"
[ -f "$MANIFEST" ] && [ ! -L "$MANIFEST" ] && [ -f "$SIG" ] && [ ! -L "$SIG" ] || {
    printf 'ERROR: Signed non-symlink manifest.json and manifest.json.asc are required before upload.\n' >&2
    exit 66
}

# Refuse credential material accidentally embedded inside manifest metadata.
if grep -qE '-----BEGIN |X-Amz-Signature=|AKIA[0-9A-Z]{16}|gh[ps]_[A-Za-z0-9]{20,}' "$MANIFEST"; then
    printf 'ERROR: Refusing manifest.json containing credential-like patterns.\n' >&2
    exit 65
fi

gpgv --keyring "$KEYRING" "$SIG" "$MANIFEST"

CHANNEL="$(jq -r '.channel // empty' "$MANIFEST")"
VERSION="$(jq -r '.version // empty' "$MANIFEST")"
case "$CHANNEL" in
    stable|beta|preview) ;;
    *)
        printf 'ERROR: Unsupported channel in manifest: %s\n' "$CHANNEL" >&2
        exit 65
        ;;
esac
[ -n "$VERSION" ] || {
    printf 'ERROR: Missing version in manifest.\n' >&2
    exit 65
}
case "$VERSION" in
    *..*|*/*|*\\*|*[!A-Za-z0-9._+~-]*)
        printf 'ERROR: Unsafe version string in manifest: %s\n' "$VERSION" >&2
        exit 65
        ;;
esac

# Verify every artifact listed in manifest exists and matches size + SHA-256
jq -r '(.artifacts // .packages // [])[] | [.relative_path // .object_path, (.size_bytes|tostring), (.kind // "deb"), .sha256] | @tsv' "$MANIFEST" | while IFS='	' read -r rel sz kind expected_sha; do
    full="$RELEASE_DIR/$rel"
    case "$rel" in
        /*|*..*|*\\*|"")
            printf 'ERROR: Unsafe path in manifest: %s\n' "$rel" >&2
            exit 65
            ;;
    esac
    case "$expected_sha" in
        *[!0-9a-fA-F]*|"")
            printf 'ERROR: Invalid SHA-256 in manifest for %s\n' "$rel" >&2
            exit 65
            ;;
    esac
    [ "${#expected_sha}" -eq 64 ] || {
        printf 'ERROR: SHA-256 length invalid for %s\n' "$rel" >&2
        exit 65
    }
    [ -f "$full" ] && [ ! -L "$full" ] || {
        printf 'ERROR: Missing or symlink artifact: %s\n' "$rel" >&2
        exit 66
    }
    actual_sz="$(wc -c < "$full" | tr -d ' ')"
    [ "$actual_sz" = "$sz" ] || {
        printf 'ERROR: Size mismatch for %s (expected %s, got %s)\n' "$rel" "$sz" "$actual_sz" >&2
        exit 65
    }
    if { [ "$kind" = "deb" ] || [ "$kind" = "iso" ]; } && [ "$actual_sz" -eq 0 ]; then
        printf 'ERROR: Zero-byte %s artifact rejected: %s\n' "$kind" "$rel" >&2
        exit 65
    fi
    actual_sha="$(sha256sum -- "$full" | awk '{print $1}')"
    expected_low="$(printf '%s' "$expected_sha" | tr '[:upper:]' '[:lower:]')"
    [ "$actual_sha" = "$expected_low" ] || {
        printf 'ERROR: SHA-256 mismatch for %s\n' "$rel" >&2
        exit 65
    }
done

if [ "$DRY_RUN" = "true" ] || [ "$APPROVE" != "true" ]; then
    printf 'GIRI_B2_DRY_RUN_OK channel=%s version=%s (no upload performed; pass --no-dry-run --approve-publish for live upload)\n' "$CHANNEL" "$VERSION"
    exit 0
fi

validate_b2_env

export AWS_ACCESS_KEY_ID="$GIRI_B2_KEY_ID"
export AWS_SECRET_ACCESS_KEY="$GIRI_B2_APPLICATION_KEY"
export AWS_DEFAULT_REGION="$GIRI_B2_REGION"

PREFIX="giri-os/v1/${CHANNEL}/${VERSION}"

# Upload one immutable object (artifact, detached signature, or canonical manifest).
# - Checks existing remote state first via head-object.
# - Identical size + Metadata.sha256 -> idempotent skip (no re-upload).
# - Conflicting or unverifiable existing object -> fail closed (exit 73), never overwrite.
# - Non-404 head-object errors (e.g. 403/5xx/network) -> fail closed (exit 74), never blindly upload.
# - Post-upload head-object verifies exact ContentLength & Metadata.sha256.
upload_immutable_verified() {
    u_local="$1"
    u_key="$2"
    u_sz="$3"
    u_sha_low="$(printf '%s' "$4" | tr '[:upper:]' '[:lower:]')"
    u_err="$(mktemp "${TMPDIR:-/tmp}/giri-b2-head-err.XXXXXX")"
    u_existing=""
    if u_existing="$(aws s3api head-object --bucket "$GIRI_B2_BUCKET" --key "$u_key" --endpoint-url "$GIRI_B2_ENDPOINT" 2>"$u_err")"; then
        rm -f "$u_err"
        ex_sz="$(printf '%s' "$u_existing" | jq -r '.ContentLength // -1')"
        ex_sha="$(printf '%s' "$u_existing" | jq -r '.Metadata.sha256 // empty' | tr '[:upper:]' '[:lower:]')"
        if [ "$ex_sz" = "$u_sz" ] && [ -n "$ex_sha" ] && [ "$ex_sha" = "$u_sha_low" ]; then
            printf 'GIRI_B2_SKIP_VERIFIED key=%s size=%s\n' "$u_key" "$ex_sz"
            return 0
        fi
        printf 'ERROR: Immutable B2 object already exists with conflicting or unverifiable state: %s\n' "$u_key" >&2
        exit 73
    fi
    if ! grep -qiE '(404|Not Found|NoSuchKey)' "$u_err"; then
        rm -f "$u_err"
        printf 'ERROR: Failed inspecting remote B2 object state (non-404 error): %s\n' "$u_key" >&2
        exit 74
    fi
    rm -f "$u_err"

    aws s3 cp "$u_local" "s3://${GIRI_B2_BUCKET}/${u_key}" \
        --endpoint-url "$GIRI_B2_ENDPOINT" --sse AES256 \
        --metadata "sha256=${u_sha_low}" --only-show-errors
    u_verify="$(aws s3api head-object --bucket "$GIRI_B2_BUCKET" --key "$u_key" --endpoint-url "$GIRI_B2_ENDPOINT")"
    v_sz="$(printf '%s' "$u_verify" | jq -r '.ContentLength // -1')"
    v_sha="$(printf '%s' "$u_verify" | jq -r '.Metadata.sha256 // empty' | tr '[:upper:]' '[:lower:]')"
    [ "$v_sz" = "$u_sz" ] || {
        printf 'ERROR: Post-upload B2 size verification failed for %s (expected %s, got %s)\n' "$u_key" "$u_sz" "$v_sz" >&2
        exit 74
    }
    [ -n "$v_sha" ] && [ "$v_sha" = "$u_sha_low" ] || {
        printf 'ERROR: Post-upload B2 sha256 metadata mismatch for %s\n' "$u_key" >&2
        exit 74
    }
}

# Upload artifacts FIRST with SSE-B2 (AES256) + sha256 metadata + overwrite protection.
jq -r '(.artifacts // .packages // [])[] | [.relative_path // .object_path, (.size_bytes|tostring), .sha256] | @tsv' "$MANIFEST" | while IFS='	' read -r rel sz expected_sha; do
    upload_immutable_verified "$RELEASE_DIR/$rel" "${PREFIX}/${rel}" "$sz" "$expected_sha"
done

# Upload detached signature + canonical manifest LAST with the exact same overwrite protection.
SIG_SHA="$(sha256sum -- "$SIG" | awk '{print $1}')"
SIG_SZ="$(wc -c < "$SIG" | tr -d ' ')"
MAN_SHA="$(sha256sum -- "$MANIFEST" | awk '{print $1}')"
MAN_SZ="$(wc -c < "$MANIFEST" | tr -d ' ')"

upload_immutable_verified "$SIG" "${PREFIX}/manifest.json.asc" "$SIG_SZ" "$SIG_SHA"
upload_immutable_verified "$MANIFEST" "${PREFIX}/manifest.json" "$MAN_SZ" "$MAN_SHA"

printf 'GIRI_B2_PUBLISH_OK channel=%s version=%s prefix=%s\n' "$CHANNEL" "$VERSION" "$PREFIX"

#!/bin/sh
set -eu
umask 077

# ====================================================================
# Giri OS — Controlled Cloudflare R2 Release Publisher
# File: tools/giri-r2-publish.sh
#
# SECURITY & COST POLICY:
#   - Credentials live ONLY in a local chmod-0600 `.env` file (excluded
#     via .git/info/exclude; NEVER passed on argv, printed, or committed).
#   - Private GPG signing keys NEVER live in .env or this script;
#     artifacts MUST already be detached-signed (.asc) before upload.
#   - Safe publication order: pool packages & release notes FIRST,
#     manifest.json.asc and manifest.json LAST (atomic visibility).
#   - Immutable artifacts by default: refuses silent overwrite unless
#     --allow-overwrite-maintenance is explicitly supplied.
#   - Fail-safe free-tier guard: refuses live upload if usage state is
#     missing unless --init-empty-usage is explicitly passed.
#   - Hard conservative ceilings below R2 Standard free tier:
#     8 GiB (< 10 GB-mo), 800k (< 1M Class A), 8M (< 10M Class B).
#   - Requires explicit --approve-publish for any non-dry-run upload.
# ====================================================================

ENV_FILE="./.env"
CHANNEL="stable"
ARCH="amd64"
ARTIFACT_DIR=""
KEYRING=""
USAGE_FILE="./.r2-usage.json"
DRY_RUN=0
VERIFY_ONLY=0
APPROVE_PUBLISH=0
ALLOW_OVERWRITE=0
INIT_EMPTY_USAGE=0

usage() {
    echo "Usage: $0 --dir <signed-dir> --keyring <pubring.gpg> [--channel stable|beta|nightly] [--env-file .env] [--usage-file path] [--verify-only] [--dry-run] [--approve-publish] [--init-empty-usage] [--allow-overwrite-maintenance]" >&2
    exit 64
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --dir) ARTIFACT_DIR="$2"; shift 2 ;;
        --keyring) KEYRING="$2"; shift 2 ;;
        --channel) CHANNEL="$2"; shift 2 ;;
        --env-file) ENV_FILE="$2"; shift 2 ;;
        --usage-file) USAGE_FILE="$2"; shift 2 ;;
        --verify-only) VERIFY_ONLY=1; shift ;;
        --dry-run) DRY_RUN=1; shift ;;
        --approve-publish) APPROVE_PUBLISH=1; shift ;;
        --init-empty-usage) INIT_EMPTY_USAGE=1; shift ;;
        --allow-overwrite-maintenance) ALLOW_OVERWRITE=1; shift ;;
        *) usage ;;
    esac
done

case "$CHANNEL" in
    stable|beta|nightly) ;;
    *) echo "ERROR: Invalid channel '$CHANNEL'" >&2; exit 64 ;;
esac

if [ -z "$ARTIFACT_DIR" ] || [ ! -d "$ARTIFACT_DIR" ] || [ -L "$ARTIFACT_DIR" ]; then
    echo "ERROR: Valid non-symlink --dir is required." >&2
    exit 64
fi
if [ -z "$KEYRING" ] || [ ! -f "$KEYRING" ] || [ -L "$KEYRING" ]; then
    echo "ERROR: Valid non-symlink --keyring is required." >&2
    exit 64
fi

MANIFEST="$ARTIFACT_DIR/manifest.json"
MANIFEST_SIG="$ARTIFACT_DIR/manifest.json.asc"
if [ ! -f "$MANIFEST" ] || [ ! -f "$MANIFEST_SIG" ] || [ -L "$MANIFEST" ] || [ -L "$MANIFEST_SIG" ]; then
    echo "ERROR: Signed manifest.json and manifest.json.asc are required." >&2
    exit 65
fi

# 1. Mandatory pre-upload GPG verification
if ! command -v gpgv >/dev/null 2>&1; then
    echo "ERROR: gpgv is required to verify release signature before publishing." >&2
    exit 69
fi
gpgv --keyring "$KEYRING" "$MANIFEST_SIG" "$MANIFEST"

# 2. Validate manifest structure, package existence, size, SHA-256, arch, and safe upload order
if ! command -v jq >/dev/null 2>&1; then
    echo "ERROR: jq is required to validate manifest.json consistency." >&2
    exit 69
fi
SCHEMA_VER="$(jq -r '.schema_version // empty' "$MANIFEST")"
M_CHANNEL="$(jq -r '.channel // empty' "$MANIFEST")"
M_ARCH="$(jq -r '.arch // empty' "$MANIFEST")"
M_VERSION="$(jq -r '.version // empty' "$MANIFEST")"
if [ "$SCHEMA_VER" != "1" ] || [ "$M_CHANNEL" != "$CHANNEL" ] || [ "$M_ARCH" != "$ARCH" ] || [ -z "$M_VERSION" ]; then
    echo "ERROR: Manifest metadata mismatch (schema/channel/arch/version)." >&2
    exit 65
fi

UPLOAD_LIST="$(mktemp "${TMPDIR:-/tmp}/giri_r2_plan.XXXXXX")"
trap 'rm -f "$UPLOAD_LIST"' EXIT

TOTAL_BYTES=0
OBJ_COUNT=0
PKG_LINES="$(jq -r '.packages[] | [.object_path, (.size_bytes | tostring), .sha256, .arch, .version] | @tsv' "$MANIFEST")"
if [ -n "$PKG_LINES" ]; then
    while IFS="$(printf '\t')" read -r obj_path exp_size exp_sha pkg_arch pkg_ver; do
        case "$obj_path" in
            /*|*..*|*//*|*\\*|"") echo "ERROR: Unsafe object_path: $obj_path" >&2; exit 65 ;;
        esac
        if [ "$pkg_arch" != "$ARCH" ] || [ -z "$pkg_ver" ]; then
            echo "ERROR: Package arch/version invalid for $obj_path" >&2
            exit 65
        fi
        full="$ARTIFACT_DIR/$obj_path"
        if [ ! -f "$full" ] || [ -L "$full" ]; then
            echo "ERROR: Missing or symlink package file: $obj_path" >&2
            exit 65
        fi
        act_size="$(stat -c '%s' "$full")"
        if [ "$act_size" != "$exp_size" ]; then
            echo "ERROR: Size mismatch for $obj_path (expected=$exp_size actual=$act_size)" >&2
            exit 65
        fi
        act_sha="$(sha256sum "$full" | awk '{print tolower($1)}')"
        exp_sha_l="$(printf '%s' "$exp_sha" | tr '[:upper:]' '[:lower:]')"
        if [ "$act_sha" != "$exp_sha_l" ]; then
            echo "ERROR: SHA-256 mismatch for $obj_path" >&2
            exit 65
        fi
        printf '%s\n' "$obj_path" >> "$UPLOAD_LIST"
        TOTAL_BYTES=$((TOTAL_BYTES + act_size))
        OBJ_COUNT=$((OBJ_COUNT + 1))
    done <<EOF
$PKG_LINES
EOF
fi

NOTES_PATH="$(jq -r '.release_notes_path // empty' "$MANIFEST")"
if [ -n "$NOTES_PATH" ]; then
    case "$NOTES_PATH" in
        /*|*..*|*//*|*\\*) echo "ERROR: Unsafe release_notes_path." >&2; exit 65 ;;
    esac
    nf="$ARTIFACT_DIR/$NOTES_PATH"
    if [ ! -f "$nf" ] || [ -L "$nf" ]; then
        echo "ERROR: Missing or symlink release notes file: $NOTES_PATH" >&2
        exit 65
    fi
    nsz="$(stat -c '%s' "$nf")"
    printf '%s\n' "$NOTES_PATH" >> "$UPLOAD_LIST"
    TOTAL_BYTES=$((TOTAL_BYTES + nsz))
    OBJ_COUNT=$((OBJ_COUNT + 1))
fi

# Signed metadata uploaded strictly LAST so clients never observe incomplete releases
for meta in manifest.json.asc manifest.json; do
    msz="$(stat -c '%s' "$ARTIFACT_DIR/$meta")"
    printf '%s\n' "$meta" >> "$UPLOAD_LIST"
    TOTAL_BYTES=$((TOTAL_BYTES + msz))
    OBJ_COUNT=$((OBJ_COUNT + 1))
done

# 3. Free-tier conservative ceilings (8 GiB / 800k Class A / 8M Class B)
MAX_BYTES=8589934592
MAX_CLASS_A=800000
MAX_CLASS_B=8000000
PREFIX="giri-os/v1/${CHANNEL}/${ARCH}"

if [ "$TOTAL_BYTES" -gt "$MAX_BYTES" ]; then
    echo "ERROR: Payload (${TOTAL_BYTES} B) exceeds 8 GiB conservative R2 free-tier ceiling." >&2
    exit 73
fi

if [ "$VERIFY_ONLY" -eq 1 ]; then
    echo "VERIFY_ONLY_OK release=${M_VERSION} prefix=${PREFIX} files=${OBJ_COUNT} bytes=${TOTAL_BYTES}"
    exit 0
fi

# 4. Strict local .env credential loading (zero secrets printed or passed on argv)
if [ ! -f "$ENV_FILE" ] || [ -L "$ENV_FILE" ]; then
    echo "ERROR: Non-symlink .env file not found at $ENV_FILE (never pass secrets on argv)." >&2
    exit 66
fi
PERM="$(stat -c '%a' "$ENV_FILE" 2>/dev/null || echo '777')"
case "$PERM" in
    600|400) ;;
    *) echo "ERROR: Insecure .env permissions ($PERM). Run chmod 600 $ENV_FILE." >&2; exit 77 ;;
esac

R2_ACCOUNT_ID=""
R2_BUCKET=""
R2_ACCESS_KEY_ID=""
R2_SECRET_ACCESS_KEY=""
R2_PUBLIC_BASE_URL=""
while IFS= read -r raw_line || [ -n "$raw_line" ]; do
    case "$raw_line" in
        ""|\#*) continue ;;
    esac
    key="${raw_line%%=*}"
    val="${raw_line#*=}"
    val="${val#\"}"
    val="${val%\"}"
    val="${val#\'}"
    val="${val%\'}"
    case "$key" in
        R2_ACCOUNT_ID) R2_ACCOUNT_ID="$val" ;;
        R2_BUCKET) R2_BUCKET="$val" ;;
        R2_ACCESS_KEY_ID) R2_ACCESS_KEY_ID="$val" ;;
        R2_SECRET_ACCESS_KEY) R2_SECRET_ACCESS_KEY="$val" ;;
        R2_PUBLIC_BASE_URL) R2_PUBLIC_BASE_URL="$val" ;;
    esac
done < "$ENV_FILE"

if [ -z "$R2_ACCOUNT_ID" ] || [ -z "$R2_BUCKET" ] || [ -z "$R2_ACCESS_KEY_ID" ] || \
   [ -z "$R2_SECRET_ACCESS_KEY" ] || [ -z "$R2_PUBLIC_BASE_URL" ]; then
    echo "ERROR: Missing required R2 variables in .env (values intentionally withheld)." >&2
    exit 78
fi
case "$R2_PUBLIC_BASE_URL" in
    https://*) ;;
    *) echo "ERROR: R2_PUBLIC_BASE_URL must start with https://" >&2; exit 78 ;;
esac

# 5. Fail-safe usage state check
PRIOR_BYTES=0
PRIOR_CLASS_A=0
PRIOR_CLASS_B=0
if [ -f "$USAGE_FILE" ] && [ ! -L "$USAGE_FILE" ]; then
    PRIOR_BYTES="$(jq -r '.storage_bytes // empty' "$USAGE_FILE")"
    PRIOR_CLASS_A="$(jq -r '.class_a_ops // empty' "$USAGE_FILE")"
    PRIOR_CLASS_B="$(jq -r '.class_b_ops // empty' "$USAGE_FILE")"
    if [ -z "$PRIOR_BYTES" ] || [ -z "$PRIOR_CLASS_A" ] || [ -z "$PRIOR_CLASS_B" ]; then
        echo "ERROR: Usage state file malformed; failing safely pending owner review." >&2
        exit 73
    fi
elif [ "$INIT_EMPTY_USAGE" -ne 1 ]; then
    echo "ERROR: Usage state file missing ($USAGE_FILE); pass --init-empty-usage only on an empty verified bucket." >&2
    exit 73
fi

NEW_TOTAL_BYTES=$((PRIOR_BYTES + TOTAL_BYTES))
NEW_CLASS_A=$((PRIOR_CLASS_A + OBJ_COUNT))
NEW_CLASS_B=$((PRIOR_CLASS_B + OBJ_COUNT))
if [ "$NEW_TOTAL_BYTES" -gt "$MAX_BYTES" ] || [ "$NEW_CLASS_A" -gt "$MAX_CLASS_A" ] || [ "$NEW_CLASS_B" -gt "$MAX_CLASS_B" ]; then
    echo "ERROR: Publishing would exceed conservative Cloudflare R2 free-tier safety ceilings." >&2
    exit 73
fi

echo "READY: bucket=${R2_BUCKET} release=${M_VERSION} prefix=${PREFIX} files=${OBJ_COUNT} bytes=${TOTAL_BYTES} cumulative_bytes=${NEW_TOTAL_BYTES} (credentials withheld)"

if [ "$DRY_RUN" -eq 1 ]; then
    echo "DRY_RUN_ORDER:"
    cat "$UPLOAD_LIST"
    echo "DRY_RUN_OK (no network upload performed, zero secrets printed)"
    exit 0
fi

if [ "$APPROVE_PUBLISH" -ne 1 ]; then
    echo "ERROR: Explicit --approve-publish is required for live R2 uploads." >&2
    exit 77
fi
if ! command -v aws >/dev/null 2>&1; then
    echo "ERROR: aws-cli v2 is required for live R2 S3-API upload." >&2
    exit 69
fi

ENDPOINT="https://${R2_ACCOUNT_ID}.r2.cloudflarestorage.com"

# 6. Immutable check + safe ordered upload (packages first, manifest.json LAST)
while IFS= read -r rel_obj; do
    key="${PREFIX}/${rel_obj}"
    if [ "$ALLOW_OVERWRITE" -ne 1 ] && [ "$rel_obj" != "manifest.json" ] && [ "$rel_obj" != "manifest.json.asc" ]; then
        if AWS_ACCESS_KEY_ID="$R2_ACCESS_KEY_ID" AWS_SECRET_ACCESS_KEY="$R2_SECRET_ACCESS_KEY" AWS_DEFAULT_REGION="auto" \
           aws s3api head-object --bucket "$R2_BUCKET" --key "$key" --endpoint-url "$ENDPOINT" >/dev/null 2>&1; then
            echo "ERROR: Refusing to silently overwrite immutable artifact: $key" >&2
            exit 73
        fi
    fi
    AWS_ACCESS_KEY_ID="$R2_ACCESS_KEY_ID" \
    AWS_SECRET_ACCESS_KEY="$R2_SECRET_ACCESS_KEY" \
    AWS_DEFAULT_REGION="auto" \
    aws s3 cp "$ARTIFACT_DIR/$rel_obj" "s3://${R2_BUCKET}/${key}" \
        --endpoint-url "$ENDPOINT" \
        --only-show-errors
done < "$UPLOAD_LIST"

# 7. Atomically persist updated monthly usage state (0600)
MONTH_KEY="$(date -u '+%Y-%m')"
TMP_USAGE="$(mktemp "${USAGE_FILE}.XXXXXX")"
printf '{\n  "month_key": "%s",\n  "storage_bytes": %s,\n  "class_a_ops": %s,\n  "class_b_ops": %s\n}\n' \
    "$MONTH_KEY" "$NEW_TOTAL_BYTES" "$NEW_CLASS_A" "$NEW_CLASS_B" > "$TMP_USAGE"
chmod 0600 "$TMP_USAGE"
mv -f "$TMP_USAGE" "$USAGE_FILE"
echo "PUBLISH_OK release=${M_VERSION} prefix=${PREFIX} files=${OBJ_COUNT} bytes=${TOTAL_BYTES}"

#!/bin/sh
# ====================================================================
# Giri OS — Offline Release Signing Helper (AIR-GAPPED STATION ONLY)
#
# SECURITY CONTRACT:
# - NEVER run inside GitHub Actions / CI / build servers / test VMs.
# - NEVER store a production private signing key in Git, .env, B2,
#   GitHub Releases, ISOs, or installed systems.
# - Signs detached OpenPGP ASCII-armored signatures (.asc) and emits
#   an append-only public audit JSON record.
# ====================================================================

set -eu
umask 077

if [ "${GITHUB_ACTIONS:-}" = "true" ] || [ "${CI:-}" = "true" ]; then
    printf 'ERROR: Refusing to run offline signing script inside CI/GitHub Actions.\n' >&2
    exit 70
fi

RELEASE_DIR=""
KEY_FPR=""
KEYRING_OUT=""
AUDIT_LOG=""

usage() {
    printf 'Usage: %s --release-dir DIR --key-fpr 40HEX [--export-public PATH] [--audit-log PATH]\n' "$0" >&2
    exit 64
}

while [ $# -gt 0 ]; do
    case "$1" in
        --release-dir)
            [ $# -ge 2 ] || usage
            RELEASE_DIR="$2"
            shift 2
            ;;
        --key-fpr)
            [ $# -ge 2 ] || usage
            KEY_FPR="$2"
            shift 2
            ;;
        --export-public)
            [ $# -ge 2 ] || usage
            KEYRING_OUT="$2"
            shift 2
            ;;
        --audit-log)
            [ $# -ge 2 ] || usage
            AUDIT_LOG="$2"
            shift 2
            ;;
        *)
            usage
            ;;
    esac
done

[ -n "$RELEASE_DIR" ] && [ -d "$RELEASE_DIR" ] && [ ! -L "$RELEASE_DIR" ] || {
    printf 'ERROR: --release-dir missing or symlink.\n' >&2
    exit 66
}
KEY_FPR="$(printf '%s' "$KEY_FPR" | tr -d ' :' | tr '[:lower:]' '[:upper:]')"
case "$KEY_FPR" in
    *[!0-9A-F]*|"")
        printf 'ERROR: --key-fpr must be a 40-hex OpenPGP fingerprint.\n' >&2
        exit 65
        ;;
esac
[ "${#KEY_FPR}" -eq 40 ] || {
    printf 'ERROR: --key-fpr must be exactly 40 hex characters (no short key IDs).\n' >&2
    exit 65
}

for tool in gpg gpgv sha256sum; do
    command -v "$tool" >/dev/null 2>&1 || {
        printf 'ERROR: Missing required tool: %s\n' "$tool" >&2
        exit 69
    }
done

# Refuse to sign if GNUPGHOME resides inside a Git repository working tree.
EFFECTIVE_GPGHOME="${GNUPGHOME:-$HOME/.gnupg}"
if [ -d "$EFFECTIVE_GPGHOME" ]; then
    if command -v git >/dev/null 2>&1 && (cd "$EFFECTIVE_GPGHOME" && git rev-parse --is-inside-work-tree >/dev/null 2>&1); then
        printf 'ERROR: GNUPGHOME (%s) is inside a Git working tree! Refusing to sign.\n' "$EFFECTIVE_GPGHOME" >&2
        exit 77
    fi
    _chk="$(CDPATH='' cd -- "$EFFECTIVE_GPGHOME" && pwd)"
    while :; do
        if [ -e "${_chk}/.git" ]; then
            printf 'ERROR: GNUPGHOME (%s) is inside a Git repository! Refusing to sign.\n' "$EFFECTIVE_GPGHOME" >&2
            exit 77
        fi
        _parent="$(dirname -- "$_chk")"
        [ "$_parent" = "$_chk" ] && break
        _chk="$_parent"
    done
fi
if [ -n "$KEYRING_OUT" ] && [ -L "$KEYRING_OUT" ]; then
    printf 'ERROR: --export-public destination is a symlink.\n' >&2
    exit 66
fi
if [ -n "$AUDIT_LOG" ] && [ -L "$AUDIT_LOG" ]; then
    printf 'ERROR: --audit-log destination is a symlink.\n' >&2
    exit 66
fi

MANIFEST="$RELEASE_DIR/manifest.json"
[ -f "$MANIFEST" ] && [ ! -L "$MANIFEST" ] || {
    printf 'ERROR: manifest.json missing or symlink in %s.\n' "$RELEASE_DIR" >&2
    exit 66
}

# Recompute SHA256SUMS for regular top-level/nested non-signature files
SUMS="$RELEASE_DIR/SHA256SUMS"
(
    cd "$RELEASE_DIR"
    find . -type f ! -name '*.asc' ! -name 'SHA256SUMS' ! -name 'SHA256SUMS.asc' | sort | while IFS= read -r rel; do
        sha256sum -- "$rel"
    done
) > "$SUMS"

# Detached ASCII-armored signatures using exact 40-hex signing key fingerprint
gpg --batch --yes --armor --detach-sign --digest-algo SHA256 -u "${KEY_FPR}!" -o "$RELEASE_DIR/manifest.json.asc" "$MANIFEST"
gpg --batch --yes --armor --detach-sign --digest-algo SHA256 -u "${KEY_FPR}!" -o "$RELEASE_DIR/SHA256SUMS.asc" "$SUMS"

# Optional export of PUBLIC key only (never private key!)
TMP_RING=""
trap 'if [ -n "$TMP_RING" ] && [ -f "$TMP_RING" ]; then rm -f "$TMP_RING"; fi' EXIT
if [ -n "$KEYRING_OUT" ]; then
    gpg --export "$KEY_FPR" > "$KEYRING_OUT"
    VERIFY_RING="$KEYRING_OUT"
else
    TMP_RING="$(mktemp "${TMPDIR:-/tmp}/giri-pubring.XXXXXX.gpg")"
    gpg --export "$KEY_FPR" > "$TMP_RING"
    VERIFY_RING="$TMP_RING"
fi

VERIFY_OUT_M="$(gpgv --status-fd 1 --keyring "$VERIFY_RING" "$RELEASE_DIR/manifest.json.asc" "$MANIFEST")"
printf '%s\n' "$VERIFY_OUT_M" | grep -q "^\[GNUPG:\] VALIDSIG ${KEY_FPR} " || {
    printf 'ERROR: Verified VALIDSIG fingerprint does not match requested %s.\n' "$KEY_FPR" >&2
    exit 74
}
VERIFY_OUT_S="$(gpgv --status-fd 1 --keyring "$VERIFY_RING" "$RELEASE_DIR/SHA256SUMS.asc" "$SUMS")"
printf '%s\n' "$VERIFY_OUT_S" | grep -q "^\[GNUPG:\] VALIDSIG ${KEY_FPR} " || {
    printf 'ERROR: Verified SHA256SUMS VALIDSIG fingerprint does not match requested %s.\n' "$KEY_FPR" >&2
    exit 74
}

MANIFEST_SHA="$(sha256sum "$MANIFEST" | awk '{print $1}')"
SUMS_SHA="$(sha256sum "$SUMS" | awk '{print $1}')"
TS="$(date -u '+%Y-%m-%dT%H:%M:%SZ')"
AUDIT_LINE="{\"signed_at_utc\":\"${TS}\",\"signer_fingerprint\":\"${KEY_FPR}\",\"manifest_sha256\":\"${MANIFEST_SHA}\",\"sha256sums_sha256\":\"${SUMS_SHA}\"}"

if [ -n "$AUDIT_LOG" ]; then
    printf '%s\n' "$AUDIT_LINE" >> "$AUDIT_LOG"
fi
printf 'GIRI_OFFLINE_SIGN_OK %s\n' "$AUDIT_LINE"

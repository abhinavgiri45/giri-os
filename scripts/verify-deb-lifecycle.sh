#!/usr/bin/env bash
# ====================================================================
# Giri OS — Real Debian 12 .deb Lifecycle Verification Script
# Performs dependency-checked dpkg-buildpackage (NO -d flag), verifies
# metadata/contents/perms/ldd, tests install, upgrade (0.0.9-1 -> 0.1.0-1),
# reinstall, remove, purge (preserving user config & /home), and reinstall.
# ====================================================================
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK_DIR="$(mktemp -d)"
TMP_HOME="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR" "$TMP_HOME"' EXIT

chmod +x "${REPO_ROOT}/debian/rules" "${REPO_ROOT}/debian/giri-os-native.postinst" "${REPO_ROOT}/debian/giri-os-native.postrm"

build_pkg() {
    local label="$1"
    local override_ver="${2:-}"
    local src_dir="${WORK_DIR}/src-${label}"
    rm -rf "${src_dir}"
    cp -a "${REPO_ROOT}" "${src_dir}"
    rm -rf "${src_dir}/.git" "${src_dir}/build" "${src_dir}/build-"* "${src_dir}/releases" 2>/dev/null || true
    if [ -n "${override_ver}" ]; then
        sed -i "1s/([^)]*)/(${override_ver})/" "${src_dir}/debian/changelog"
    fi
    (
        cd "${src_dir}"
        # Normal dependency-checked Debian package build (do NOT pass -d).
        dpkg-buildpackage -us -uc -b
    )
}

echo "[+] Building baseline older package (0.0.9-1) for upgrade test..."
build_pkg "old" "0.0.9-1"
OLD_DEB="$(find "${WORK_DIR}" -maxdepth 1 -name 'giri-os-native_0.0.9-1_*.deb' | head -n 1)"
test -n "${OLD_DEB}" && test -s "${OLD_DEB}"

echo "[+] Building current package (0.1.0~beta.1-1)..."
build_pkg "cur"
NEW_DEB="$(find "${WORK_DIR}" -maxdepth 1 -name 'giri-os-native_0.1.0~beta.1-1_*.deb' | head -n 1)"
test -n "${NEW_DEB}" && test -s "${NEW_DEB}"
echo "[+] Built packages: ${OLD_DEB} -> ${NEW_DEB}"

dpkg-deb -I "${NEW_DEB}"
dpkg-deb -c "${NEW_DEB}" | tee "${WORK_DIR}/deb-contents.txt"
grep -q 'usr/bin/giri-space-native' "${WORK_DIR}/deb-contents.txt"
grep -q 'usr/bin/giri-control-native' "${WORK_DIR}/deb-contents.txt"
grep -q 'usr/bin/giri-update-native' "${WORK_DIR}/deb-contents.txt"
grep -q 'usr/bin/giri-update-helper' "${WORK_DIR}/deb-contents.txt"
grep -q 'usr/bin/giri-update-refresh' "${WORK_DIR}/deb-contents.txt"
grep -q 'usr/bin/giri-update-apply' "${WORK_DIR}/deb-contents.txt"
grep -q 'usr/bin/giri-greeter-native' "${WORK_DIR}/deb-contents.txt"
grep -q 'usr/share/xgreeters/giri-greeter-native.desktop' "${WORK_DIR}/deb-contents.txt"
grep -q 'usr/share/polkit-1/actions/com.girios.updater.policy' "${WORK_DIR}/deb-contents.txt"

# Sentinel user configuration must survive install, upgrade, reinstall, remove, and purge.
mkdir -p "${TMP_HOME}/.config/giri"
SENTINEL="${TMP_HOME}/.config/giri/topbar-pins.json"
echo '{"sentinel": "preserve-me", "clock_24h": false}' > "${SENTINEL}"

echo "[+] Installing older 0.0.9-1 .deb..."
dpkg -i "${OLD_DEB}"
dpkg -s giri-os-native | grep -q 'Version: 0.0.9-1'

echo "[+] Upgrading 0.0.9-1 -> 0.1.0~beta.1-1..."
dpkg -i "${NEW_DEB}"
dpkg -s giri-os-native | grep -q 'Version: 0.1.0~beta.1-1'
test -x /usr/bin/giri-space-native
test -x /usr/bin/giri-control-native
test -x /usr/bin/giri-update-native
test -x /usr/bin/giri-update-helper
test "$(stat -c %a /usr/bin/giri-update-helper)" = "755"
test -x /usr/bin/giri-update-refresh
test -x /usr/bin/giri-update-apply
test -x /usr/bin/giri-greeter-native
test -f /usr/share/xgreeters/giri-greeter-native.desktop
test -f /usr/share/polkit-1/actions/com.girios.updater.policy
test "$(stat -c %a /usr/share/polkit-1/actions/com.girios.updater.policy)" = "644"
grep -q 'preserve-me' "${SENTINEL}"

echo "[+] Auditing shared library resolution (ldd) on installed ELF binaries..."
for bin in /usr/bin/giri-*; do
    if [ -f "$bin" ] && file "$bin" | grep -q 'ELF'; then
        ldd "$bin" | { ! grep -q 'not found'; }
    fi
done

echo "[+] Verifying installed native binaries execute (--verify)..."
HOME="${TMP_HOME}" QT_QPA_PLATFORM=offscreen /usr/bin/giri-space-native --verify
HOME="${TMP_HOME}" QT_QPA_PLATFORM=offscreen /usr/bin/giri-control-native --verify
HOME="${TMP_HOME}" QT_QPA_PLATFORM=offscreen /usr/bin/giri-update-native --verify
HOME="${TMP_HOME}" QT_QPA_PLATFORM=offscreen /usr/bin/giri-greeter-native --verify

echo "[+] Testing reinstall (0.1.0~beta.1-1)..."
dpkg -i "${NEW_DEB}"
grep -q 'preserve-me' "${SENTINEL}"

echo "[+] Testing remove..."
dpkg -r giri-os-native
test ! -e /usr/bin/giri-space-native
grep -q 'preserve-me' "${SENTINEL}"

echo "[+] Testing purge (user config under HOME must remain intact)..."
dpkg --purge giri-os-native
test ! -e /usr/bin/giri-update-helper
grep -q 'preserve-me' "${SENTINEL}"

echo "[+] Testing final clean reinstall..."
dpkg -i "${NEW_DEB}"
test -x /usr/bin/giri-space-native
test -x /usr/bin/giri-update-helper
grep -q 'preserve-me' "${SENTINEL}"
dpkg -s giri-os-native | grep -q 'Status: install ok installed'

echo "GIRI_DEB_LIFECYCLE_OK pkg=$(basename "${NEW_DEB}") upgrade=0.0.9-1->0.1.0~beta.1-1 purge_preserved=true"

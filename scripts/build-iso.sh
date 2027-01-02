#!/usr/bin/env bash
# ====================================================================
# GIRI OS 0.1 "Genesis" — Master ISO Build Script
# Author: Abhinav Giri / Giri OS Core Engineering Team
# License: GPL-3.0-or-later
# Base: Debian 12 (Bookworm) amd64
# ====================================================================

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
LIVE_BUILD_DIR="${PROJECT_ROOT}/build/live-build"
RELEASES_DIR="${PROJECT_ROOT}/releases"

echo "======================================================================"
echo "          GIRI OS 0.1 'GENESIS' — OFFICIAL ISO BUILD PIPELINE          "
echo "                Founder & Lead Architect: Abhinav Giri                "
echo "                 A new way to experience computing.                  "
echo "======================================================================"

# 1. Privileges Pre-Flight Check
if [[ "${EUID}" -ne 0 ]]; then
    echo "[-] Error: ISO generation requires root privileges to configure chroot"
    echo "    and manage loop devices. Please re-run with: sudo $0"
    exit 1
fi

# Ensure DEBOOTSTRAP_OPTIONS uses Debian archive keyring and ca-certificates for HTTPS security repo
export DEBOOTSTRAP_OPTIONS="${DEBOOTSTRAP_OPTIONS:---keyring=/usr/share/keyrings/debian-archive-keyring.gpg --include=ca-certificates}"

# 2. Disk Space Safety Check
echo "[+] Checking available disk space..."
mkdir -p "${LIVE_BUILD_DIR}"
mkdir -p "${RELEASES_DIR}"
AVAILABLE_KB=$(df -P "${LIVE_BUILD_DIR}" | awk 'NR==2 {print $4}')
REQUIRED_KB=$((12 * 1024 * 1024)) # 12 GB in KB minimum

if [[ "${AVAILABLE_KB}" -lt "${REQUIRED_KB}" ]]; then
    echo "[-] Error: Insufficient free disk space."
    echo "    Available: $((AVAILABLE_KB / 1024 / 1024)) GB"
    echo "    Required:  12 GB minimum for Debian live-build caching and squashfs."
    exit 1
fi
echo "[+] Disk space verified: $((AVAILABLE_KB / 1024 / 1024)) GB free."

# 3. Check Required Tools
MISSING_TOOLS=()
for tool in lb debootstrap mksquashfs xorriso; do
    if ! command -v "${tool}" >/dev/null 2>&1; then
        MISSING_TOOLS+=("${tool}")
    fi
done

if [[ ${#MISSING_TOOLS[@]} -gt 0 ]]; then
    echo "[-] Error: Missing required build tools: ${MISSING_TOOLS[*]}"
    echo "    Please run: sudo ./scripts/setup-dev-env.sh"
    exit 1
fi

# Ensure executable permissions on helper scripts and hooks
chmod +x "${LIVE_BUILD_DIR}/auto/"* 2>/dev/null || true
chmod +x "${LIVE_BUILD_DIR}/config/hooks/live/"* 2>/dev/null || true
# Ubuntu 24.04 ships live-build 3.0~a57, which discovers hooks directly in config/hooks/*.{chroot,binary}
# rather than config/hooks/live/. Stage them there when running live-build 3.x so branding, Plymouth,
# live user, ldconfig, and canonical kernel links actually execute!
LB_VER="$(lb --version 2>/dev/null | head -n 1 || true)"
if [[ "${LB_VER}" == 3.* ]] || [[ "${LB_VER}" == *"3.0~"* ]]; then
    echo "[+] Detected live-build 3.x (${LB_VER}); staging hooks into config/hooks/..."
    rm -f "${LIVE_BUILD_DIR}/config/hooks/"*.chroot "${LIVE_BUILD_DIR}/config/hooks/"*.binary 2>/dev/null || true
    cp -f "${LIVE_BUILD_DIR}/config/hooks/live/"*.hook.chroot "${LIVE_BUILD_DIR}/config/hooks/"
    cp -f "${LIVE_BUILD_DIR}/config/hooks/live/"*.hook.binary "${LIVE_BUILD_DIR}/config/hooks/"
    chmod +x "${LIVE_BUILD_DIR}/config/hooks/"*.chroot "${LIVE_BUILD_DIR}/config/hooks/"*.binary 2>/dev/null || true
    rm -rf "${LIVE_BUILD_DIR}/config/hooks/binary" 2>/dev/null || true
else
    mkdir -p "${LIVE_BUILD_DIR}/config/hooks/binary"
    if [ -f "${LIVE_BUILD_DIR}/config/hooks/live/99-link-canonical-kernel.hook.binary" ]; then
        cp -f "${LIVE_BUILD_DIR}/config/hooks/live/99-link-canonical-kernel.hook.binary" "${LIVE_BUILD_DIR}/config/hooks/binary/99-link-canonical-kernel.hook.binary" 2>/dev/null || true
    fi
    chmod +x "${LIVE_BUILD_DIR}/config/hooks/binary/"* 2>/dev/null || true
fi

# Patch live-build helper scripts for Debian Bookworm archive layout and bootloader compatibility
if [ -f "${PROJECT_ROOT}/scripts/patch-live-build.py" ]; then
    echo "[+] Running Giri OS live-build compatibility patcher..."
    python3 "${PROJECT_ROOT}/scripts/patch-live-build.py" || true
fi

# Helper: Locate and copy 32-bit BIOS Syslinux COM32 modules (strictly excluding 64-bit EFI modules)
copy_bios_com32_module() {
    local mod="$1"
    local dest_dir="$2"
    local found=""

    # Prioritized search list: explicit 32-bit BIOS syslinux module paths
    for candidate in \
        "/usr/lib/syslinux/modules/bios/${mod}" \
        "/usr/lib/ISOLINUX/${mod}" \
        "/usr/share/syslinux/themes/debian-bookworm/isolinux-live/${mod}" \
        "/usr/share/syslinux/${mod}"; do
        if [ -f "${candidate}" ]; then
            case "${candidate}" in
                *efi*) ;; # Explicitly skip 64-bit EFI modules
                *) found="${candidate}"; break ;;
            esac
        fi
    done

    # Fallback search strictly excluding any path containing 'efi'
    if [ -z "${found}" ]; then
        found=$(find /usr/lib/syslinux /usr/share/syslinux -not -path "*/efi*" -name "${mod}" 2>/dev/null | head -n 1 || true)
    fi

    if [ -n "${found}" ] && [ -f "${found}" ]; then
        mkdir -p "${dest_dir}"
        # Remove any existing destination file or dangling symlink first to prevent cp write-through errors
        rm -f "${dest_dir}/${mod}" 2>/dev/null || true
        cp -fL "${found}" "${dest_dir}/${mod}" 2>/dev/null || cp -f "${found}" "${dest_dir}/${mod}" || true
    fi
}

# Dereference and replace any symlinks in host live-build bootloader templates with actual binaries
if [ -d /usr/share/live/build/bootloaders ]; then
    echo "[+] Resolving and dereferencing bootloader template symlinks in /usr/share/live/build/bootloaders..."
    for bin_path in /usr/lib/ISOLINUX/isolinux.bin /usr/share/isolinux/isolinux.bin /usr/lib/syslinux/isolinux.bin; do
        if [ -f "$bin_path" ]; then
            rm -f /usr/share/live/build/bootloaders/isolinux/isolinux.bin 2>/dev/null || true
            cp -fL "$bin_path" /usr/share/live/build/bootloaders/isolinux/isolinux.bin 2>/dev/null || true
            break
        fi
    done
    for mod in vesamenu.c32 ldlinux.c32 libcom32.c32 libutil.c32 libmenu.c32 libgpl.c32 hdt.c32 chain.c32 menu.c32; do
        copy_bios_com32_module "$mod" /usr/share/live/build/bootloaders/syslinux_common
        copy_bios_com32_module "$mod" /usr/share/live/build/bootloaders/isolinux
    done
fi

# 4. Stage Chroot Overlays (Branding, Themes, Desktop, Core Services)
echo "[+] Staging Giri OS branding and desktop components into chroot overlays..."
INCLUDES_CHROOT="${LIVE_BUILD_DIR}/config/includes.chroot"
mkdir -p "${INCLUDES_CHROOT}/usr/share/plymouth/themes/giri-genesis"
mkdir -p "${INCLUDES_CHROOT}/usr/share/grub/themes/giri"
mkdir -p "${INCLUDES_CHROOT}/usr/share/backgrounds/giri-os/thumbnails"
mkdir -p "${INCLUDES_CHROOT}/usr/share/backgrounds/giri-os/previews"
mkdir -p "${INCLUDES_CHROOT}/usr/share/pixmaps"
mkdir -p "${INCLUDES_CHROOT}/usr/share/icons/hicolor/scalable/apps"
mkdir -p "${INCLUDES_CHROOT}/usr/share/icons/hicolor/48x48/apps"
mkdir -p "${INCLUDES_CHROOT}/usr/share/applications"
mkdir -p "${INCLUDES_CHROOT}/usr/share/giri-space"
mkdir -p "${INCLUDES_CHROOT}/usr/lib/giri/hardware"
mkdir -p "${INCLUDES_CHROOT}/usr/lib/giri/compatibility"
mkdir -p "${INCLUDES_CHROOT}/usr/lib/giri/gaming"
mkdir -p "${INCLUDES_CHROOT}/usr/lib/giri/updater"
mkdir -p "${INCLUDES_CHROOT}/usr/lib/giri/first-boot"
mkdir -p "${INCLUDES_CHROOT}/etc/calamares/modules"
mkdir -p "${INCLUDES_CHROOT}/etc/calamares/branding/giri"
mkdir -p "${INCLUDES_CHROOT}/usr/share/calamares/branding/giri"
mkdir -p "${INCLUDES_CHROOT}/etc/skel/Desktop"

# 4a. Copy Official Wallpaper Collection, Thumbnails, Previews, Metadata & Logos
rm -rf "${INCLUDES_CHROOT}/usr/share/backgrounds/"*.png "${INCLUDES_CHROOT}/usr/share/backgrounds/"*.svg "${INCLUDES_CHROOT}/usr/share/backgrounds/"*.json "${INCLUDES_CHROOT}/usr/share/backgrounds/thumbnails" 2>/dev/null || true
rm -rf "${INCLUDES_CHROOT}/usr/share/backgrounds/giri-os/"* 2>/dev/null || true
mkdir -p "${INCLUDES_CHROOT}/usr/share/backgrounds/giri-os/thumbnails"
mkdir -p "${INCLUDES_CHROOT}/usr/share/backgrounds/giri-os/previews"
cp -f "${PROJECT_ROOT}/branding/wallpapers/"wallpaper_*.png "${INCLUDES_CHROOT}/usr/share/backgrounds/giri-os/"
cp -f "${PROJECT_ROOT}/branding/wallpapers/"*.json "${INCLUDES_CHROOT}/usr/share/backgrounds/giri-os/"
cp -f "${PROJECT_ROOT}/branding/wallpapers/thumbnails/"wallpaper_*.png "${INCLUDES_CHROOT}/usr/share/backgrounds/giri-os/thumbnails/"
if [ -d "${PROJECT_ROOT}/branding/wallpapers/previews" ]; then
    cp -f "${PROJECT_ROOT}/branding/wallpapers/previews/"wallpaper_*.png "${INCLUDES_CHROOT}/usr/share/backgrounds/giri-os/previews/" || true
fi
cp -f "${PROJECT_ROOT}/branding/logo/"*.svg "${INCLUDES_CHROOT}/usr/share/backgrounds/" || true
cp -f "${PROJECT_ROOT}/branding/logo/"*.png "${INCLUDES_CHROOT}/usr/share/backgrounds/" || true
cp -f "${PROJECT_ROOT}/branding/logo/giri-os-icon.png" "${INCLUDES_CHROOT}/usr/share/pixmaps/giri-os-icon.png" || true
if [ -f "${PROJECT_ROOT}/branding/logo/giri-os-logo.png" ]; then
    cp -f "${PROJECT_ROOT}/branding/logo/giri-os-logo.png" "${INCLUDES_CHROOT}/usr/share/pixmaps/giri-os-logo.png" || true
elif [ -f "${PROJECT_ROOT}/installer/calamares/branding/giri/productLogo.png" ]; then
    cp -f "${PROJECT_ROOT}/installer/calamares/branding/giri/productLogo.png" "${INCLUDES_CHROOT}/usr/share/pixmaps/giri-os-logo.png" || true
fi
cp -f "${PROJECT_ROOT}/branding/logo/giri-os-icon.svg" "${INCLUDES_CHROOT}/usr/share/icons/hicolor/scalable/apps/giri-os-icon.svg" || true
cp -f "${PROJECT_ROOT}/branding/logo/giri-os-icon.png" "${INCLUDES_CHROOT}/usr/share/icons/hicolor/48x48/apps/giri-os-icon.png" || true

# 4b. Copy Plymouth Theme
cp -rf "${PROJECT_ROOT}/boot/plymouth/giri-genesis/"* "${INCLUDES_CHROOT}/usr/share/plymouth/themes/giri-genesis/"

# 4c. Copy GRUB Theme assets only (exclude live ISO grub.cfg and generator scripts)
cp -f "${PROJECT_ROOT}/boot/grub/theme.txt" "${INCLUDES_CHROOT}/usr/share/grub/themes/giri/" 2>/dev/null || true
cp -f "${PROJECT_ROOT}/boot/grub/"*.png "${INCLUDES_CHROOT}/usr/share/grub/themes/giri/" 2>/dev/null || true
cp -f "${PROJECT_ROOT}/boot/grub/"*.pf2 "${INCLUDES_CHROOT}/usr/share/grub/themes/giri/" 2>/dev/null || true

# 4d. Copy Giri Space Desktop
cp -rf "${PROJECT_ROOT}/desktop/giri-space/"* "${INCLUDES_CHROOT}/usr/share/giri-space/"
mkdir -p "${INCLUDES_CHROOT}/usr/share/xsessions"
cp -f "${PROJECT_ROOT}/desktop/giri-space/session/"*.desktop "${INCLUDES_CHROOT}/usr/share/xsessions/" || true

# 4e. Copy Core Giri Subsystems
cp -rf "${PROJECT_ROOT}/hardware/"* "${INCLUDES_CHROOT}/usr/lib/giri/hardware/"
cp -rf "${PROJECT_ROOT}/compatibility/"* "${INCLUDES_CHROOT}/usr/lib/giri/compatibility/"
cp -rf "${PROJECT_ROOT}/gaming/"* "${INCLUDES_CHROOT}/usr/lib/giri/gaming/"
cp -rf "${PROJECT_ROOT}/updater/"* "${INCLUDES_CHROOT}/usr/lib/giri/updater/"
cp -rf "${PROJECT_ROOT}/installer/first-boot/"* "${INCLUDES_CHROOT}/usr/lib/giri/first-boot/"
mkdir -p "${INCLUDES_CHROOT}/usr/bin"

# Ensure execution permissions on all session scripts and core binaries
chmod +x "${INCLUDES_CHROOT}/usr/share/giri-space/session/giri-session" 2>/dev/null || true
chmod +x "${INCLUDES_CHROOT}/usr/share/giri-space/shell/"*.py 2>/dev/null || true
chmod +x "${INCLUDES_CHROOT}/usr/share/giri-space/control-center/"*.py 2>/dev/null || true
chmod +x "${INCLUDES_CHROOT}/usr/share/giri-space/launcher/"*.py 2>/dev/null || true
chmod +x "${INCLUDES_CHROOT}/usr/share/giri-space/shortcuts/"*.py 2>/dev/null || true
chmod +x "${INCLUDES_CHROOT}/usr/lib/giri/hardware/giri-hw/"*.py 2>/dev/null || true
chmod +x "${INCLUDES_CHROOT}/usr/lib/giri/compatibility/giri-bridge/"*.py 2>/dev/null || true
chmod +x "${INCLUDES_CHROOT}/usr/lib/giri/gaming/giri-gaming/"*.py 2>/dev/null || true
chmod +x "${INCLUDES_CHROOT}/usr/lib/giri/updater/giri-update/"*.py 2>/dev/null || true
chmod +x "${INCLUDES_CHROOT}/usr/lib/giri/first-boot/"*.py 2>/dev/null || true

# Direct binary in /usr/bin with explicit 0755 permissions
cp -f "${PROJECT_ROOT}/desktop/giri-space/session/giri-session" "${INCLUDES_CHROOT}/usr/bin/giri-session" 2>/dev/null || true
chmod 0755 "${INCLUDES_CHROOT}/usr/bin/giri-session" 2>/dev/null || true
chmod 0755 "${INCLUDES_CHROOT}/usr/share/giri-space/session/giri-session" 2>/dev/null || true
cp -f "${PROJECT_ROOT}/desktop/giri-space/session/giri-lock" "${INCLUDES_CHROOT}/usr/bin/giri-lock" 2>/dev/null || true
chmod 0755 "${INCLUDES_CHROOT}/usr/bin/giri-lock" 2>/dev/null || true
chmod 0755 "${INCLUDES_CHROOT}/usr/share/giri-space/session/giri-lock" 2>/dev/null || true
chmod 0755 "${INCLUDES_CHROOT}/usr/share/giri-space/session/giri_lock_ui.py" 2>/dev/null || true
chmod 0755 "${INCLUDES_CHROOT}/usr/share/giri-space/session/giri_account_switcher.py" 2>/dev/null || true
mkdir -p "${INCLUDES_CHROOT}/usr/share/giri-space/shell/icons" 2>/dev/null || true
cp -f "${PROJECT_ROOT}/desktop/giri-space/shell/icons/"*.png "${INCLUDES_CHROOT}/usr/share/giri-space/shell/icons/" 2>/dev/null || true
ln -sf /usr/share/xsessions/giri-space-classic.desktop "${INCLUDES_CHROOT}/usr/share/xsessions/default.desktop" 2>/dev/null || true
ln -sf /usr/share/giri-space/shell/giri_space.py "${INCLUDES_CHROOT}/usr/bin/giri-space" 2>/dev/null || true
ln -sf /usr/lib/giri/hardware/giri-hw/detector.py "${INCLUDES_CHROOT}/usr/bin/giri-hw" 2>/dev/null || true
ln -sf /usr/lib/giri/compatibility/giri-bridge/runner.py "${INCLUDES_CHROOT}/usr/bin/giri-bridge" 2>/dev/null || true
ln -sf /usr/lib/giri/gaming/giri-gaming/governor.py "${INCLUDES_CHROOT}/usr/bin/giri-game" 2>/dev/null || true
ln -sf /usr/lib/giri/updater/giri-update/client.py "${INCLUDES_CHROOT}/usr/bin/giri-update" 2>/dev/null || true
ln -sf /usr/share/giri-space/session/giri_recovery.py "${INCLUDES_CHROOT}/usr/bin/giri-recovery" 2>/dev/null || true
chmod 0755 "${INCLUDES_CHROOT}/usr/share/giri-space/session/giri_recovery.py" 2>/dev/null || true

# Display setup script: keep Plymouth splash retained until Xorg/greeter takes over (no synchronous xrandr reprobe)
cat << 'EOF' > "${INCLUDES_CHROOT}/usr/bin/giri-display-setup"
#!/bin/sh
if command -v plymouth >/dev/null 2>&1 && plymouth --ping >/dev/null 2>&1; then
    plymouth --quit --retain-splash || true
fi
exit 0
EOF
chmod +x "${INCLUDES_CHROOT}/usr/bin/giri-display-setup"

# Preconfigure LightDM & installed-system GRUB splash defaults in includes.chroot
mkdir -p "${INCLUDES_CHROOT}/etc/lightdm/lightdm.conf.d"
cat << 'EOF' > "${INCLUDES_CHROOT}/etc/lightdm/lightdm.conf.d/01-giri-defaults.conf"
[Seat:*]
greeter-session=lightdm-gtk-greeter
user-session=giri-space-modern
autologin-user=giri
autologin-user-timeout=0
display-setup-script=/usr/bin/giri-display-setup
EOF
if [ -f "${PROJECT_ROOT}/desktop/giri-space/greeter/lightdm-gtk-greeter.conf" ]; then
    cp -f "${PROJECT_ROOT}/desktop/giri-space/greeter/lightdm-gtk-greeter.conf" "${INCLUDES_CHROOT}/etc/lightdm/lightdm-gtk-greeter.conf"
    chmod 0644 "${INCLUDES_CHROOT}/etc/lightdm/lightdm-gtk-greeter.conf"
fi
mkdir -p "${INCLUDES_CHROOT}/etc/default/grub.d"
cat << 'EOF' > "${INCLUDES_CHROOT}/etc/default/grub.d/90-giri-splash.cfg"
GRUB_DISTRIBUTOR="Giri OS"
GRUB_TIMEOUT_STYLE=hidden
GRUB_TIMEOUT=2
GRUB_DISABLE_RECOVERY=false
GRUB_BACKGROUND=""
GRUB_CMDLINE_LINUX_DEFAULT="quiet splash loglevel=3 udev.log_priority=3 vt.global_cursor_default=0"
GRUB_THEME="/usr/share/grub/themes/giri/theme.txt"
EOF
chmod 0644 "${INCLUDES_CHROOT}/etc/default/grub.d/90-giri-splash.cfg"
cat << 'EOF' > "${INCLUDES_CHROOT}/usr/bin/giri-welcome"
#!/bin/sh
exec python3 /usr/lib/giri/first-boot/giri_welcome.py "$@"
EOF
chmod +x "${INCLUDES_CHROOT}/usr/bin/giri-welcome"

cat << 'EOF' > "${INCLUDES_CHROOT}/usr/bin/giri-firstboot"
#!/bin/sh
exec python3 /usr/lib/giri/first-boot/first_boot_wizard.py "$@"
EOF
chmod +x "${INCLUDES_CHROOT}/usr/bin/giri-firstboot"

cat << 'EOF' > "${INCLUDES_CHROOT}/usr/bin/giri-search"
#!/bin/sh
exec python3 /usr/share/giri-space/launcher/quick_search.py "$@"
EOF
chmod +x "${INCLUDES_CHROOT}/usr/bin/giri-search"

cat << 'EOF' > "${INCLUDES_CHROOT}/usr/bin/giri-snip"
#!/bin/sh
exec python3 /usr/share/giri-space/shortcuts/giri_snip.py "$@"
EOF
chmod +x "${INCLUDES_CHROOT}/usr/bin/giri-snip"

cat << 'EOF' > "${INCLUDES_CHROOT}/usr/bin/giri-nightlight"
#!/bin/sh
exec python3 /usr/share/giri-space/shell/giri_nightlight.py "$@"
EOF
chmod +x "${INCLUDES_CHROOT}/usr/bin/giri-nightlight"

cat << 'EOF' > "${INCLUDES_CHROOT}/usr/bin/giri-control"
#!/bin/sh
if command -v giri-control-native >/dev/null 2>&1; then
    exec giri-control-native "$@"
fi
exec python3 /usr/share/giri-space/control-center/control_center.py "$@"
EOF
chmod +x "${INCLUDES_CHROOT}/usr/bin/giri-control"

# 4f. Copy Calamares Installer Settings, Modules & Branding
mkdir -p "${INCLUDES_CHROOT}/etc/calamares/modules" \
         "${INCLUDES_CHROOT}/etc/calamares/branding/giri" \
         "${INCLUDES_CHROOT}/usr/share/calamares/branding/giri"
cp -f "${PROJECT_ROOT}/installer/calamares/settings.conf" "${INCLUDES_CHROOT}/etc/calamares/" || true
for mod_f in "${PROJECT_ROOT}/installer/calamares/modules/"*; do
    [ "$(basename "$mod_f")" = "branding.desc" ] && continue
    cp -f "$mod_f" "${INCLUDES_CHROOT}/etc/calamares/modules/" || true
done
if [ -d "${PROJECT_ROOT}/installer/calamares/branding/giri" ]; then
    cp -rf "${PROJECT_ROOT}/installer/calamares/branding/giri/"* "${INCLUDES_CHROOT}/etc/calamares/branding/giri/" || true
    cp -rf "${PROJECT_ROOT}/installer/calamares/branding/giri/"* "${INCLUDES_CHROOT}/usr/share/calamares/branding/giri/" || true
fi
if [ -f "${PROJECT_ROOT}/branding/wallpapers/wallpaper_001.png" ]; then
    cp -f "${PROJECT_ROOT}/branding/wallpapers/wallpaper_001.png" "${INCLUDES_CHROOT}/etc/calamares/branding/giri/productWelcome.png" || true
    cp -f "${PROJECT_ROOT}/branding/wallpapers/wallpaper_001.png" "${INCLUDES_CHROOT}/usr/share/calamares/branding/giri/productWelcome.png" || true
fi

# 4f-native. Stage Prebuilt or Freshly Built Native C17/C++20 Libraries & Executables
NATIVE_STAGE="${GIRI_NATIVE_STAGE_DIR:-${PROJECT_ROOT}/build-native-stage}"
if [ -d "${NATIVE_STAGE}/usr" ]; then
    echo "[+] Staging prebuilt native C17/C++20 artifacts from ${NATIVE_STAGE}/usr..."
    cp -rf "${NATIVE_STAGE}/usr/"* "${INCLUDES_CHROOT}/usr/"
elif [ -n "${GIRI_BUILD_NATIVE_IN_ISO:-}" ] && command -v cmake >/dev/null 2>&1; then
    echo "[+] Compiling native C17/C++20 targets for ISO inclusion..."
    cmake -S "${PROJECT_ROOT}" -B "${PROJECT_ROOT}/build-iso-native" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX=/usr \
        -DGIRI_BUILD_TESTS=OFF \
        -DGIRI_REQUIRE_GLASS=ON \
        -DGIRI_WARNINGS_AS_ERRORS=ON
    cmake --build "${PROJECT_ROOT}/build-iso-native" --parallel
    DESTDIR="${INCLUDES_CHROOT}" cmake --install "${PROJECT_ROOT}/build-iso-native"
fi

# 4g. Copy System release files and configurations
cp -f "${PROJECT_ROOT}/system/etc/os-release" "${INCLUDES_CHROOT}/etc/os-release"
cp -f "${PROJECT_ROOT}/system/etc/issue" "${INCLUDES_CHROOT}/etc/issue"
cp -f "${PROJECT_ROOT}/system/etc/lsb-release" "${INCLUDES_CHROOT}/etc/lsb-release"
cp -f "${PROJECT_ROOT}/system/etc/giri-wallpaper.json" "${INCLUDES_CHROOT}/etc/giri-wallpaper.json" || true
cp -f "${PROJECT_ROOT}/system/etc/giri-desktop-prefs.json" "${INCLUDES_CHROOT}/etc/giri-desktop-prefs.json" || true
if [ -f "${PROJECT_ROOT}/system/etc/40-libinput.conf" ]; then
    mkdir -p "${INCLUDES_CHROOT}/etc/X11/xorg.conf.d"
    cp -f "${PROJECT_ROOT}/system/etc/40-libinput.conf" "${INCLUDES_CHROOT}/etc/X11/xorg.conf.d/40-libinput.conf"
    chmod 0644 "${INCLUDES_CHROOT}/etc/X11/xorg.conf.d/40-libinput.conf"
fi
if [ -f "${PROJECT_ROOT}/system/polkit/com.girios.updater.policy" ]; then
    mkdir -p "${INCLUDES_CHROOT}/usr/share/polkit-1/actions"
    cp -f "${PROJECT_ROOT}/system/polkit/com.girios.updater.policy" "${INCLUDES_CHROOT}/usr/share/polkit-1/actions/com.girios.updater.policy"
    chmod 0644 "${INCLUDES_CHROOT}/usr/share/polkit-1/actions/com.girios.updater.policy"
fi
if [ -f "${PROJECT_ROOT}/system/bin/giri-update-helper" ]; then
    mkdir -p "${INCLUDES_CHROOT}/usr/bin"
    cp -f "${PROJECT_ROOT}/system/bin/giri-update-helper" "${INCLUDES_CHROOT}/usr/bin/giri-update-helper"
    chmod 0755 "${INCLUDES_CHROOT}/usr/bin/giri-update-helper"
fi
if [ -f "${PROJECT_ROOT}/system/polkit/com.girios.store.policy" ]; then
    mkdir -p "${INCLUDES_CHROOT}/usr/share/polkit-1/actions"
    cp -f "${PROJECT_ROOT}/system/polkit/com.girios.store.policy" "${INCLUDES_CHROOT}/usr/share/polkit-1/actions/com.girios.store.policy"
    chmod 0644 "${INCLUDES_CHROOT}/usr/share/polkit-1/actions/com.girios.store.policy"
fi
if [ -f "${PROJECT_ROOT}/system/bin/giri-pkg-helper" ]; then
    mkdir -p "${INCLUDES_CHROOT}/usr/bin"
    cp -f "${PROJECT_ROOT}/system/bin/giri-pkg-helper" "${INCLUDES_CHROOT}/usr/bin/giri-pkg-helper"
    chmod 0755 "${INCLUDES_CHROOT}/usr/bin/giri-pkg-helper"
fi
for upd_wrap in giri-update-refresh giri-update-apply giri-migrate-helper giri-update-migrate giri-update-rollback giri-account-helper giri-set-initial-password giri-welcome-cleanup giri-install-launch giri-installer-create-user giri-calamares-run giri-calamares-sfdisk-clamp; do
    if [ -f "${PROJECT_ROOT}/system/bin/${upd_wrap}" ]; then
        mkdir -p "${INCLUDES_CHROOT}/usr/bin"
        cp -f "${PROJECT_ROOT}/system/bin/${upd_wrap}" "${INCLUDES_CHROOT}/usr/bin/${upd_wrap}"
        chmod 0755 "${INCLUDES_CHROOT}/usr/bin/${upd_wrap}"
    fi
done
for extra_pol in com.girios.accounts.policy com.girios.welcome.policy; do
    if [ -f "${PROJECT_ROOT}/system/polkit/${extra_pol}" ]; then
        mkdir -p "${INCLUDES_CHROOT}/usr/share/polkit-1/actions"
        cp -f "${PROJECT_ROOT}/system/polkit/${extra_pol}" "${INCLUDES_CHROOT}/usr/share/polkit-1/actions/${extra_pol}"
        chmod 0644 "${INCLUDES_CHROOT}/usr/share/polkit-1/actions/${extra_pol}"
    fi
done
if [ -f "${PROJECT_ROOT}/system/systemd/giri-upgrade-recovery.service" ]; then
    mkdir -p "${INCLUDES_CHROOT}/lib/systemd/system"
    cp -f "${PROJECT_ROOT}/system/systemd/giri-upgrade-recovery.service" "${INCLUDES_CHROOT}/lib/systemd/system/giri-upgrade-recovery.service"
    chmod 0644 "${INCLUDES_CHROOT}/lib/systemd/system/giri-upgrade-recovery.service"
fi
if [ -f "${PROJECT_ROOT}/desktop/giri-space/greeter/giri-greeter-native.desktop" ]; then
    mkdir -p "${INCLUDES_CHROOT}/usr/share/xgreeters"
    cp -f "${PROJECT_ROOT}/desktop/giri-space/greeter/giri-greeter-native.desktop" "${INCLUDES_CHROOT}/usr/share/xgreeters/giri-greeter-native.desktop"
    chmod 0644 "${INCLUDES_CHROOT}/usr/share/xgreeters/giri-greeter-native.desktop"
fi

# 4h. Copy Desktop entries to /usr/share/applications/ only; live installer shortcut alone on /etc/skel/Desktop/
cp -f "${PROJECT_ROOT}/desktop/giri-space/shortcuts/"*.desktop "${INCLUDES_CHROOT}/usr/share/applications/" || true
if [ -f "${PROJECT_ROOT}/desktop/giri-space/shortcuts/install-giri.desktop" ]; then
    cp -f "${PROJECT_ROOT}/desktop/giri-space/shortcuts/install-giri.desktop" "${INCLUDES_CHROOT}/etc/skel/Desktop/" || true
fi
mkdir -p "${INCLUDES_CHROOT}/etc/skel/.config/openbox" \
         "${INCLUDES_CHROOT}/etc/skel/.config/picom" \
         "${INCLUDES_CHROOT}/etc/skel/.config/dunst" \
         "${INCLUDES_CHROOT}/etc/skel/.config/gtk-3.0" \
         "${INCLUDES_CHROOT}/etc/skel/.themes" \
         "${INCLUDES_CHROOT}/etc/xdg/picom" \
         "${INCLUDES_CHROOT}/etc/xdg/dunst" \
         "${INCLUDES_CHROOT}/usr/share/themes"
cp -rf "${PROJECT_ROOT}/system/skel/.config/openbox/"* "${INCLUDES_CHROOT}/etc/skel/.config/openbox/" 2>/dev/null || true
cp -rf "${PROJECT_ROOT}/system/skel/.config/picom/"* "${INCLUDES_CHROOT}/etc/skel/.config/picom/" 2>/dev/null || true
cp -rf "${PROJECT_ROOT}/system/skel/.config/picom/"* "${INCLUDES_CHROOT}/etc/xdg/picom/" 2>/dev/null || true
cp -rf "${PROJECT_ROOT}/system/skel/.config/dunst/"* "${INCLUDES_CHROOT}/etc/skel/.config/dunst/" 2>/dev/null || true
cp -rf "${PROJECT_ROOT}/system/skel/.config/dunst/"* "${INCLUDES_CHROOT}/etc/xdg/dunst/" 2>/dev/null || true
cp -rf "${PROJECT_ROOT}/system/skel/.config/gtk-3.0/"* "${INCLUDES_CHROOT}/etc/skel/.config/gtk-3.0/" 2>/dev/null || true
cp -rf "${PROJECT_ROOT}/system/skel/.themes/"* "${INCLUDES_CHROOT}/etc/skel/.themes/" 2>/dev/null || true
cp -rf "${PROJECT_ROOT}/system/skel/.themes/"* "${INCLUDES_CHROOT}/usr/share/themes/" 2>/dev/null || true

# 4i. Stage Binary ISO Bootloader Assets (GRUB and ISOLINUX)
echo "[+] Staging binary bootloader configurations for hybrid BIOS/UEFI boot..."
INCLUDES_BINARY="${LIVE_BUILD_DIR}/config/includes.binary"
BOOTLOADERS_ISOLINUX="${LIVE_BUILD_DIR}/config/bootloaders/isolinux"
BOOTLOADERS_COMMON="${LIVE_BUILD_DIR}/config/bootloaders/syslinux_common"
BOOTLOADERS_GRUBEFI="${LIVE_BUILD_DIR}/config/bootloaders/grub-efi"

mkdir -p "${INCLUDES_BINARY}/boot/grub/themes/giri"
mkdir -p "${INCLUDES_BINARY}/isolinux"
mkdir -p "${BOOTLOADERS_ISOLINUX}"
mkdir -p "${BOOTLOADERS_COMMON}"
mkdir -p "${BOOTLOADERS_GRUBEFI}"
mkdir -p "${INCLUDES_CHROOT}/usr/lib/ISOLINUX"
mkdir -p "${INCLUDES_CHROOT}/usr/lib/syslinux/modules/bios"

cp -f "${PROJECT_ROOT}/boot/grub/grub.cfg" "${INCLUDES_BINARY}/boot/grub/grub.cfg" || true
cp -rf "${PROJECT_ROOT}/boot/grub/"* "${INCLUDES_BINARY}/boot/grub/themes/giri/" || true
cp -f "${PROJECT_ROOT}/boot/grub/grub.cfg" "${BOOTLOADERS_GRUBEFI}/grub.cfg" || true
cp -rf "${PROJECT_ROOT}/boot/grub/"* "${BOOTLOADERS_GRUBEFI}/" || true
cp -f "${PROJECT_ROOT}/boot/isolinux/isolinux.cfg" "${INCLUDES_BINARY}/isolinux/isolinux.cfg" || true
cp -f "${PROJECT_ROOT}/boot/isolinux/isolinux.cfg" "${BOOTLOADERS_ISOLINUX}/isolinux.cfg" || true

# Copy real isolinux.bin and isohdpfx.bin into bootloaders, includes.binary, and includes.chroot
for bin_path in /usr/lib/ISOLINUX/isolinux.bin /usr/share/isolinux/isolinux.bin /usr/lib/syslinux/isolinux.bin; do
    if [ -f "${bin_path}" ]; then
        rm -f "${BOOTLOADERS_ISOLINUX}/isolinux.bin" 2>/dev/null || true
        cp -fL "${bin_path}" "${BOOTLOADERS_ISOLINUX}/isolinux.bin" 2>/dev/null || true
        rm -f "${INCLUDES_BINARY}/isolinux/isolinux.bin" 2>/dev/null || true
        cp -fL "${bin_path}" "${INCLUDES_BINARY}/isolinux/isolinux.bin" 2>/dev/null || true
        rm -f "${INCLUDES_CHROOT}/usr/lib/ISOLINUX/isolinux.bin" 2>/dev/null || true
        cp -fL "${bin_path}" "${INCLUDES_CHROOT}/usr/lib/ISOLINUX/isolinux.bin" 2>/dev/null || true
        break
    fi
done

for mbr_path in /usr/lib/ISOLINUX/isohdpfx.bin /usr/share/isolinux/isohdpfx.bin /usr/lib/syslinux/isohdpfx.bin; do
    if [ -f "${mbr_path}" ]; then
        rm -f "${BOOTLOADERS_ISOLINUX}/isohdpfx.bin" 2>/dev/null || true
        cp -fL "${mbr_path}" "${BOOTLOADERS_ISOLINUX}/isohdpfx.bin" 2>/dev/null || true
        rm -f "${INCLUDES_CHROOT}/usr/lib/ISOLINUX/isohdpfx.bin" 2>/dev/null || true
        cp -fL "${mbr_path}" "${INCLUDES_CHROOT}/usr/lib/ISOLINUX/isohdpfx.bin" 2>/dev/null || true
        break
    fi
done

# Copy real 32-bit BIOS COM32 modules into bootloaders, includes.binary, and includes.chroot
for mod in vesamenu.c32 ldlinux.c32 libcom32.c32 libutil.c32 libmenu.c32 libgpl.c32 hdt.c32 chain.c32 menu.c32; do
    copy_bios_com32_module "${mod}" "${BOOTLOADERS_COMMON}"
    copy_bios_com32_module "${mod}" "${BOOTLOADERS_ISOLINUX}"
    copy_bios_com32_module "${mod}" "${INCLUDES_BINARY}/isolinux"
    copy_bios_com32_module "${mod}" "${INCLUDES_CHROOT}/usr/lib/syslinux/modules/bios"
done

# Verify that all staged COM32 modules are genuine 32-bit BIOS modules (not 64-bit EFI)
echo "[+] Verifying staged BIOS COM32 module architectures..."
for staged_mod in "${INCLUDES_BINARY}/isolinux/"*.c32; do
    if [ -f "${staged_mod}" ]; then
        if command -v python3 >/dev/null 2>&1; then
            python3 - "${staged_mod}" << 'PY'
import sys
path = sys.argv[1]
with open(path, 'rb') as f:
    hdr = f.read(16)
    if hdr.startswith(b'\x7fELF'):
        ei_class = hdr[4]
        if ei_class == 2:
            print(f'[-] ERROR: {path} is a 64-bit ELF binary, incompatible with BIOS COM32!')
            sys.exit(1)
PY
        fi
    fi
done
echo "[+] Staged BIOS COM32 modules verified (32-bit BIOS compatible)."

# Provide fallback bootlogo cpio archive for Ubuntu live-build host tool compatibility
echo -n "" | cpio -o -H newc > "${BOOTLOADERS_ISOLINUX}/bootlogo" 2>/dev/null || touch "${BOOTLOADERS_ISOLINUX}/bootlogo" || true
cp -f "${BOOTLOADERS_ISOLINUX}/bootlogo" "${INCLUDES_BINARY}/isolinux/bootlogo" 2>/dev/null || true

# Stage isohybrid utility directly into chroot overlays
if command -v isohybrid >/dev/null 2>&1; then
    mkdir -p "${INCLUDES_CHROOT}/usr/bin"
    cp -fL "$(command -v isohybrid)" "${INCLUDES_CHROOT}/usr/bin/isohybrid"
    chmod +x "${INCLUDES_CHROOT}/usr/bin/isohybrid"
fi

# 5. Execute Live-Build Process
echo "[+] Initializing live-build configuration..."
cd "${LIVE_BUILD_DIR}"
lb clean
lb config
echo "[+] Starting Debian base debootstrap and chroot assembly (this may take 15-30 minutes)..."
lb build

# 5b. Inject genuine UEFI x86_64 EFI System Partition (BOOTX64.EFI + boot/grub/efi.img)
# Ubuntu 24.04 ships live-build 3.0~a57 which is BIOS-only (--bootloader syslinux).
# Build a real standalone GRUB EFI binary and FAT ESP image, then remaster as a
# true hybrid BIOS + UEFI ISO9660/GPT image when grub-mkstandalone, mkfs.vfat, mtools & xorriso exist.
if command -v grub-mkstandalone >/dev/null 2>&1 && command -v mkfs.vfat >/dev/null 2>&1 && command -v mmd >/dev/null 2>&1 && command -v mcopy >/dev/null 2>&1 && command -v xorriso >/dev/null 2>&1 && [ -d "${LIVE_BUILD_DIR}/binary/live" ]; then
    echo "[+] Building genuine UEFI x86_64 EFI System Partition (BOOTX64.EFI + efi.img)..."
    UEFI_WORK="$(mktemp -d)"
    trap 'rm -rf "${UEFI_WORK}"' EXIT

    # Do NOT overwrite $prefix: grub-mkstandalone embeds all x86_64-efi/*.mod inside
    # (memdisk)/boot/grub/x86_64-efi/. Overwriting prefix to ($root)/boot/grub caused
    # "error: file '/boot/grub/x86_64-efi/configfile.mod' not found." and dropped UEFI to grub>.
    cat << 'EOF' > "${UEFI_WORK}/grub-early.cfg"
if search --no-floppy --set=root --file /live/vmlinuz; then
    configfile ($root)/boot/grub/grub.cfg
elif search --no-floppy --set=root --file /boot/grub/grub.cfg; then
    configfile ($root)/boot/grub/grub.cfg
fi
EOF

    mkdir -p "${LIVE_BUILD_DIR}/binary/EFI/BOOT" "${LIVE_BUILD_DIR}/binary/boot/grub"
    grub-mkstandalone \
        --format=x86_64-efi \
        --output="${LIVE_BUILD_DIR}/binary/EFI/BOOT/BOOTX64.EFI" \
        --locales="" \
        --fonts="" \
        "boot/grub/grub.cfg=${UEFI_WORK}/grub-early.cfg"

    rm -f "${LIVE_BUILD_DIR}/binary/boot/grub/efi.img"
    truncate -s 8M "${LIVE_BUILD_DIR}/binary/boot/grub/efi.img"
    mkfs.vfat -n "GIRI_EFI" "${LIVE_BUILD_DIR}/binary/boot/grub/efi.img"
    mmd -i "${LIVE_BUILD_DIR}/binary/boot/grub/efi.img" ::/EFI ::/EFI/BOOT
    mcopy -i "${LIVE_BUILD_DIR}/binary/boot/grub/efi.img" \
        "${LIVE_BUILD_DIR}/binary/EFI/BOOT/BOOTX64.EFI" ::/EFI/BOOT/BOOTX64.EFI

    # Ensure grub.cfg and theme assets are present in final binary tree
    cp -f "${PROJECT_ROOT}/boot/grub/grub.cfg" "${LIVE_BUILD_DIR}/binary/boot/grub/grub.cfg" || true
    mkdir -p "${LIVE_BUILD_DIR}/binary/boot/grub/themes/giri"
    cp -rf "${PROJECT_ROOT}/boot/grub/"* "${LIVE_BUILD_DIR}/binary/boot/grub/themes/giri/" || true

    ISOHDPFX="/usr/lib/ISOLINUX/isohdpfx.bin"
    if [ ! -f "${ISOHDPFX}" ]; then
        ISOHDPFX="${BOOTLOADERS_ISOLINUX}/isohdpfx.bin"
    fi

    HYBRID_ISO="${LIVE_BUILD_DIR}/giri-hybrid-uefi.iso"
    rm -f "${HYBRID_ISO}"
    echo "[+] Remastering hybrid BIOS + UEFI ISO via xorriso..."
    xorriso -as mkisofs \
        -iso-level 3 \
        -full-iso9660-filenames \
        -volid "GIRI_OS_01_GENESIS" \
        -isohybrid-mbr "${ISOHDPFX}" \
        -eltorito-boot isolinux/isolinux.bin \
        -eltorito-catalog isolinux/boot.cat \
        -no-emul-boot \
        -boot-load-size 4 \
        -boot-info-table \
        -eltorito-alt-boot \
        -e boot/grub/efi.img \
        -no-emul-boot \
        -isohybrid-gpt-basdat \
        -output "${HYBRID_ISO}" \
        "${LIVE_BUILD_DIR}/binary"

    rm -rf "${UEFI_WORK}"
    trap - EXIT
    if [ -s "${HYBRID_ISO}" ]; then
        ISO_OUTPUT="${HYBRID_ISO}"
    fi
fi

# 6. Archive and Checksum Resulting ISO
ISO_OUTPUT="${ISO_OUTPUT:-$(ls -t "${LIVE_BUILD_DIR}"/*.iso 2>/dev/null | head -n 1 || true)}"
if [[ -z "${ISO_OUTPUT}" || ! -f "${ISO_OUTPUT}" ]]; then
    echo "[-] Error: Build completed without generating an ISO file."
    echo "    Please inspect build logs for chroot compilation errors."
    exit 1
fi

mkdir -p "${RELEASES_DIR}"
ISO_FILENAME="${ISO_FILENAME:-giri-os-0.1.0-beta.1-amd64.iso}"
TARGET_ISO="${RELEASES_DIR}/${ISO_FILENAME}"
mv -f "${ISO_OUTPUT}" "${TARGET_ISO}"

echo "[+] Computing SHA-256 checksum..."
cd "${RELEASES_DIR}"
sha256sum "${ISO_FILENAME}" > "SHA256SUMS.txt"
cp -f "SHA256SUMS.txt" "SHA256SUMS"

ISO_SIZE_BYTES=$(stat -c%s "${TARGET_ISO}")
ISO_SIZE_MB=$((ISO_SIZE_BYTES / 1024 / 1024))

echo "======================================================================"
echo "[+] BUILD SUCCESSFUL!"
echo "    ISO Artifact: ${TARGET_ISO}"
echo "    Size:         ${ISO_SIZE_MB} MB (${ISO_SIZE_BYTES} bytes)"
echo "    Checksum:     $(cat SHA256SUMS.txt)"
echo "    To test:      ./scripts/test-qemu.sh"
echo "======================================================================"

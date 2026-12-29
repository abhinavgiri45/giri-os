# Giri OS 0.1 — Security Threat Model & Live SBOM Summary (M1.11)

**Date:** 2026-12-29  
**Target Platform:** Debian 12 Bookworm AMD64 (`12.15`, kernel `6.1.195-1`)  
**Repository:** `https://github.com/abhinavgiri45/giri-os`  
**Live Package Inventory:** [`debian12-sbom.tsv`](file:///F:/GiriOS-M1.5-VM/Evidence/M1.10-Closure/debian12-sbom.tsv) (`1,363` installed Debian packages captured from `GiriOS-M110-Migration-Clone`)  
**License File:** `LICENSE` (`5,088 B`, Giri OS source repository)

---

## 1. Threat Model (16 Required Areas)

| # | Area | Assets | Trust Boundary / Attack Surface | Key Threats | Mitigations Implemented | Residual Risk / Status |
|---|---|---|---|---|---|---|
| 1 | Boot & Installer | ESP, `/boot`, GPT/MBR, root filesystem | Live ISO / Calamares root exec | Unintended disk overwrite, autologin, live `NOPASSWD` sudo leak | `doAutologin: false`, `disable-cancel-during-exec: true`, `efiBootloaderId: "giri"`, strips `/etc/sudoers.d/{live,giri-live}`, `visudo -c` verified, `CalamaresConfigValidator` | Live fresh Calamares ISO UI walkthrough awaits authorized ISO build |
| 2 | Login, Greeter & Lock Screen | User credentials, session unlock | LightDM PAM bridge, `giri-greeter-native`, `giri-lock` | Locker binary hijacking, credential lingering in memory | Removed `GIRI_LOCKER_BIN`, pinned `PATH`, non-symlink `/usr/bin/i3lock`, `explicit_bzero` on password buffer | Multi-monitor/suspend-resume lock testing on physical hardware pending |
| 3 | User Sessions & Multi-User Isolation | `/home/*`, XDG runtime, session logs | `giri-session`, `giri-account-switcher` | Symlink log hijack, cross-user file access | `umask 077`, `0700` log dir, symlink refusal, `0600` atomic config writes | X11 does not isolate windows within the same user session |
| 4 | Desktop & Window Management | Openbox, Picom, Topbar, Dock, Launcher | X11 root window, EWMH IPC | Compositor crash, input spoofing (X11 inherent) | Safe fallback GLX→XRender, native C++20 shell components | X11 inherent non-isolation (Wayland deferred) |
| 5 | Native Applications | User documents, configs | Qt6 apps (`giri-*-native`) | Memory corruption, compiler hardening gaps | `-Wall -Wextra -Werror`, ASan/UBSan clean, Full RELRO, NX, PIE, `-fstack-protector-strong` (`__stack_chk_fail` verified on 5 binaries) | Physical Intel HD 2000 GPU driver validation pending |
| 6 | File Manager & Trash | User files, Trash | `FileOpsModel.cpp` | Symlink following, TOCTOU, path traversal, root delete | `O_DIRECTORY\|O_NOFOLLOW`, `openat(O_CREAT\|O_EXCL\|O_NOFOLLOW\|O_CLOEXEC)`, `RENAME_NOREPLACE`, root norm guard, `emptyTrash()` fail-closed fix | `fdopendir`/`unlinkat` full traversal refactor remains minor hardening |
| 7 | Giri Store | Third-party apps, user system | `giri-store-native`, `giri-pkg-helper`, Flatpak | Malicious package ID, flag injection, lock race | Strict Debian/Flatpak ID allowlists, `auth_admin` + `allow_gui=false`, shared user lock (no `/tmp` fallback), sandboxed `bwrap` Flatpak | Flathub remote trust relies on upstream Flatpak signatures |
| 8 | Giri Updater | OS packages, kernel, APT state | `giri-update-native`, `giri-update-helper` | Unauthenticated APT, flag injection, lock races | Fixed action allowlist, `areAptArgsSafe()`, exact mirror check, `flock /run/lock/giri-update.lock`, `auth_admin` + `allow_gui=false`, `/etc/giri-update/paused` | Live production R2 account blocked by age/card rules |
| 9 | Major Migration & Rollback | Full OS root, `/boot`, `/home`, account DBs | `giri-migrate-helper`, `giri-upgrade-recovery.service` | Mid-upgrade failure, Btrfs false claim, 3rd-party repo breakage, rollback timeout | `TimeoutStartSec=0`, staged `boot/` restore, standard GNU `tar` extract, deb822 `.sources` + `.list` backup & disable, honest Btrfs fail-closed, SHA-256 `recovery-state.json`, `/home` & account DB exclusion | Live Test A retry & Test B full Debian 12→13 migration running/pending |
| 10 | Polkit & Privileged Helpers | Root execution boundary | `com.girios.{updater,store}.policy` | Blanket root, GUI agent spoof, argv injection | Zero root GUIs, `auth_admin` (no `_keep`), `allow_gui=false`, verified GUI Cancel/Wrong-Auth `RC=126`, CLI non-root `RC=77` | Continuous audit on new helpers |
| 11 | IPC & D-Bus | System/session D-Bus | `girisys_dbus.c`, Polkit, AccountsService | Malformed message injection | Strictly scoped method calls, non-privileged defaults | Fuzzing deferred post-Beta |
| 12 | Network & Bluetooth | Network credentials, radios | NetworkManager / `girisys` | Unencrypted links, unsafe shell calls | Removed 4 `shell=True` calls in `hardware/giri-hw/detector.py` (`SEC-015`) | Physical Wi-Fi/BT hardware untested |
| 13 | Screen Sharing & Recording | Display pixels, audio | X11 + `giri-control-native` | Silent capture under X11 | Honest X11 limitation notice verified in Control Center Privacy tab (`SEC-009`) | Portal/PipeWire isolation requires Wayland (post-0.1) |
| 14 | Package Repos & Signing | APT keyring, R2 manifests | `R2UpdateBackend.{hpp,cpp}`, `giri-r2-publish.sh` | MITM, downgrade, `trusted=yes`, key leak | HTTPS-only production, rejects `trusted=yes` / `Trusted: yes` / `allow-unauthenticated`, `gpgv 2.2.40` detached verification, `0600` `.env`, `curl -K` temp config (zero argv secrets), secret redaction | Production offline GPG release signing key not yet provisioned |
| 15 | Recovery Services & Bootloader | GRUB2, initramfs, `/boot` | `boot/grub/`, `giri-upgrade-recovery.service` | Unbootable kernel, empty `/boot` mid-rollback | Staged `boot/` restore first, `TimeoutStartSec=0`, GRUB logo/spacing verified visually | Rescue/live-media manual recovery required for `RECOVERY_REQUIRED` |
| 16 | Supply Chain & CI | Source repo, workflows, binaries | `.github/workflows/*.yml`, `debian/control` | Compromised GitHub Action, leaked secrets | All 11 `uses:` pinned to `v4` SHAs, `permissions: contents: read`, Git history secret scan (`HIST_SCAN_RC=0`), binary evidence secret scan (`100` files, `0` hits) | External CVE feed scanner (`trivy`/`grype`) not run offline |

---

## 2. Core Live Debian 12.15 SBOM Snapshot (`1,363` Packages)

Full machine-readable inventory saved at `F:\GiriOS-M1.5-VM\Evidence\M1.10-Closure\debian12-sbom.tsv`. Key security-sensitive packages:

| Package | Installed Version | Arch | Primary Role |
|---|---|---|---|
| `linux-image-amd64` | `6.1.195-1` | `amd64` | Kernel |
| `systemd` | `252.39-1~deb12u2` | `amd64` | Init / service / recovery controller |
| `libssl3` | `3.0.22-1~deb12u2` | `amd64` | TLS / OpenSSL runtime |
| `curl` | `7.88.1-10+deb12u15` | `amd64` | HTTPS transport for R2 / HTTP backend |
| `gpgv` | `2.2.40-1.1+deb12u2` | `amd64` | Detached release signature verification |
| `apt` / `dpkg` | `2.6.2` / `1.21.23` | `amd64` | Package management |
| `polkitd` / `pkexec` | `122-3` | `amd64` | Privilege authorization boundary |
| `sudo` | `1.9.13p3-1+deb12u4` | `amd64` | Admin escalation (no live `NOPASSWD` post-install) |
| `openssh-server` | `1:9.2p1-2+deb12u10` | `amd64` | Disabled by default on desktop images |
| `flatpak` | `1.16.6-1~deb12u1` | `amd64` | Sandboxed Store apps (`bwrap`) |
| `brave-browser` | `1.101.68` | `amd64` | Official browser (third-party deb822 repo) |
| `calamares` | `3.2.61-1+b1` | `amd64` | OS installer (live ISO only) |
| `lightdm` / `i3lock` | `1.26.0-8+deb12u1` / `2.14.1-1` | `amd64` | Display manager / screen locker |
| `openbox` / `picom` | `3.6.1-10` / `9.1-1` | `amd64` | Window manager / compositor |
| `xserver-xorg-core` | `2:21.1.7-3+deb12u13` | `amd64` | X11 display server |
| `libqt6core6` | `6.4.2+dfsg-10` | `amd64` | Qt6 runtime for native apps |

## 3. CMake Native Dependencies & Licenses

Direct `CMakeLists.txt` build dependencies (all packaged in Debian 12 `main`, DFSG-free):
- `Qt6` (`Core`, `Gui`, `Widgets`, `Svg`, `Network`) — LGPL-3.0 / GPL-3.0
- `liblightdm-gobject-1`, `glib-2.0`, `gobject-2.0` — LGPL-2.1+ / LGPL-3.0
- `libsystemd` — LGPL-2.1+
- `libpulse` — LGPL-2.1+
- `libx11`, `libxext`, `libxrandr`, `libxcb` — MIT/X11
- `libvulkan-dev` (headers/loader) — Apache-2.0 / MIT
- `libfmt-dev` — MIT
- `GTest` (tests only) — BSD-3-Clause
- `brave-browser` (installed from Brave official signed repo in image, MPL-2.0)

## 4. Workflow Supply-Chain Pinning Verification

All 11 `uses:` references across all 3 workflows are SHA-pinned to `v4` with explicit `permissions:`:
- `actions/checkout@11d5960a326750d5838078e36cf38b85af677262 # v4`
- `actions/upload-artifact@ea165f8d65b6e75b540449e92b4886f43607fa02 # v4`
- `actions/download-artifact@d3f86a106a0bac45b974a628896c90dbdf5c8093 # v4`

## 5. Known Vulnerability & Residual-Risk Disclosure

- **Cannot claim zero vulnerabilities:** No offline CVE scanner (e.g., `trivy`/`grype`) was executed against the 1,363 packages. Prior Debian 12 `Debian-Security` updates were applied (e.g., `ntfs-3g 1:2022.10.3-1+deb12u5`).
- **Residual Risks:** X11 lacks strict per-app screen/input isolation; production offline GPG release signing key rotation/revocation infrastructure awaits guardian-approved release hosting; `legacy` Tkinter `control_center.py` remains on disk (`SEC-010` fixed to stop fake UFW claim); `emptyTrash()` `fdopendir`/`unlinkat` hardening remains a minor Low item; physical Intel HD 2000 & Secure Boot remain untested.

# Giri OS

<div align="center">

```text
   ██████╗ ██╗██████╗ ██╗     ██████╗ ███████╗
  ██╔════╝ ██║██╔══██╗██║    ██╔═══██╗██╔════╝
  ██║  ███╗██║██████╔╝██║    ██║   ██║███████╗
  ██║   ██║██║██╔══██╗██║    ██║   ██║╚════██║
  ╚██████╔╝██║██║  ██║██║    ╚██████╔╝███████║
   ╚═════╝ ╚═╝╚═╝  ╚═╝╚═╝     ╚═════╝ ╚══════╝
```

### **A new way to experience computing.**

*An independent, open-source Debian-based desktop operating system focused on native C17/C++20 system components, clean glassmorphic UI, and enduring support for everyday hardware.*

---

**Founder & Lead Architect:** Abhinav Giri  
**Canonical Branch:** `main`  
**Base Distribution:** Debian GNU/Linux 12 (Bookworm) AMD64, with VM-validated in-place upgrade path to Debian 13.8 (Trixie)  
**Primary Languages:** C17, C++20, Qt6 (with POSIX shell for narrow system integration; Python restricted to tooling/tests/legacy components)  
**License:** GNU General Public License v3.0 (GPL-3.0-or-later) & CC-BY-4.0 (Assets & Docs)  
**Website:** https://giri-os.pages.dev  
**Release Status:** **Pre-release / Private Beta Preparation** — **not** production/GA-ready (see [GIRI_OS_BETA_READINESS_REPORT.md](GIRI_OS_BETA_READINESS_REPORT.md))

</div>

---

## Architecture & Key Components

Giri OS is built directly on Debian 12 Bookworm AMD64 using native C17/C++20 libraries and Qt6 applications:

- **Core native libraries (`native/c/`, `native/cpp/giri-shell-core`, `native/cpp/giri-glass`):** `giriaccounts`, `girihw`, `girisys`, `giri-glass` (GiriGlassKit), and shared shell/updater/store/migration models.
- **Desktop shell & session (`native/cpp/`):** `giri-space-native` (Topbar, Dock, Launcher, Quick Settings), `giri-greeter-native` (LightDM), `giri-lock` (pinned `/usr/bin/i3lock`), `giri-account-switcher`, `giri-nightlight-native`, `giri-osk-native`, `giri-search-native`.
- **Native system applications:** `giri-control-native` (Settings / Control Center), `giri-files-native` (File Manager), `giri-store-native` (Flatpak/Flathub app management, separated from OS updates), `giri-update-native` (OS updates, migration & rollback UI), `giri-firstboot-native`, `giri-hello-native`, `giri-welcome-native`, `giri-recovery-native`.
- **Boot & installer:** Branded GRUB2 theme (`boot/grub/`), Plymouth boot splash (`boot/plymouth/giri-genesis/`), Calamares installer configuration (`installer/calamares/`), Debian `live-build` pipeline (`build/live-build/`), and Debian packaging (`debian/`).
- **Update & migration helpers (`system/bin/`, `system/polkit/`, `system/systemd/`):** `giri-update-helper`, `giri-migrate-helper`, `giri-update-migrate`, `giri-update-rollback`, `giri-pkg-helper`, `giri-upgrade-recovery.service`, Polkit `auth_admin` policies (`allow_gui=false`), and replaceable `IUpdateStorageBackend` (with `CloudflareR2StorageBackend` mock-tested and disabled by default on clients).

---

## Repository Structure

```text
giri-os/
├── .github/workflows/   # SHA-pinned CI: native-build-test, build-iso, codeql, dependency-review, publish-r2-updates
├── boot/                # GRUB2 theme, isolinux fallback, Plymouth theme (giri-genesis)
├── branding/            # Logos, icons, and official wallpaper collection (wallpaper_001..007)
├── build/               # Debian live-build recipe and hooks
├── debian/              # Debian packaging specs (giri-os-native)
├── desktop/             # Session scripts, desktop entries, legacy/transitional helpers
├── docs/                # Architecture, threat model/SBOM, security baseline, release signing, hosting/ISO plan
├── hardware/            # Hardware detection utilities
├── installer/           # Calamares installer branding, modules, and cleanup hooks
├── native/              # C17 libraries, C++20/Qt6 desktop & apps, CMake, GTest/CTest suites
├── scripts/             # ISO build and local developer/QEMU helpers
├── system/              # Privileged helpers, Polkit policies, systemd units, os-release, skel configs
├── tests/               # Automated integration and desktop validation suites
├── tools/               # Release publishing script (giri-r2-publish.sh; requires jq on publisher host)
└── *_REPORT.md          # Historical and current engineering & validation reports
```

---

## Building & Testing

### Native C17/C++20 Build & CTest (Debian 12 Bookworm / Debian 13 Trixie)

```sh
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
  build-essential gcc g++ cmake ninja-build pkg-config \
  libfmt-dev qt6-base-dev qt6-svg-dev libgtest-dev \
  libsystemd-dev libpulse-dev libx11-dev libxrandr-dev libxcb1-dev \
  libvulkan-dev libgl1-mesa-dri liblightdm-gobject-dev libglib2.0-dev \
  curl shellcheck cppcheck jq

cmake -S . -B build-native -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_INSTALL_PREFIX=/usr \
  -DGIRI_REQUIRE_GLASS=ON \
  -DGIRI_REQUIRE_TESTS=ON \
  -DGIRI_WARNINGS_AS_ERRORS=ON
cmake --build build-native --parallel
ctest --test-dir build-native --output-on-failure
```

### ISO Build (Debian/Ubuntu Build Host or GitHub Actions `build-iso.yml`)

```sh
sudo ./scripts/build-iso.sh
```

> Fresh ISO builds require substantial free disk space and are executed via `workflow_dispatch` on `.github/workflows/build-iso.yml` rather than automatically on `main` pushes. See [docs/GIRI_OS_HOSTING_AND_ISO_BUILD_PLAN.md](docs/GIRI_OS_HOSTING_AND_ISO_BUILD_PLAN.md).

---

## Upgrade Paths, Recovery & Rollback

- **Supported upgrade path (VM-validated):** Debian 12.15 (Bookworm) → Debian 13.8 (Trixie) in-place via `giri-update-migrate` / `giri-migrate-helper`, with automatic backup and disabling of third-party `.list` and deb822 `.sources` repositories, staged `/boot` handling, UEFI/BIOS GRUB reinstall (`reinstall_bootloader()`), and `/etc/os-release` identity preservation (`preserve_giri_os_release()`).
  - *Qualification:* The `reinstall_bootloader()` and `preserve_giri_os_release()` fixes were added after the first live Debian 12.15 → 13.8 migration test exposed stale GRUB 2.06 and `base-files` overwriting `/etc/os-release`. GRUB 2.12 reinstall was verified live on Debian 13 and syntax checks passed; the full 83-minute APT upgrade was not repeated from scratch after those final edits.
- **Automatic failure rollback (`ext4` only):** Triggered on boot via `giri-upgrade-recovery.service` (`TimeoutStartSec=0`) when a migration marker enters a failure state, restoring the pre-upgrade OS archive while preserving `/home`, `/root`, and account databases.
- **Unsupported:** **Btrfs** automatic OS rollback is **unsupported** and fails closed (`btrfs-unsupported`, exit code `70`).
- **Emergency update pause:** Create `/etc/giri-update/paused` to halt update/migration operations safely (exit code `75`).
- See [docs/GIRI_UPDATER_ARCHITECTURE.md](docs/GIRI_UPDATER_ARCHITECTURE.md).

---

## Security, Release Signing & Privacy Status

- **Security policy:** [SECURITY.md](SECURITY.md) · **Baseline checklist:** [docs/SECURITY_BASELINE.md](docs/SECURITY_BASELINE.md) · **Threat model & SBOM:** [docs/GIRI_OS_SBOM_AND_THREAT_MODEL.md](docs/GIRI_OS_SBOM_AND_THREAT_MODEL.md).
- **Offline release signing:** **Not yet provisioned.** Production GPG master/signing keys must remain strictly offline — never in Git, CI, VMs, or ISOs. Detached verification via `gpgv` is tested with disposable keys only. See [docs/GIRI_OS_RELEASE_SIGNING_AND_WORKFLOW.md](docs/GIRI_OS_RELEASE_SIGNING_AND_WORKFLOW.md).
- **Artifact hosting:** Cloudflare R2 backend (`CloudflareR2StorageBackend`) is **mock-tested only** and inactive on clients (live R2 blocked by 18+ account and payment-method requirements). See [docs/GIRI_OS_HOSTING_AND_ISO_BUILD_PLAN.md](docs/GIRI_OS_HOSTING_AND_ISO_BUILD_PLAN.md).
- **X11 limitation:** Applications inside a single X11 user session do not have Wayland-style screen/input capture isolation. Wayland isolation is deferred.
- **Accessibility & locales:** Keyboard navigation and 23-locale metadata exist; the 22 non-English translations are currently marked `community-unreviewed`.

---

## Hardware Compatibility Status

| Target / Subsystem | Current Evidence Level |
| :--- | :--- |
| Debian 12 / Debian 13 X11 VMs (VirtualBox VMSVGA, `llvmpipe`) | **VM-VALIDATED** (software rendering; historical M1.8 ISO for BIOS/UEFI installs) |
| Fresh ISO built from canonical `main` | **NOT YET BUILT / PENDING APPROVAL** |
| Intel Core i5-2400 · 8 GB DDR3 · Intel HD 2000 (`8086:0102`) | **NOT TESTED** (physical hardware validation deferred) |
| Physical Wi-Fi, Bluetooth, audio, webcam, printer, scanner, NVIDIA, UEFI Secure Boot | **NOT TESTED** |

Do not describe Giri OS as universally hardware-compatible until physical hardware testing passes.

---

## Milestone History (Canonical `main`)

- `a4ac300` — Giri OS 0.1 Genesis foundation
- `e139d62` — Official wallpapers & theme switching
- `ac5d5b3` — Native Phase 2 system foundations
- `589be6a` — Published default branch README tagline (merged cleanly into `main`)
- `5e5852a` → `702c6b4` — M1.2 validation, M1.2-II desktop completion & polish, M1.7 multi-user RC, M1.8 release closure
- `d81a583` — Selective security hardening from `security/open-source-hardening` (`128ae90`), SHA-pinned workflows
- `e440fae` — Integrated M1.9, M1.10, R2 backend, Debian 12→13 migration/rollback, and M1.11 security fixes
- `9de024a` — Architecture, threat model, SBOM references, and milestone reports

> **Note:** Experimental/separate-project branch `feature/giri-orbit-design` (`f82b4bf`) is permanently excluded from Giri OS.

---

## License & Attribution

- **Giri OS Core & Components:** [GNU General Public License v3.0](LICENSE) (GPL-3.0-or-later).
- **Branding, Artwork & Documentation:** [Creative Commons Attribution 4.0 International](https://creativecommons.org/licenses/by/4.0/).
- *Debian, Linux, Flatpak, Flathub, and other trademarks belong to their respective owners. Giri OS is an independent distribution built on Debian.*

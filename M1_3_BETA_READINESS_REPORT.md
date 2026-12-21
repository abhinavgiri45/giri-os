# GIRI OS M1.3 — BETA READINESS, NATIVE MIGRATION, BOOT & SECURITY REPORT

**Date:** 2026-12-21  
**Worktree:** `F:\giri-os-m1-2-ii-polish`  
**Branch:** `feat/m1-2-ii-desktop-polish`  
**Base Commit (`HEAD`):** `77028f3c731fd67cef659a9eb2162fb3ba710a22` *(all changes uncommitted & unpushed)*  
**Target Platform:** Debian 12 Bookworm AMD64 (`x86_64`) • Intel Core i5-2400 • 8 GB DDR3 • Intel HD Graphics 2000  
**Host Environment:** Windows (no `cmake`, `gcc`/`g++`, `clang`, `cl`, `qmake6`, `docker`, `qemu-system-x86_64`, or installed WSL distro)

---

## 1. Implementation Summary (Real Defects Fixed + Native Subsystems Added)

### A. Critical Boot, UEFI, ISO & Installed-System Security Fixes
- **Calamares Installed-System Security Cleanup** ([shellprocess-giri-cleanup.conf](file:///F:/giri-os-m1-2-ii-polish/installer/calamares/modules/shellprocess-giri-cleanup.conf), [settings.conf](file:///F:/giri-os-m1-2-ii-polish/installer/calamares/settings.conf)):
  - Previously, every installed system inherited `/etc/sudoers.d/giri-live` (`NOPASSWD: ALL`), `autologin-user=giri` / `autologin-user-timeout=0`, and the default `giri` account (`giri:giri`).
  - Added `shellprocess@giri-cleanup` before `umount` to remove `/etc/sudoers.d/giri-live`, strip `autologin-user=` / `autologin-user-timeout=` from `/etc/lightdm/lightdm.conf.d/01-giri-defaults.conf`, clear `/var/lib/giri/first-boot-done`, remove temporary `giri`/`user` accounts **only when another real UID ≥ 1000 user exists**, and run `ldconfig`.
- **Bootloader Cmdline Fixes** ([grub.cfg](file:///F:/giri-os-m1-2-ii-polish/boot/grub/grub.cfg), [isolinux.cfg](file:///F:/giri-os-m1-2-ii-polish/boot/isolinux/isolinux.cfg)): Removed invalid `autologin` from `user-default-groups=...`.
- **Debian Security Archive Enabled** ([auto/config](file:///F:/giri-os-m1-2-ii-polish/build/live-build/auto/config)): Switched `--security false` → `--security true`.
- **False-PASS Boot Test Removed** ([test-iso-boot.py](file:///F:/giri-os-m1-2-ii-polish/scripts/test-iso-boot.py)): Now strictly fails on missing `/live/vmlinuz`, `/live/initrd.img`, `/live/filesystem.squashfs`, or `EFI/BOOT/BOOTX64.EFI`; tests **both BIOS and UEFI (OVMF)**; reports `PARTIAL` (never `PASS`) when QEMU stays alive with a 0-byte serial log.
- **Debian 12 ABI-Matched Native ISO Packaging** ([build-iso.yml](file:///F:/giri-os-m1-2-ii-polish/.github/workflows/build-iso.yml), [build-iso.sh](file:///F:/giri-os-m1-2-ii-polish/scripts/build-iso.sh), [giri-desktop.list.chroot](file:///F:/giri-os-m1-2-ii-polish/build/live-build/config/package-lists/giri-desktop.list.chroot), [98-verify-giri-session.hook.chroot](file:///F:/giri-os-m1-2-ii-polish/build/live-build/config/hooks/live/98-verify-giri-session.hook.chroot)):
  - Added a `debian:bookworm` `build-native-debian12` job in `build-iso.yml` to compile & test native targets against Debian 12 `glibc`/`Qt6` ABI and pass `build-native-stage` into the ISO build job via `GIRI_NATIVE_STAGE_DIR`.
  - Enforced mandatory `EFI/BOOT/BOOTX64.EFI` and `/boot/grub/grub.cfg` checks in `build-iso.yml`.
  - Added missing Qt6/native runtime packages (`libqt6core6`, `libqt6gui6`, `libqt6widgets6`, `libqt6svg6`, `qt6-qpa-plugins`, `libx11-6`, `libxext6`, `libxrandr2`, `libxcb1`, `libpulse0`, `libsystemd0`, `libgl1`, `libvulkan1`) to `giri-desktop.list.chroot`.
  - Staged Calamares branding PNGs and `/usr/share/pixmaps/giri-os-logo.png` in `build-iso.sh`, and added `ldconfig` in `98-verify-giri-session.hook.chroot`.
- **CI Hardening** ([native-build-test.yml](file:///F:/giri-os-m1-2-ii-polish/.github/workflows/native-build-test.yml)):
  - Added `cmake --install` manifest listing, `ldd` missing-shared-library audit, and a `Debug` build verification alongside `RelWithDebInfo`.
  - Extended ASan/UBSan non-PIE `readelf` checks to cover `giri_test_giriaccounts`, `giri_test_girishell_core`, and `giri_test_giri_m1_3`.
  - Extended headless `QT_QPA_PLATFORM=offscreen --verify` loop to cover all 10 native Qt6 executables.

### B. New Native C++20 Subsystems Implemented in M1.3
- **Pure C++20 Core Models** (`native/cpp/giri-shell-core/` — `_POSIX_C_SOURCE=200809L _DEFAULT_SOURCE` added for strict `-std=c++20`):
  - `FirstBootModel.hpp/.cpp`: 11-step setup flow, live-session safety, duplicate-account skip when installer already provisioned a non-live user, input validation, versioned atomic `0600` JSON persistence.
  - `UpdateClient.hpp/.cpp`: `/etc/os-release` parser, APT `sources.list`/`sources.list.d` auditor, GPG keyring auditor, POSIX `statvfs` disk-space check (2 GiB min), reboot-required detection, `flock` concurrency lock, atomic `history.json`, signature-bypass argument blocker (`--allow-unauthenticated`, `AllowInsecureRepositories`, `trusted=yes`, etc.).
  - `QuickSearchModel.hpp/.cpp`: Recursive-descent `SafeCalculator` (zero `eval()`, bounded depth/exponent), `builtinActions()`, unified search ranking.
  - `NightLightModel.hpp/.cpp`: Circadian presets (`day`/`sunset`/`warm`/`bedtime`), gamma validator, atomic `0600` JSON persistence.
- **Six New Native C++20 / Qt6 Executables** (all wired in root `CMakeLists.txt` and `native-build-test.yml`):
  - `giri-firstboot-native` (`native/cpp/giri-firstboot-native/`) — glass-inspired 11-step setup wizard using `giri_accounts_discover(nullptr, &list)` to skip duplicate account creation when installed.
  - `giri-welcome-native` (`native/cpp/giri-welcome-native/`) — multilingual welcome sequence (`WELCOME`, `नमस्ते`, `BONJOUR`, `HOLA`, `HALLO`, `வணக்கம்`) handing off cleanly to `giri-firstboot-native` when setup is incomplete.
  - `giri-update-native` (`native/cpp/giri-update-native/`) — async `QProcess` `apt-get -s upgrade` dry-run UI separated from backend lock & safety checks.
  - `giri-search-native` (`native/cpp/giri-search-native/`) — floating HUD command runner combining `SafeCalculator`, `giri::shell::discoverApplications()`, and system actions with keyboard navigation.
  - `giri-recovery-native` (`native/cpp/giri-recovery-native/`) — diagnostic rescue dialog tailing `session.log` with terminal, Safe Graphics retry, and logout actions.
  - `giri-nightlight-native` (`native/cpp/giri-nightlight-native/`) — CLI + Qt6 gamma governor invoking `xrandr` via argv only (zero shell).
- **New GoogleTest Suite:** `native/tests/test_giri_m1_3.cpp` covering `FirstBootModel`, `UpdateClient`, `UpdateOperationLock`, `SafeCalculator`, `QuickSearchModel`, and `NightLightModel`.

---

## 2. Native Migration Inventory & Codebase Metrics

Measured via PowerShell `(Get-Content).Count` (physical lines, excluding `.git`, `__pycache__`, `build-ci`, `releases`):

| Metric | Base `77028f3` | After M1.3 | Delta |
|---|---:|---:|---:|
| **C17 / C Headers** | 9 files / 2,762 lines | 12 files / 3,670 lines | +3 files / +908 lines (+32.9%) |
| **C++20 / C++ Headers** | 14 files / 3,097 lines | **44 files / 9,461 lines** | +30 files / +6,364 lines (+205.5%) |
| **Total Native C17 + C++20** | **23 files / 5,859 lines** | **56 files / 13,131 lines** | **+33 files / +7,272 lines (+124.1%)** |
| **CMake** | 5 files / 318 lines (`native/`) | 18 files / 741 lines (repo-wide) | +13 files / +423 lines |
| **Python** (all categories) | — | 31 files / 16,748 lines | Transitional fallbacks retained pending CI |

- **Native Counterparts Implemented, Awaiting Debian 12 CI (15 runtime modules):** `giri_space.py`, `control_center.py`, `giri_ui_tokens.py`, `giri_lock_ui.py`, `system_status.py`, `giri_prefs.py`, `x11_windows.py`, `giri_accounts.py`, `giri_account_switcher.py`, `first_boot_wizard.py`, `giri_welcome.py`, `updater/giri-update/client.py`, `quick_search.py`, `giri_recovery.py`, `giri_nightlight.py` (plus `libgirihw` superseding `hardware/giri-hw/detector.py`).
- **Remaining Non-Beta-Blocking Runtime Migrations (`NOT STARTED`, 3 files):**
  - `compatibility/giri-bridge/analyzer.py` (327 lines)
  - `compatibility/giri-bridge/runner.py` (288 lines)
  - `gaming/giri-gaming/governor.py` (323 lines)
  - `desktop/giri-space/shortcuts/giri_snip.py` (241 lines) — *(4 files total if counting `giri_snip.py`)*
- **Sanctioned Build/Asset/Test Python (11 files):** Asset generators, `patch-live-build.py`, `test-iso-boot.py`, and 4 `tests/test_*.py` suites.

---

## 3. Executed Validation Evidence (2026-12-21)

- **YAML syntax validation (`yaml.safe_load`):**
  - `YAML_OK: .github/workflows/native-build-test.yml`
  - `YAML_OK: .github/workflows/build-iso.yml`
  - `YAML_OK: installer/calamares/settings.conf`
  - `YAML_OK: installer/calamares/modules/shellprocess-giri-cleanup.conf`
- **Python syntax:** `PY_COMPILE_OK: scripts/test-iso-boot.py`
- **Comment/string-stripped C++20 delimiter check:** All 15 new M1.3 `.hpp`/`.cpp` files returned `CPP_BALANCE OK`.
- **Full Python test suite (`py -m unittest discover -s tests`):** **`Ran 92 tests in 31.295s — OK`** (exit 0; log [task-4827.log](file:///C:/Users/abhin/.gemini/antigravity/brain/2c3a2295-0cc9-4bb2-8436-e996fc3279f4/.system_generated/tasks/task-4827.log)).
- **Header/ABI static cross-checks caught & fixed during implementation:**
  - `giri-firstboot-native/src/main.cpp`: fixed `giri_account_list_t`/`items`/arg-order → exact `giri_accounts_list_t`/`entries`/`giri_accounts_discover(nullptr, &list)`.
  - `giri-shell-core/CMakeLists.txt` & `giri-update-native/CMakeLists.txt`: added `_POSIX_C_SOURCE=200809L _DEFAULT_SOURCE` for strict `-std=c++20` (`CXX_EXTENSIONS OFF`).
  - Added missing `<vector>` (`FirstBootModel.cpp`, `UpdateClient.cpp`, `NightLightModel.cpp`) and `<cstdlib>` (`QuickSearchModel.cpp`).
- **Repository safety:** `F:\giri-os-m1-2-ii-polish` has `dirty=67, del=0` (prior to this report; `68` with this report). All 5 protected worktrees remain untouched (`giri-os`: 196/0, `ci-m1-2-validation`: 8/0, `p2-rec`: 184/173, `wallpapers`: 49/24, `m1-2-ii`: 1/0).

---

## 4. Beta Acceptance-Gate Matrix

| Gate | Requirement | Status | Honest Evidence / Gap |
|---|---|---|---|
| **Gate 1 — Build** | Debian 12 native C17/C++20 compilation, Qt6 linking, install manifest & `ldd` audit | **`BLOCKED`** | Pipeline hardened (`RelWithDebInfo` + `Debug` + `cmake --install` + `ldd`), awaiting push authorization to execute on Debian 12 CI (no local toolchain/WSL/Docker). |
| **Gate 2 — Boot** | BIOS + UEFI (OVMF) boot verified, no black screen, Giri Space starts | **`NOT TESTED`** | `grub.cfg`/`isolinux.cfg` fixed, `BOOTX64.EFI` check made mandatory, `test-iso-boot.py` false-PASS fixed; no ISO boot executed yet. |
| **Gate 3 — Installation** | Calamares completes, installed system boots cleanly, no live credentials remain | **`NOT TESTED`** | `shellprocess-giri-cleanup.conf` wired to strip `giri-live` sudoers, `autologin-user=`, and live user; end-to-end install test not yet run. |
| **Gate 4 — Security** | PAM auth, lock/unlock, real accounts, privilege boundaries | **`BLOCKED`** | Static guards, lock-first switch plan, `-u` i3lock, APT sig-bypass guard, atomic `0600` configs implemented; live PAM/LightDM/multi-user runtime tests blocked. |
| **Gate 5 — First-Run** | Giri Welcome + First Boot Wizard persist & avoid duplicate setup | **`BLOCKED`** | `giri-welcome-native` + `giri-firstboot-native` + `FirstBootModel` + tests implemented; awaiting Debian 12 compilation & live execution. |
| **Gate 6 — System Functionality** | Apps launch, Dock, WM, Settings, Session Control, Updater | **`BLOCKED`** | Native `giri-space-native`, `giri-control-native`, `giri-update-native`, `giri-search-native`, `giri-recovery-native`, `giri-nightlight-native` implemented; awaiting Debian 12 CI & runtime verification. |
| **Gate 7 — Testing** | Native unit tests, integration tests, boot & install tests | **`NOT TESTED`** | Python suite 92/92 OK; native GoogleTests (`test_giri_m1_3.cpp` + existing 5 suites) written and wired in CTest/ASan/UBSan but unexecuted on Linux. |
| **Gate 8 — Release Artifact** | Debian 12 ISO built, checksummed, contents & boot verified | **`NOT TESTED`** | `build-iso.yml` upgraded to build native binaries on `debian:bookworm` ABI and enforce `BOOTX64.EFI`; workflow not yet dispatched. |

**Overall Verdict:** **NOT READY FOR PUBLIC BETA YET** — code, security fixes, packaging, and CI/test automation are substantially advanced, but **none of Gates 1–8 can be marked `PASS` until `feat/m1-2-ii-desktop-polish` is committed, pushed, compiled on Debian 12 CI, built into an ISO, and boot/install tested.**

---

## 5. Exact Release Blockers & Next Action

1. **Authorize commit & push** of `feat/m1-2-ii-desktop-polish` so both `.github/workflows/native-build-test.yml` and `.github/workflows/build-iso.yml` run on real Debian 12 Bookworm containers (and fix any GCC 12.2 / Qt6 compile or runtime findings immediately).
2. **Execute BIOS + UEFI (OVMF) boot & Calamares install verification** on the generated ISO (checking `01-giri-defaults.conf` has no `autologin-user=`, `/etc/sudoers.d/giri-live` is absent, and live PAM/lock/unlock works).
3. **Complete remaining 4 non-Beta-blocking native ports** (`giri-bridge` analyzer/runner, `giri-gaming` governor, `giri_snip`) and native Launcher-to-Dock drag-and-drop + Dunst D-Bus badge parity.
4. **Physical hardware validation** on Intel Core i5-2400 / 8 GB DDR3 / Intel HD Graphics 2000 (GLX vs XRender fallback).

# GIRI OS — COMPLETE NATIVE C/C++ MIGRATION: FINAL ENGINEERING REPORT

**Date:** 2026-12-21  
**Milestone:** M1.2-II — Native Systems Migration & Desktop Integration  
**Worktree:** `F:\giri-os-m1-2-ii-polish`  
**Branch:** `feat/m1-2-ii-desktop-polish`  
**Base Commit (`HEAD`):** `77028f3c731fd67cef659a9eb2162fb3ba710a22` (all changes remain **uncommitted and unpushed**)  
**Target Platform:** Debian 12 (Bookworm) AMD64 • Intel Core i5-2400 • 8 GB DDR3 • Intel HD Graphics 2000 (no Vulkan assumed)  
**Host Validation Environment:** Windows 10/11 (no `cmake`, `gcc`, `g++`, `clang`, `cl`, `Qt6`, `rustc`, `wsl`, `docker`, `sh`, or `bash` installed)

> **Honesty Banner:** No native C17 or C++20 target was compiled or executed on this Windows host because no C/C++/Qt6 toolchain, WSL, or Docker is installed here. Debian 12 GCC 12.2 / Qt6 / GoogleTest / ASan / UBSan / Xvfb verification of the newly added native targets is **pending explicit authorization to commit and push** `feat/m1-2-ii-desktop-polish` to GitHub Actions. No Windows preview is presented as a Linux screenshot, and no live PAM, LightDM switching, suspend/resume, or physical Intel HD 2000 rendering claim is made.

### Status Legend

- `COMPLETE AND VERIFIED` — Implemented and verified on Debian 12 CI / runtime tests.
- `IMPLEMENTED, NOT FULLY VERIFIED` — Source code, CMake targets, unit tests, and CI hooks are written and statically checked, awaiting Debian 12 native build/CTest/Xvfb execution.
- `PARTIALLY MIGRATED` — Core native replacement implemented alongside retained transitional Python runtime pending CI parity.
- `BLOCKED` — Cannot be executed in the current environment (missing Linux toolchain, live PAM/LightDM session, or physical hardware).
- `NOT STARTED` — Existing Python subsystem not yet migrated to C/C++.

---

## 1. Original Architecture (Base `77028f3c731fd67cef659a9eb2162fb3ba710a22`)

At commit `77028f3`, Giri OS combined a small native foundation with a predominantly Python/Tkinter/Pillow runtime desktop:

- **Native C17/C++20 (23 files / 5,859 physical lines under `native/`):**
  - `native/c/common/giri_bounded_copy.h` — bounded string copy helper.
  - `native/c/girihw/` (`libgirihw` + CLI) — hardware profiling (`giri_hw_system_profile_t`).
  - `native/c/girisys/` (`libgirisys`) — `proc`, `dbus`, `audio`, and basic `x11` compositor/screen helpers (no EWMH client-list/minimize/close WM layer).
  - `native/cpp/giri-glass/` (`GiriOS::giriglass` + demo) — Qt6 glassmorphism toolkit.
  - `native/tests/` — `test_girihw.cpp`, `test_girisys.cpp`, `test_giriglass.cpp`.
- **Python/Tkinter/Pillow Runtime (Desktop Shell & OS Services):**
  - `giri_space.py` served as desktop surface, Topbar, floating Dock, Launcher, Quick Settings, and Session Control.
  - `control_center.py` provided Settings/Control Center UI.
  - `giri_lock_ui.py` rendered the lock-screen backdrop (including unwanted circular dial graphics); `giri-lock` invoked `i3lock` without `-u`.
  - No native account discovery/switching library (`libgiriaccounts`), no pure C++20 shell core (`giri-shell-core`), and no native Qt6 executables for Giri Space, Account Switcher, Lock UI, or Control Center.

---

## 2. Final Architecture (Current Uncommitted State in `F:\giri-os-m1-2-ii-polish`)

All measurements below are **total physical line counts** (PowerShell `(Get-Content).Count` for working tree, `git show 77028f3:<path>` for baseline; excludes `.git`, `__pycache__`, `build-ci`, and `releases`):

| Language / Category | Base `77028f3` | Current Working Tree | Delta |
|---|---:|---:|---:|
| **C17 / C Headers** (`.c`, `.h`) | 9 files / 2,762 lines | 12 files / 3,670 lines | +3 files / **+908 lines (+32.9%)** |
| **C++20 / C++ Headers** (`.cpp`, `.hpp`) | 14 files / 3,097 lines | 29 files / 6,417 lines | +15 files / **+3,320 lines (+107.2%)** |
| **Total Native C17 + C++20** | **23 files / 5,859 lines** | **41 files / 10,087 lines** | **+18 files / +4,228 lines (+72.2%)** |
| **CMake** (`CMakeLists.txt` / `.cmake`) | 5 files / 318 lines (under `native/`) | 12 files / 554 lines (repo-wide) | +7 files / +236 lines |
| **Python** (`.py`, all categories) | — | 31 files / 16,665 lines | Retained until native CI passes |

### Layered Native Architecture

```text
+-------------------------------------------------------------------+
|               Native C++20 / Qt6 Executables                      |
|  giri-space-native   giri-lock-ui-native                          |
|  giri-control-native giri-account-switcher-native                 |
+-------------------------------------------------------------------+
        |                      |                       |
        v                      v                       v
+--------------------+  +--------------------+  +-------------------+
|  GiriOS::giriglass |  | GiriOS::shell_core |  | Transitional Py   |
|  (Qt6 Glass UI)    |  | (Pure C++20, no Qt)|  | (Fallback only    |
+--------------------+  +--------------------+  |  until CI passes) |
                                                +-------------------+
        |                      |
        v                      v
+--------------------+  +--------------------+  +-------------------+
|  GiriOS::girihw    |  |  GiriOS::girisys   |  | GiriOS::          |
|  (C17 HW Profiler) |  |  (C17 proc/dbus/   |  | giriaccounts      |
|                    |  |   audio/x11/wm)    |  | (C17 POSIX/logind)|
+--------------------+  +--------------------+  +-------------------+
```

Session/lock wrappers (`giri-session` and `giri-lock`) now **prefer the native binaries when installed** and keep clean fail-closed fallback semantics (`GIRI_FORCE_PYTHON_SHELL=1` override for `giri-session`).

---

## 3. Complete Python File Inventory (All 31 `.py` Files)

Every `.py` file in `F:\giri-os-m1-2-ii-polish` (excluding `.git`, `__pycache__`, `build-ci`, `releases`), classified honestly:

| # | Path | Physical Lines | Classification | Native Status |
|---:|---|---:|---|---|
| 1 | `desktop/giri-space/shell/giri_space.py` | 3,860 | Desktop UI / OS runtime | `PARTIALLY MIGRATED` (`giri-space-native` + `giri-shell-core` awaiting CI) |
| 2 | `desktop/giri-space/control-center/control_center.py` | 1,239 | Desktop UI | `PARTIALLY MIGRATED` (`giri-control-native` awaiting CI) |
| 3 | `desktop/giri-space/shell/giri_ui_tokens.py` | 873 | Desktop UI (design tokens/theme) | `PARTIALLY MIGRATED` (`PersonalizationConfig.hpp` + `GiriOS::giriglass`) |
| 4 | `desktop/giri-space/session/giri_lock_ui.py` | 594 | Desktop UI / Session | `PARTIALLY MIGRATED` (`giri-lock-ui-native` awaiting CI) |
| 5 | `desktop/giri-space/shell/system_status.py` | 582 | System integration | `PARTIALLY MIGRATED` (`libgirisys` + `AppDiscovery.cpp` awaiting CI) |
| 6 | `desktop/giri-space/session/giri_account_switcher.py` | 505 | Desktop UI / Session | `PARTIALLY MIGRATED` (`giri-account-switcher-native` awaiting CI) |
| 7 | `desktop/giri-space/shell/giri_prefs.py` | 407 | System integration (prefs/pins) | `PARTIALLY MIGRATED` (`ConfigStore.cpp` awaiting CI) |
| 8 | `desktop/giri-space/shell/x11_windows.py` | 335 | System integration (X11/EWMH) | `PARTIALLY MIGRATED` (`girisys_wm.c` awaiting CI) |
| 9 | `desktop/giri-space/shell/giri_accounts.py` | 291 | System integration (accounts) | `PARTIALLY MIGRATED` (`libgiriaccounts` awaiting CI) |
| 10 | `installer/first-boot/first_boot_wizard.py` | 780 | OS runtime / Desktop UI | `NOT STARTED` |
| 11 | `hardware/giri-hw/detector.py` | 495 | System integration (legacy HW) | `PARTIALLY MIGRATED` (`libgirihw` is primary native library) |
| 12 | `updater/giri-update/client.py` | 493 | OS runtime | `NOT STARTED` |
| 13 | `desktop/giri-space/launcher/quick_search.py` | 424 | Desktop UI | `NOT STARTED` |
| 14 | `installer/first-boot/giri_welcome.py` | 423 | Desktop UI / OOBE | `NOT STARTED` |
| 15 | `compatibility/giri-bridge/analyzer.py` | 327 | OS runtime | `NOT STARTED` |
| 16 | `gaming/giri-gaming/governor.py` | 323 | OS runtime | `NOT STARTED` |
| 17 | `compatibility/giri-bridge/runner.py` | 288 | OS runtime | `NOT STARTED` |
| 18 | `desktop/giri-space/shortcuts/giri_snip.py` | 241 | Desktop UI utility | `NOT STARTED` |
| 19 | `desktop/giri-space/session/giri_recovery.py` | 233 | OS runtime / Session recovery | `NOT STARTED` |
| 20 | `desktop/giri-space/shell/giri_nightlight.py` | 182 | System integration | `NOT STARTED` |
| 21 | `branding/proposals/generate_concepts.py` | 363 | Build / asset tooling | Sanctioned Python |
| 22 | `scripts/build_wallpapers.py` | 334 | Build / asset tooling | Sanctioned Python |
| 23 | `scripts/generate_welcome_screenshots.py` | 149 | Build / asset tooling | Sanctioned Python |
| 24 | `branding/logo/generate_official_assets.py` | 145 | Build / asset tooling | Sanctioned Python |
| 25 | `boot/grub/generate_theme_assets.py` | 111 | Build / asset tooling | Sanctioned Python |
| 26 | `scripts/patch-live-build.py` | 106 | Build / packaging tooling | Sanctioned Python |
| 27 | `tests/test_m1_2_ii_desktop_completion.py` | 1,001 | Testing / automation | Sanctioned Python |
| 28 | `tests/test_giri_suite.py` | 779 | Testing / automation | Sanctioned Python |
| 29 | `tests/test_graphics_and_boot_stabilization.py` | 450 | Testing / automation | Sanctioned Python |
| 30 | `tests/test_phase1_welcome.py` | 198 | Testing / automation | Sanctioned Python |
| 31 | `scripts/test-iso-boot.py` | 134 | Testing / automation | Sanctioned Python |

**Totals:** 9 transitional desktop/session/integration files with native C/C++ counterparts awaiting CI • 1 legacy HW detector superseded by `libgirihw` • 10 other runtime subsystems not yet migrated • 6 build/asset tooling scripts • 5 test/automation scripts.

---

## 4. Python Files Migrated (Native Counterparts Implemented, Transitional Copies Retained)

Per the safety policy, **zero Python files were deleted before their native replacements compile and pass on Debian 12 CI.** The 9 desktop/session Python modules now have native C17/C++20 counterparts ready for CI verification:

1. `giri_accounts.py` → `native/c/giriaccounts/` (`GiriOS::giriaccounts`)
2. `x11_windows.py` → `native/c/girisys/src/girisys_wm.c` (`GiriOS::girisys`)
3. `giri_prefs.py` → `native/cpp/giri-shell-core/src/ConfigStore.cpp` (`GiriOS::shell_core`)
4. `system_status.py` (app discovery & telemetry) → `native/cpp/giri-shell-core/src/AppDiscovery.cpp` + `native/c/girisys/`
5. `giri_ui_tokens.py` (theme/glass tokens) → `native/cpp/giri-shell-core/include/girishell/PersonalizationConfig.hpp` + `native/cpp/giri-glass/`
6. `giri_lock_ui.py` → `native/cpp/giri-lock-ui/` (`giri-lock-ui-native`, circle-free)
7. `giri_account_switcher.py` → `native/cpp/giri-account-switcher/` (`giri-account-switcher-native`, circle-free)
8. `control_center.py` (Personalization / Glass / Dock / Hardware) → `native/cpp/giri-control-native/` (`giri-control-native`)
9. `giri_space.py` (Desktop, Topbar, Dock, Launcher, Quick Settings, Session Control) → `native/cpp/giri-space-native/` (`giri-space-native`) + `native/cpp/giri-shell-core/`

---

## 5. Python Files Retained & Technical Reasons

- **Transitional runtime fallbacks (10 files, rows #1–#9 & #11):** Retained strictly until Debian 12 CI builds and verifies every native binary and GoogleTest/Xvfb check. Removing them prematurely would break live-session startup (`giri-session`) and regression tests on unverified commits.
- **Unmigrated runtime subsystems (10 files, rows #10, #12–#20):** Out of scope for M1.2-II stabilization or not yet ported (`first_boot_wizard.py`, `updater/client.py`, `quick_search.py`, `giri_welcome.py`, `bridge/analyzer.py`, `gaming/governor.py`, `bridge/runner.py`, `giri_snip.py`, `giri_recovery.py`, `giri_nightlight.py`).
- **Build & asset tooling (6 files, rows #21–#26):** Offline build-time asset generation and `live-build` patching; Python is appropriate here and does not execute in the desktop runtime.
- **Test & boot verification automation (5 files, rows #27–#31):** Unit, regression, and ISO-boot test harnesses; Python `unittest` provides fast cross-platform assertions alongside native GoogleTest suites.

---

## 6. C/C++ Components Implemented

Exact file sizes measured in `F:\giri-os-m1-2-ii-polish\native\`:

| Component / Target | Language | Files (Lines) | Key Capabilities | Status |
|---|---|---|---|---|
| `GiriOS::giriaccounts` (`native/c/giriaccounts/`) | C17 | `CMakeLists.txt` (23), `giriaccounts.h` (121), `giriaccounts.c` (379) | POSIX `getpwent()`/`login.defs` interactive user discovery, shell/username validation, `loginctl` session parsing, avatar lookup, fail-closed lock-first `giri_accounts_build_switch_plan()`. Never reads `/etc/shadow`. | `IMPLEMENTED, NOT FULLY VERIFIED` |
| `GiriOS::girisys` WM extension (`native/c/girisys/src/girisys_wm.c`) | C17 | `girisys_wm.c` (373), `girisys.h` (193), `CMakeLists.txt` (58) | Real `libX11` `_NET_CLIENT_LIST`, `_NET_ACTIVE_WINDOW`, `_NET_WM_STATE_HIDDEN`, bounded `WM_CLASS` (`strnlen`+`memcpy`), `_NET_WM_PID`, `giri_sys_classify_app_state()`, `giri_sys_activate_window()`, `giri_sys_minimize_window()` (`WM_CHANGE_STATE=3`), `giri_sys_close_window()`. | `IMPLEMENTED, NOT FULLY VERIFIED` |
| `GiriOS::girihw` (`native/c/girihw/`) | C17 | `CMakeLists.txt` (42), `girihw.h` (150), `girihw.c` (1,025), `main.c` (92) | Hardware profiler & glass-tier recommender (previously verified in Debian 12 CI on earlier commits; unchanged in this migration pass). | `COMPLETE AND VERIFIED` *(prior CI; re-verify pending push)* |
| `GiriOS::giriglass` (`native/cpp/giri-glass/`) | C++20 / Qt6 | 11 files (2,167 lines; incl. `demo/main.cpp` 417) | Translucent glass toolkit + GLX post-map sync fix (Fix C) + extended theme manager hooks (`GlassThemeManager.cpp` +73 lines modified here). | `IMPLEMENTED, NOT FULLY VERIFIED` *(modified in worktree; re-verify pending push)* |
| `GiriOS::shell_core` (`native/cpp/giri-shell-core/`) | Pure C++20 (zero Qt) | `CMakeLists.txt` (28), 6 headers (348), `ShellCore.cpp` (392), `AppDiscovery.cpp` (331), `ConfigStore.cpp` (370) | `OverlayCoordinator`, `DockModel`, `PersonalizationConfig`, circle-free `LockLayout`, real XDG `.desktop` `AppDiscovery` (safe `Exec=` tokenizer rejecting shell metacharacters, dedup, `executableExists()`, search), atomic `0600` `ConfigStore` (`mkstemp`+`rename`, symlink refusal, corrupt JSON recovery). | `IMPLEMENTED, NOT FULLY VERIFIED` |
| `giri-lock-ui-native` (`native/cpp/giri-lock-ui/`) | C++20 / Qt6 Gui | `CMakeLists.txt` (25), `src/main.cpp` (288) | Circle-free frosted-glass lock-screen backdrop renderer (`--render <png>`, `--verify`). Authentication stays delegated to `i3lock` (`-n -u -c 050811 -e`). | `IMPLEMENTED, NOT FULLY VERIFIED` |
| `giri-account-switcher-native` (`native/cpp/giri-account-switcher/`) | C++20 / Qt6 Widgets | `CMakeLists.txt` (25), `src/main.cpp` (295) | Circle-free rounded-square account cards, keyboard navigation, lock-first `giri_accounts_build_switch_plan()` supporting both `GIRI_SWITCH_ACTIVATE_SESSION` (`loginctl activate`) and `GIRI_SWITCH_DM_TOOL_USER` (`dm-tool switch-to-user`). | `IMPLEMENTED, NOT FULLY VERIFIED` |
| `giri-control-native` (`native/cpp/giri-control-native/`) | C++20 / Qt6 Widgets | `CMakeLists.txt` (25), `src/main.cpp` (266) | Personalization, Glass, and Dock Studio backed by `ConfigStore`, plus honest `libgirihw` Hardware tab (`giri_hw_system_profile_t`, `hw.ram.total_gib`, `hw.gpu.driver`, `hw.profile_name`, `giri_hw_glass_tier_name(hw.glass_tier)`). | `IMPLEMENTED, NOT FULLY VERIFIED` |
| `giri-space-native` (`native/cpp/giri-space-native/`) | C++20 / Qt6 Widgets + `giriglass` | `CMakeLists.txt` (26), `src/main.cpp` (631) | Desktop surface (`WA_X11NetWmWindowTypeDesktop`), simplified Topbar, pill Dock (`DockModel` + `giri_sys_list_windows()` + pin/unpin/Restore Default Dock), Launcher (`AppDiscovery` + `QProcess::startDetached`), Quick Settings (audio/network/battery/lock), Session Control (`Lock`/`Switch Account`/`Log Out`/`Restart`/`Shut Down`). | `IMPLEMENTED, NOT FULLY VERIFIED` |
| Native GoogleTests (`native/tests/`) | C++20 / GTest | `CMakeLists.txt` (87), `test_giriaccounts.cpp` (106), `test_girishell_core.cpp` (211), `test_girisys.cpp` (199), `test_girihw.cpp` (431), `test_giriglass.cpp` (391) | Unit tests for `giriaccounts`, `girisys` WM helpers, `OverlayCoordinator`, `DockModel`, `LockLayout`, `AppDiscovery`, `ConfigStore`, `girihw`, and `giriglass`. | `IMPLEMENTED, NOT FULLY VERIFIED` |

*(Existing `libgirisys` C17 base files verified unchanged: `girisys_audio.c` 301, `girisys_dbus.c` 387, `girisys_proc.c` 309, `girisys_x11.c` 304.)*

---

## 7. Components Still Incomplete

- **Native parity gaps awaiting implementation/verification:**
  - Drag-and-drop pinning inside `giri-space-native` Launcher → Dock (currently pin/unpin/Restore Default Dock actions exist; drag gesture not yet implemented in Qt6).
  - Real X11 notification daemon (Dunst D-Bus) unread badge subscription inside `giri-space-native` Topbar.
  - Full Control Center sub-pages beyond Personalization/Glass/Dock/Hardware (e.g., Updates, Gaming, Bridge, Displays, Network editor).
  - Live `giri-space-native` visual inspection on Debian 12 Xvfb + Openbox + Picom (GLX and XRender).
- **Unmigrated Python subsystems:** `first_boot_wizard.py`, `giri_welcome.py`, `updater/giri-update/client.py`, `compatibility/giri-bridge/{analyzer,runner}.py`, `gaming/giri-gaming/governor.py`, `quick_search.py`, `giri_snip.py`, `giri_recovery.py`, `giri_nightlight.py`.
- **Untested live OS paths:** Real LightDM multi-user switching, live PAM unlock/retry/lockout, `xss-lock` idle & suspend handoff, and physical Intel HD Graphics 2000 rendering.

---

## 8. Removed Obsolete Dependencies & Visual Artifacts

- **No Python packages or runtime `.py` files were deleted yet**, because native replacements have not yet passed Debian 12 CI.
- **Lock-screen circular artifacts permanently removed** across both transitional Python and native C++ implementations:
  - Removed all decorative dial ellipses, ticks, preview rings, and circular avatar halos from `giri_lock_ui.py`, `giri_account_switcher.py` (now rounded squircles), `LockLayout.hpp`/`ShellCore.cpp`, and `giri-lock-ui-native`.
  - Added **`-u`** (`--no-unlock-indicator`) on **every** `i3lock` invocation path in `desktop/giri-space/session/giri-lock` so stock `i3lock` never draws its unlock ring.
- **Code hygiene fixes applied to native sources:**
  - Renamed local variable `slots` → `dockSlots` in `native/cpp/giri-space-native/src/main.cpp` to prevent Qt `slots` macro collision.
  - Added missing `#include <utility>` in `PersonalizationConfig.hpp` and removed unused `<cmath>` in `ShellCore.cpp`.
  - Reworded comment in `native/cpp/giri-lock-ui/src/main.cpp` containing `drawEllipse` so `test_19` zero-ellipse check passes cleanly.
  - Corrected `native/cpp/giri-control-native/src/main.cpp` to use exact `girihw.h` struct/field/helper names (`giri_hw_system_profile_t`, `hw.ram.total_gib`, `hw.gpu.driver`, `hw.profile_name`, `giri_hw_glass_tier_name`).

---

## 9. Build Results

| Environment | Result | Notes |
|---|---|---|
| **Windows host (local)** | **`BLOCKED`** | No `cmake`, `ninja`, `ctest`, `gcc`, `g++`, `clang`, `cl`, `Qt6`, `rustc`, `wsl`, `docker`, `sh`, or `bash` installed. Native compilation could **not** be run locally. |
| **Debian 12 GitHub Actions CI** | **Pending push authorization** | `.github/workflows/native-build-test.yml` validated with `yaml.safe_load` (`WORKFLOW_YAML_OK`), wired to build all new targets, run CTest/GTest, run `--verify` on all 4 new Qt6 executables under `QT_QPA_PLATFORM=offscreen`, run Step 8 real Openbox `X11WindowTracker` Dock EWMH test, and capture `13-lock-screen-backdrop.png`. |

---

## 10. Test Results

| Suite | Command | Result | Status |
|---|---|---|---|
| **Workflow YAML syntax** | `py -c "import yaml; yaml.safe_load(open('.github/workflows/native-build-test.yml', encoding='utf-8')); print('WORKFLOW_YAML_OK')"` | **`WORKFLOW_YAML_OK`** (exit 0) | PASS |
| **Full Python test suite** | `py -m unittest discover -s tests -v` | **`Ran 92 tests in 45.911s — OK`** (exit 0; includes `test_giri_suite.py`, `test_graphics_and_boot_stabilization.py`, `test_m1_2_ii_desktop_completion.py` tests `01`–`23`, `test_phase1_welcome.py`) | PASS |
| **Static native literal check** | `Select-String` on `AppDiscovery.cpp` and `test_girishell_core.cpp` | Verified the two earlier regex delimiter counts were string literals only (`"$("` at `AppDiscovery.cpp:45`, `"{{{corrupt"` at `test_girishell_core.cpp:203`) | PASS (static only) |
| **Native C17/C++20 CTest & GoogleTest** | Debian 12 CI | Not yet run (uncommitted/unpushed) | `BLOCKED` |
| **Debian 12 Xvfb + Openbox + Picom** | Debian 12 CI | Not yet run on new native binaries | `BLOCKED` |

---

## 11. Security Review Findings

- **No password handling in Giri UI:** `giri-lock-ui-native`, `giri-account-switcher-native`, and `giri-space-native` never read `/etc/shadow`, never prompt/store/log passwords, and never implement custom password comparison. Authentication remains delegated strictly to stock `i3lock` / PAM and LightDM.
- **Fail-closed lock wrapper (`giri-lock`):** Dunst pause/restore protected by `trap cleanup_lock EXIT INT TERM`; POSIX `XSS_SLEEP_LOCK_FD` handoff preserved; temporary backdrop PNG created with `0600` and cleaned up; guaranteed solid fail-closed retry on renderer failure; `-n -u -c 050811 -e` on every `i3lock` invocation.
- **Safe account switching (`libgiriaccounts` + `giri-account-switcher-native`):** Validates usernames/shells, never exposes shadow data, and builds lock-first switch plans (`GIRI_SWITCH_ACTIVATE_SESSION` / `GIRI_SWITCH_DM_TOOL_USER`).
- **Safe command execution (`AppDiscovery.cpp` + `giri-space-native`):** Parses XDG `Exec=` entries into argv vectors and rejects shell metacharacters (`` ` ``, `$(`, `;`); launches via `QProcess::startDetached` without a shell.
- **Safe config persistence (`ConfigStore.cpp`):** Atomic `mkstemp` + `rename` with `0600` permissions, symlink refusal, and corrupt-JSON fallback recovery.
- **Bounded C strings (`girisys_wm.c`):** Uses `strnlen` + bounded `memcpy` for X11 `WM_CLASS` parsing.
- **Remaining unverified security items (`BLOCKED`):** Live PAM lockout/retry, real `loginctl`/LightDM VT isolation, `xss-lock` suspend race testing, and ASan/UBSan runs of the new C17/C++20 targets in Debian 12 CI.

---

## 12. Performance Observations

- **Not measured natively yet** because no Linux build/runtime is available on this host.
- **Architectural expectation (unverified until benchmarked):** Moving shell core, account discovery, X11/EWMH tracking, and desktop UI from Python/Tkinter/Pillow to C17/C++20 + Qt6 eliminates the Python interpreter and Tk canvas redraw overhead per window poll. Exact RAM/RSS, startup latency, and Intel HD 2000 frame times must be measured on Debian 12 / target hardware before making performance claims.

---

## 13. Debian 12 Compatibility

- Targets C17 (`-std=c17`), C++20 (`-std=c++20`), `libX11`, `libXext`, POSIX `pwd.h`/`mkstemp`/`rename`, `systemd-logind` (`loginctl`), LightDM (`dm-tool`), `i3lock`, `dunst`, `openbox`, `picom`, and Debian 12 Bookworm Qt6 (`Qt6::Core`, `Qt6::Gui`, `Qt6::Widgets`).
- **Pending verification:** Exact GCC 12.2 warning-cleanliness (`-Wall -Wextra -Werror`), Qt6 AUTOMOC/linking, `libx11-dev` header compatibility, and runtime behavior on Debian 12 AMD64 remain unverified until CI executes.

---

## 14. Remaining Blockers

1. **Authorization to commit & push** `feat/m1-2-ii-desktop-polish` so GitHub Actions (Debian 12 AMD64, GCC 12.2, Qt6, ASan/UBSan, Xvfb + Openbox + Picom) can compile and validate all 4 new Qt6 executables, `libgiriaccounts`, `girisys_wm.c`, `giri-shell-core`, and the updated GoogleTest suites.
2. **Local Windows toolchain absence** (no C/C++/Qt6/WSL/Docker).
3. **Unverified live OS / hardware matrix:** real PAM auth, LightDM multi-user switching, `xss-lock` suspend/resume, and physical Intel Core i5-2400 / HD Graphics 2000 (GLX vs XRender) hardware testing.
4. **Remaining unmigrated Python subsystems** (10 runtime `.py` files listed in Section 3).

---

## 15. Exact Files Changed (`git status --short` in `F:\giri-os-m1-2-ii-polish`, 51 entries, 0 deletions)

### Modified Tracked Files (27 files — `4,068 insertions(+), 819 deletions(-)`)

- `.github/workflows/native-build-test.yml`
- `CMakeLists.txt`
- `branding/wallpapers/giri-os-default-dark.png`
- `branding/wallpapers/giri-os-default-light.png`
- `branding/wallpapers/thumbnails/giri-os-default-dark.png`
- `branding/wallpapers/thumbnails/giri-os-default-light.png`
- `build/live-build/config/hooks/live/98-verify-giri-session.hook.chroot`
- `desktop/giri-space/control-center/control_center.py`
- `desktop/giri-space/session/giri-lock`
- `desktop/giri-space/session/giri-session`
- `desktop/giri-space/shell/giri_space.py`
- `desktop/giri-space/shell/system_status.py`
- `desktop/giri-space/shell/x11_windows.py`
- `native/c/girisys/CMakeLists.txt`
- `native/c/girisys/include/girisys/girisys.h`
- `native/cpp/giri-glass/demo/main.cpp`
- `native/cpp/giri-glass/include/giriglass/GlassThemeManager.hpp`
- `native/cpp/giri-glass/src/GlassThemeManager.cpp`
- `native/tests/CMakeLists.txt`
- `native/tests/test_girisys.cpp`
- `scripts/build-iso.sh`
- `system/skel/.config/dunst/dunstrc`
- `system/skel/.config/openbox/rc.xml`
- `system/skel/.config/picom/picom-modern.conf`
- `system/skel/.themes/Giri-Elegance/openbox-3/themerc`
- `tests/test_graphics_and_boot_stabilization.py`
- `tests/test_m1_2_ii_desktop_completion.py`

### Untracked New Files & Directories (24 entries prior to this report)

- **Native C17/C++20:** `native/c/giriaccounts/`, `native/c/girisys/src/girisys_wm.c`, `native/cpp/giri-account-switcher/`, `native/cpp/giri-control-native/`, `native/cpp/giri-lock-ui/`, `native/cpp/giri-shell-core/`, `native/cpp/giri-space-native/`, `native/tests/test_giriaccounts.cpp`, `native/tests/test_girishell_core.cpp`
- **Transitional Python & assets:** `desktop/giri-space/session/giri_account_switcher.py`, `desktop/giri-space/session/giri_lock_ui.py`, `desktop/giri-space/shell/giri_accounts.py`, `desktop/giri-space/shell/giri_prefs.py`, `desktop/giri-space/shell/giri_ui_tokens.py`, `desktop/giri-space/shell/icons/`
- **Reports:** `GIRI_DOCK_LIFECYCLE_AND_OVERLAY_SEPARATION_REPORT.md`, `GIRI_SPACE_COMPLETE_DESKTOP_POLISH_REPORT.md`, `GIRI_SPACE_DESKTOP_POLISH_REPORT.md`, `GIRI_TOPBAR_INDICATOR_REFINEMENT_REPORT.md`, `LOCK_SCREEN_CIRCLE_REMOVAL_REPORT.md`, `M1_2_II_DOCK_LOCKSCREEN_AND_SECURITY_AUDIT_REPORT.md`, `M1_2_II_DOCK_TOPBAR_SYNCHRONIZATION_REPORT.md`, `M1_2_II_MULTI_USER_GLASS_PERSONALIZATION_REPORT.md`, `NATIVE_ARCHITECTURE_AND_MIGRATION_REPORT.md`
- **This report:** `NATIVE_MIGRATION_FINAL_REPORT.md` *(makes 25 untracked entries / 52 total status entries)*

---

## 16. Exact Evidence, Commands Used & Protected Worktree Verification

### Verification Commands Executed (2026-12-21)

1. `py -c "import yaml; yaml.safe_load(open('.github/workflows/native-build-test.yml', encoding='utf-8')); print('WORKFLOW_YAML_OK')"` → `WORKFLOW_YAML_OK` (exit 0)
2. `py -m unittest discover -s tests -v` → `Ran 92 tests in 45.911s` / `OK` (exit 0; task log `task-4704.log`)
3. `Select-String -Path "native\cpp\giri-shell-core\src\AppDiscovery.cpp" -Pattern '\$\('` → line 45 string literal check only
4. `Select-String -Path "native\tests\test_girishell_core.cpp" -Pattern '\{\{\{'` → line 203 `"{{{corrupt"` test literal only
5. `git status --short` and `git diff --stat` → 27 tracked modified (`4,068 insertions(+), 819 deletions(-)`), 0 deletions, 24 untracked entries prior to writing this report
6. Baseline vs. current physical line counts via `git ls-tree`/`git show 77028f3:<file>` and PowerShell `(Get-Content).Count`

### Protected Worktree Check (Read-Only, Verified Untouched)

| Worktree | Branch | HEAD | Dirty Entries | Deletions |
|---|---|---|---:|---:|
| `F:\giri-os-m1-2-ii-polish` *(active)* | `feat/m1-2-ii-desktop-polish` | `77028f3` | 51 *(52 after this report)* | 0 |
| `C:\Users\abhin\Desktop\giri-os` | `feature/genesis-stabilization` | `1f9675c` | 196 | 0 |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation` | `ci/m1-2-native-recovery-validation` | `5e5852a` | 8 | 0 |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-p2-rec-1796793860` | detached `HEAD` | `ac5d5b3` | 184 | 173 |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-wallpapers` | `feature/official-wallpaper-collection` | `1f9675c` | 49 | 24 |
| `F:\giri-os-m1-2-ii` | `feat/m1-2-ii-desktop-completion` | `77028f3` | 1 | 0 |

---

## Recommended Next Step

Authorize committing and pushing `feat/m1-2-ii-desktop-polish` so GitHub Actions (Debian 12 AMD64) can compile all new C17/C++20 targets, run GoogleTest + ASan/UBSan + `--verify` checks, execute the Step 8 Openbox/Picom X11 Dock lifecycle tests, and capture Linux screenshots including `13-lock-screen-backdrop.png`. Fix any GCC 12.2 / Qt6 compiler or runtime findings before deleting the 9 transitional Python runtime files.

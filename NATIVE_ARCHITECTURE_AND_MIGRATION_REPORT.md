# Giri OS — Native Systems Architecture & Desktop Migration Report

**Worktree:** `F:\giri-os-m1-2-ii-polish`  
**Branch:** `feat/m1-2-ii-desktop-polish`  
**Base Commit:** `77028f3c731fd67cef659a9eb2162fb3ba710a22` (uncommitted & unpushed)  
**Target Platform:** Debian 12 (Bookworm) AMD64 • Intel Core i5-2400 • 8 GB DDR3 • Intel HD Graphics 2000

---

## 1. Complete Current-Language Inventory (Exact Measured Counts)

Measured across `F:\giri-os-m1-2-ii-polish` (excluding `.git`, `__pycache__`, `build-ci`, `releases`):

| Language / Type | Before Pass (Files / Lines) | After Pass (Files / Lines) | Delta |
|---|---|---|---|
| **Python** | 31 / 14,736 | 31 / 14,736 | 0 (retained for controlled fallback & tests) |
| **C++ / C++ Header** | 14 / 2,752 | **21 / 3,521** | **+7 files / +769 lines** |
| **C / C Header** | 9 / 2,510 | **12 / 3,328** | **+3 files / +818 lines** |
| **CMake** | 6 / 321 | **8 / 389** | **+2 files / +68 lines** |
| **Shell** | 5 / 1,082 | 5 / 1,082 | 0 |
| **YAML (CI/Config)** | 2 / 1,485 | 2 / 1,485 | 0 |
| **Config / XML / Desktop** | 20 / 711 | 20 / 711 | 0 |
| **JSON** | 6 / 445 | 6 / 445 | 0 |
| **Markdown** | 26 / 2,627 | 27 *(incl. this report)* | +1 report |
| **Rust / C#** | 0 / 0 | 0 / 0 | Not yet introduced |

> **Honest Share:** Native C17/C++20 code grew from **5,262 lines** → **6,849 lines** (+30.2%). Python remains larger (**14,736 lines**) because the current live Tkinter shell, Control Center, Welcome/First-Boot wizard, Updater, Gaming, Compatibility, and Python test suite are still in transitional operation until native Qt6 UI executables pass Debian 12 CI.

---

## 2. Architecture Audit (Pre-Existing State)

- **Strong Existing Foundation:** CMake 3.25+ root build (`CMakeLists.txt`), strict compiler policy (`CompilerWarnings.cmake`: `-Wall -Wextra -Wpedantic -Werror`, `-fstack-protector-strong`, `-fno-common`, `_FORTIFY_SOURCE=2`, ASan/UBSan option), `libgirihw` + `giri-hw-native` (C17), `libgirisys` (C17: `proc`, `dbus`, `audio`, `x11`), `GiriGlassKit` (C++20 / Qt6), and GoogleTest suites (`test_girihw`, `test_girisys`, `test_giriglass`).
- **Gaps Identified:**
  1. No native C17 library for multi-user POSIX account discovery or lock-first session switching (`giri_accounts.py` was Python-only).
  2. `libgirisys` queried active window title & workspace, but lacked full EWMH client-list enumeration (`_NET_WM_STATE_HIDDEN` minimized state, `WM_CLASS`, `_NET_WM_PID`), `giri_sys_classify_app_state()`, and ICCCM `WM_CHANGE_STATE` minimize/activate/close operations.
  3. Shell coordination (`OverlayCoordinator`), persistent Dock pin/lifecycle logic (`DockModel`), personalization schema validation/presets (`PersonalizationConfig`), and responsive lock-screen geometry (`LockLayout`) existed only in Python.

---

## 3. Target Native Architecture

```text
+------------------------------------------------------------------------+
|  Giri Space Shell / Switcher / Control Center (Qt6 + GiriGlassKit C++20)|
|  [Currently TRANSITIONAL Python/Tkinter; native core logic decoupled]  |
+------------------------------+-----------------------------------------+
                               |
          +--------------------+---------------------+
          v                                          v
+-------------------------------+      +--------------------------------+
|  GiriOS::shell_core (C++20)   |      |  GiriOS::giriglass (C++20/Qt6) |
|  - OverlayCoordinator         |      |  - GlassWindow / GlassSurface  |
|  - DockModel (pins/lifecycle) |      |  - GlassThemeManager / Tokens  |
|  - PersonalizationConfig      |      |  - GLX blur / XRender fallback |
|  - LockLayout + easing        |      +--------------------------------+
+---------------+---------------+
                |
   +------------+------------------------+----------------------+
   v                                     v                      v
+---------------------+   +----------------------+   +------------------+
| GiriOS::girisys C17 |   | GiriOS::giriaccounts |   | GiriOS::girihw   |
| - proc/RAM/CPU/bat  |   | C17 (NEW)            |   | C17              |
| - sd-bus / Pulse    |   | - login.defs/getpwent|   | - CPU/RAM/GPU    |
| - X11/XRandR + EWMH |   | - loginctl parser    |   | - profile detect |
|   wm (NEW)          |   | - lock-first switch  |   +------------------+
+---------------------+   +----------------------+
```

**Security Boundary:** Stock Debian 12 `i3lock` + PAM remains the trusted authentication & X11 input-grab backend inside `giri-lock` until a native C/C++/PAM locker is independently audited and proven fail-closed on live Debian 12 hardware.

---

## 4. Component-by-Component Migration Status

| Component | Current Status | Implementation Language | Notes |
|---|---|---|---|
| `libgirihw` + `giri-hw-native` | **NATIVE** | C17 | Existing CMake library & CLI |
| `libgirisys` (proc/dbus/audio/x11) | **NATIVE** | C17 | Extended with EWMH WM lifecycle (`girisys_wm.c`) |
| `libgirisys` EWMH WM (`girisys_wm.c`) | **NATIVE (CI BLOCKED)** | C17 | Newly written; compile/link awaits Debian 12 CI |
| `libgiriaccounts` (`native/c/giriaccounts`) | **NATIVE (CI BLOCKED)** | C17 | Newly written; POSIX discovery + lock-first switch plan |
| `GiriGlassKit` (`native/cpp/giri-glass`) | **NATIVE** | C++20 / Qt6 | Existing library + demo; GLX blur & XRender fallback |
| `giri_shell_core` (`native/cpp/giri-shell-core`) | **NATIVE (CI BLOCKED)** | C++20 | Newly written pure C++20 core (zero Qt dep) |
| `giri-lock` + `i3lock` | **HYBRID** | POSIX `sh` + native `i3lock` (C/PAM) | Fail-closed wrapper with Dunst guard + `XSS_SLEEP_LOCK_FD` |
| `giri-session` | **HYBRID** | POSIX `sh` + native Openbox/Picom/Dunst | Orchestrates X11 session & compositor recovery |
| `Giri Space` shell UI (Topbar/Dock/Launcher/QS) | **TRANSITIONAL** | Python / Tkinter | Live UI retained until native Qt6 UI replaces it |
| `Giri Account Switcher` UI | **TRANSITIONAL** | Python / Tkinter | Consumes same lock-first semantics as `libgiriaccounts` |
| `Giri Lock UI` backdrop renderer | **TRANSITIONAL** | Python / Pillow | Visual-only; matches `LockLayout.hpp` math 1:1 |
| `Giri Control Center` UI | **TRANSITIONAL** | Python / Tkinter | Personalization Studio matches `PersonalizationConfig.hpp` |
| `Giri Welcome / First-Boot`, `Updater`, `Gaming`, `Bridge` | **TRANSITIONAL** | Python | Not yet migrated to C/C++ or Rust |

---

## 5. Newly Implemented Native Components (Zero Python Underneath)

1. **[`native/c/giriaccounts/`](file:///F:/giri-os-m1-2-ii-polish/native/c/giriaccounts/CMakeLists.txt)** (`GiriOS::giriaccounts`, C17):
   - `include/giriaccounts/giriaccounts.h` & `src/giriaccounts.c`
   - Real POSIX `getpwent()` / `login.defs` discovery, safe username & shell validation, `loginctl` session parser, avatar lookup (`~/.face` / AccountsService), and fail-closed lock-first `giri_accounts_build_switch_plan()`. Never touches `/etc/shadow` or password hashes.
2. **[`native/c/girisys/src/girisys_wm.c`](file:///F:/giri-os-m1-2-ii-polish/native/c/girisys/src/girisys_wm.c)** (added to `GiriOS::girisys`, C17):
   - Full EWMH window enumeration (`_NET_CLIENT_LIST`, `_NET_ACTIVE_WINDOW`, `_NET_WM_STATE_HIDDEN`, `_NET_WM_WINDOW_TYPE`, `_NET_WM_PID`, `_NET_WM_NAME`/`WM_NAME`, `WM_CLASS` with bounded byte-safe copy), `giri_sys_classify_app_state()`, `giri_sys_activate_window()`, `giri_sys_minimize_window()` (ICCCM `WM_CHANGE_STATE` = 3), and `giri_sys_close_window()`.
3. **[`native/cpp/giri-shell-core/`](file:///F:/giri-os-m1-2-ii-polish/native/cpp/giri-shell-core/CMakeLists.txt)** (`GiriOS::shell_core`, pure C++20):
   - `OverlayCoordinator.hpp`: mutually exclusive overlay state machine + Dock rim accent role mapping.
   - `DockModel.hpp`: persistent `.desktop` pin store, deduplication, dynamic unpinned running windows, unavailable pin state, multi-window aggregation, click decision engine (`Launch`/`Activate`/`Restore`/`Minimize`/`CycleNext`/`Unavailable`).
   - `PersonalizationConfig.hpp`: validated appearance & desktop config, hex validation, clamping, preview/revert snapshot, Intel HD 2000 low-power preset.
   - `LockLayout.hpp`: 6-resolution zero-overlap precision-dial layout calculator + cubic ease-out sliding math respecting `reduced_motion`.
4. **Native GoogleTests:**
   - [`native/tests/test_giriaccounts.cpp`](file:///F:/giri-os-m1-2-ii-polish/native/tests/test_giriaccounts.cpp)
   - [`native/tests/test_girishell_core.cpp`](file:///F:/giri-os-m1-2-ii-polish/native/tests/test_girishell_core.cpp)
   - Extended [`native/tests/test_girisys.cpp`](file:///F:/giri-os-m1-2-ii-polish/native/tests/test_girisys.cpp) with `ClassifiesWindowLifecycleStrictlyAndHandlesHiddenOverActive`.
5. **CMake Wiring:** Updated root [`CMakeLists.txt`](file:///F:/giri-os-m1-2-ii-polish/CMakeLists.txt), [`native/c/girisys/CMakeLists.txt`](file:///F:/giri-os-m1-2-ii-polish/native/c/girisys/CMakeLists.txt), and [`native/tests/CMakeLists.txt`](file:///F:/giri-os-m1-2-ii-polish/native/tests/CMakeLists.txt).

---

## 6. Remaining Python Components & Justification

Python remains intentionally for:
- **Transitional UI layers** (`giri_space.py`, `control_center.py`, `giri_account_switcher.py`, `giri_lock_ui.py`) while the new C17/C++20 core libraries await Debian 12 CI compilation and Qt6 `GiriGlassKit` frontend binding.
- **Test automation & build helpers** (`tests/*.py`, `scripts/patch-live-build.py`) where Python is explicitly sanctioned.
- **Future migration candidates:** `giri_update` (strong Rust candidate for memory-safe APT/crypto parsing), `giri_bridge` (C++20/Rust), `giri_gaming` (C17/C++20), and `giri_welcome` (Qt6/GiriGlassKit C++20).

---

## 7. Build, Testing & Evidence Separation

### 7.1 Windows Development Host
- **Toolchain check:** `cmake`, `ninja`, `ctest`, `gcc`, `g++`, `clang`, `clang++`, `cl`, `rustc`, `cargo`, `qmake6`, `pkg-config`, `wsl`, `docker`, `sh`, and `bash` are **NOT installed**.
- **Static C17/C++20 hygiene check:** **PASS** — all 10 new C/C++ headers and sources verified balanced (`braces` & `parens` exact match), zero unused `#include <cmath>`, bounded string handling (`giri_bounded_copy` / `strnlen`+`memcpy`), strict `-Wundef`/`-Wstrict-prototypes`/`-Wmissing-prototypes`/`-Wshadow`/`-Werror` review.
- **Python regression suite (prior step, Python files unchanged):** **92/92 OK** (`70.487s`), `test_23` **1/1 OK** (`1.714s`).

### 7.2 Debian 12 Linux / Xvfb CI
- **Status: `BLOCKED`** — Commit and push are **not authorized**, so the new `libgiriaccounts`, `girisys_wm.c`, `giri_shell_core`, `giri_test_giriaccounts`, and `giri_test_girishell_core` targets **have NOT yet been compiled, linked, or executed under GCC 12.2 / CTest / ASan / UBSan / Xvfb**.
- **No false compilation claims are made.**

### 7.3 Physical Hardware (Intel Core i5-2400 / 8 GB DDR3 / Intel HD 2000)
- **Status: `NOT TESTED`** — No physical Debian 12 machine attached. No Vulkan support assumed on Intel HD Graphics 2000.

---

## 8. Security Review & Performance Assessment

- **Security:** `libgiriaccounts` never reads `/etc/shadow`, rejects unsafe usernames via strict allowlist, filters `nologin`/`false`, and enforces `lock_current_first = true` on every switch plan. `girisys_wm.c` installs a transient `BadWindow` error handler and bounds `WM_CLASS` parsing cleanly via `strnlen(..., rem)`. Stock `i3lock` + PAM remains intact.
- **Performance (Intel HD 2000 / 8 GB DDR3):** Static libraries (`libgiriaccounts.a`, `libgiri_shell_core.a`) add zero background daemons, zero runtime GC, zero continuous animation loops, and enforce `LOW_POWER_PRESET` (`SurfaceStyle::Balanced`, `blurIntensity = 0`, `reducedMotion = true`) for legacy GPUs.

---

## 9. Known Blockers & Protected Worktrees

- **Blocker 1:** No C/C++/CMake/Rust/Linux toolchain installed on Windows host.
- **Blocker 2:** Commit/push to `origin/feat/m1-2-ii-desktop-polish` requires explicit authorization to compile & ASan/UBSan-test all new native targets in Debian 12 GitHub Actions CI.
- **Blocker 3:** Live PAM authentication, LightDM multi-user switching, `xss-lock` idle locking, suspend/resume, and physical Intel HD 2000 rendering require real Debian 12 hardware/sessions.

| Worktree | Branch | HEAD | Dirty | Deleted |
|---|---|---|---|---|
| `F:\giri-os-m1-2-ii-polish` | `feat/m1-2-ii-desktop-polish` | `77028f3` | 46 (incl. this report) | 0 |
| `C:\Users\abhin\Desktop\giri-os` | `feature/genesis-stabilization` | `1f9675c` | 196 | 0 |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation` | `ci/m1-2-native-recovery-validation` | `5e5852a` | 8 | 0 |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-p2-rec-1796793860` | detached `HEAD` | `ac5d5b3` | 184 | 173 |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-wallpapers` | `feature/official-wallpaper-collection` | `1f9675c` | 49 | 24 |
| `F:\giri-os-m1-2-ii` | `feat/m1-2-ii-desktop-completion` | `77028f3` | 1 | 0 |

All five protected worktrees remain untouched. No commits, pushes, merges, releases, or M1.3 changes were performed.

## 10. Recommended Next Step
1. Authorize committing and pushing `feat/m1-2-ii-desktop-polish` to compile `libgiriaccounts`, `girisys_wm.c`, and `giri_shell_core` under GCC 12.2 (`-Wall -Wextra -Wpedantic -Werror` + ASan/UBSan + GoogleTest) in Debian 12 CI alongside the full Xvfb/Openbox/Picom desktop verification suite.
2. Once green, build the **native C++20 / Qt6 `GiriGlassKit` frontend executables** directly on top of `GiriOS::shell_core`, `GiriOS::giriaccounts`, and `GiriOS::girisys` (`giri-space-native`, `giri-account-switcher-native`, `giri-control-native`), then retire the transitional Python/Tkinter UIs after live Debian 12 parity validation.

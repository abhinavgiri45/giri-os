# Giri OS — Lock Screen Circle Removal & Native Authentication UI Report

**Worktree:** `F:\giri-os-m1-2-ii-polish`  
**Branch:** `feat/m1-2-ii-desktop-polish`  
**Base Commit:** `77028f3c731fd67cef659a9eb2162fb3ba710a22` (uncommitted & unpushed)

---

## 1. Exact Root Causes of the Persistent Circle (Verified Evidence)

Three distinct sources produced circular/ring elements on the lock screen and account switcher:

| # | Exact Source | Line Evidence (Before Fix) |
|---|---|---|
| 1 | **`desktop/giri-space/session/giri_lock_ui.py`** | Decorative concentric dial ellipses (`gd.ellipse` lines `441`, `447`), flanking horizontal ticks (`lines 433–437`), `--preview-ring` circle (`lines 454–461, 547–549, 613, 637`), circular avatar halo/ring (`lines 479–489`), radial background glow (`line 303`), and `ring_zone_r` layout metric (`lines 315, 344`). |
| 2 | **`desktop/giri-space/session/giri-lock` (stock `i3lock`)** | Invoked `i3lock -n -c 050811 -e` **without `-u` (`--no-unlock-indicator`)**, causing stock Debian 12 `i3lock` to draw its own built-in circular unlock indicator at `(w/2, h/2)` during typing, verification, and auth errors. |
| 3 | **`native/cpp/giri-shell-core` & `giri_account_switcher.py`** | `LockLayout.hpp:17` / `ShellCore.cpp:349, 370` retained obsolete `ringZoneRadius`; `giri_account_switcher.py:157, 162` drew circular avatar outlines/masks (`d.ellipse`). |

*(Background wallpaper PNGs contained zero lock-ring artifacts.)*

---

## 2. Permanent Fixes Applied (No Hiding Overlays / No Cropping)

1. **`desktop/giri-space/session/giri-lock`:**
   - Added **`-u`** (`--no-unlock-indicator`) to **every** `i3lock` invocation (`-n -u -c 050811 -e [-i "$LOCK_BG_FILE"]`), including styled backdrop, solid `#050811` fallback, and `from-xss` `XSS_SLEEP_LOCK_FD` sleep-lock paths.
   - Prefers native C++20/Qt6 `giri-lock-ui-native --render <tmp.png>` when installed; falls back cleanly to `giri_lock_ui.py`, and always to solid fail-closed `i3lock -n -u -c 050811 -e`.
   - Reports `GIRI_LOCK_INDICATOR_DISABLED=true` in `--verify`.
   - Preserves genuine PAM authentication, empty-password rejection (`-e`), `flock -n` duplicate lock guard, symlink refusal, and Dunst pause/restore privacy trap.
2. **`native/cpp/giri-lock-ui/` *(new native C++20 / Qt6 component)*:**
   - [`CMakeLists.txt`](file:///F:/giri-os-m1-2-ii-polish/native/cpp/giri-lock-ui/CMakeLists.txt) & [`src/main.cpp`](file:///F:/giri-os-m1-2-ii-polish/native/cpp/giri-lock-ui/src/main.cpp), wired into root [`CMakeLists.txt`](file:///F:/giri-os-m1-2-ii-polish/CMakeLists.txt) when `Qt6::Core`/`Qt6::Gui` are found.
   - Uses `GiriOS::shell_core` (`LockLayout.hpp`, `PersonalizationConfig.hpp`), `GiriOS::giriaccounts`, and `GiriOS::girisys`.
   - Zero circles, rings, dials, halos, or elliptical drawing calls anywhere. Minimal rounded-rectangle frosted-glass card, rounded-square identity badge (`r=14`), integrated rectangular password prompt field with accent underline, dynamic accent color, honest battery status, and `--verify` / `--render <png>` modes.
3. **`native/cpp/giri-shell-core/`:**
   - Removed `ringZoneRadius` from [`LockLayout.hpp`](file:///F:/giri-os-m1-2-ii-polish/native/cpp/giri-shell-core/include/girishell/LockLayout.hpp) & [`ShellCore.cpp`](file:///F:/giri-os-m1-2-ii-polish/native/cpp/giri-shell-core/src/ShellCore.cpp); replaced with circle-free rectangular card geometry (`badgeSize`, `badgeRadius`, `promptX0/X1/Y0/Y1`). Updated [`test_girishell_core.cpp`](file:///F:/giri-os-m1-2-ii-polish/native/tests/test_girishell_core.cpp).
4. **Transitional Python Fallbacks Cleaned:**
   - [`desktop/giri-space/session/giri_lock_ui.py`](file:///F:/giri-os-m1-2-ii-polish/desktop/giri-space/session/giri_lock_ui.py): removed all `gd.ellipse`, `--preview-ring`, ticks, dial, halo, and `ring_zone_r`. Retained strictly as fallback until native CI completes.
   - [`desktop/giri-space/session/giri_account_switcher.py`](file:///F:/giri-os-m1-2-ii-polish/desktop/giri-space/session/giri_account_switcher.py): replaced circular avatar masks/outlines with rounded-square squircles matching the lock screen.
5. **Regression Tests ([`test_m1_2_ii_desktop_completion.py`](file:///F:/giri-os-m1-2-ii-polish/tests/test_m1_2_ii_desktop_completion.py)):**
   - `test_19` & `test_23` now assert zero `ellipse` / `preview_ring` / `ring_zone_r` / `drawEllipse` / `ringZoneRadius` across Python and C++20 lock files, `-u` flag on every `giri-lock` call, and zero layout overlap across all 6 resolutions.

---

## 3. Authentication & Security Integrity
- **Retained backend:** Stock Debian 12 `i3lock` + system PAM (`/etc/pam.d/i3lock`).
- **Honest trade-off:** Passing `-u` removes `i3lock`'s built-in circle completely (even while typing or failing auth). No fake custom password textbox or fake `"wrong password"` check was introduced in Python or Qt.
- **Future enhancement:** A native audited C/C++/PAM locker (post-M1.2-II) can display live rectangular text feedback (`"Verifying..."`, `"Authentication failed"`) inside the exact frosted prompt bar without reintroducing circles.

---

## 4. Verification Results (Strictly Separated)

### Executed Locally (Windows Host)
- `py_compile` (`giri_lock_ui.py`, `giri_account_switcher.py`, `test_m1_2_ii_desktop_completion.py`): **PASS**
- `giri_lock_ui.py --verify`: **PASS** (`GIRI_LOCK_UI_OK`)
- `giri_account_switcher.py --verify`: **PASS** (`GIRI_ACCOUNT_SWITCHER_OK`)
- Static C++ brace/paren check (`giri-lock-ui/src/main.cpp`, `LockLayout.hpp`, `ShellCore.cpp`, `test_girishell_core.cpp`): **PASS**
- `test_m1_2_ii_desktop_completion.py`: **23/23 OK** *(re-run after removing comment word `drawEllipse`)*

### Resolution-by-Resolution Circle-Free Previews (Local Windows Renders — NOT Linux Xvfb Screenshots)
All 6 rendered under `F:\giri-os-m1-2-ii-polish-tmp\lock-previews-v4\`; `1920×1080`, `1600×900`, `1280×720`, and `800×600` visually inspected (**zero circles, zero rings, zero clipping/overlap**):
- [`lock-v4-1920x1080.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v4/lock-v4-1920x1080.png)
- [`lock-v4-1600x900.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v4/lock-v4-1600x900.png)
- [`lock-v4-1366x768.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v4/lock-v4-1366x768.png)
- [`lock-v4-1280x720.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v4/lock-v4-1280x720.png)
- [`lock-v4-1024x768.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v4/lock-v4-1024x768.png)
- [`lock-v4-800x600.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v4/lock-v4-800x600.png)

### Blocked / Not Tested (Environment & Authorization)
- **C++20 / Qt6 compilation (`giri-lock-ui-native`, `giri_shell_core`, `libgiriaccounts`, `girisys_wm.c`) & CTest:** **BLOCKED** — no `cmake`/`g++`/`Qt6` toolchain on host; commit/push not authorized to dispatch Debian 12 CI.
- **Live Linux X11 `i3lock -u` verification (typing, wrong password, unlock, suspend/resume, X11 grabs):** **BLOCKED** — requires interactive Debian 12 session.
- **Physical Intel HD 2000 hardware:** **NOT TESTED**.

---

## 5. Protected Worktrees
All five protected worktrees remain untouched. No commits, pushes, merges, or releases were performed.

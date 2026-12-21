# Giri OS — Dock Application Lifecycle & Overlay Separation Report

**Worktree:** `F:\giri-os-m1-2-ii-polish`  
**Branch:** `feat/m1-2-ii-desktop-polish` (base `77028f3c731fd67cef659a9eb2162fb3ba710a22`, uncommitted & unpushed)  
**Artifact Directory:** `F:\giri-os-m1-2-ii-polish-tmp\ui-previews-v5\`

---

## 1. Summary of Changes

Implemented strict separation between **real EWMH application lifecycle state** and **desktop overlay state** inside the existing `508×64`, `r=32` pill Dock without redesigning the Dock layout or removing `OverlayCoordinator`.

### Modified Files (this step)
- [`desktop/giri-space/shell/x11_windows.py`](file:///F:/giri-os-m1-2-ii-polish/desktop/giri-space/shell/x11_windows.py)
  - Queries `_NET_WM_STATE` per client window in `list_windows()`.
  - Populates `"states"`, `"minimized"` (`"_NET_WM_STATE_HIDDEN" in wstates`), and `"active"` (`(wid == active_wid) and (not minimized)`).
  - Adds `minimize_window(wid)` dispatching ICCCM `WM_CHANGE_STATE` (`IconicState = 3`) ClientMessage.
- [`desktop/giri-space/shell/giri_space.py`](file:///F:/giri-os-m1-2-ii-polish/desktop/giri-space/shell/giri_space.py)
  - Added pure module-level helper `classify_dock_app_state(matching_windows)` returning `"closed"`, `"running"`, `"active"`, or `"minimized"` (hidden windows never classify as active or closed).
  - Added `_load_dimmed_shell_icon(filename, size=24, opacity=0.45)` pre-caching dimmed RGBA icons for minimized applications.
  - Separated per-slot state attributes:
    - `slot._app_state`: strictly real EWMH application state (`"closed"|"running"|"active"|"minimized"`).
    - `slot._window_count`: real count of matching X11 windows.
    - `slot._overlay_active`: strictly desktop overlay state (used **only** on `"Giri Launch"` when `overlays.state == "launcher"`).
  - Removed the previous `"coordinated"` highlight applied to `"Giri Control"` when Quick Settings opens. Opening Quick Settings, Launcher, or Session Control never creates or highlights a fake application indicator.
  - Added multi-window aggregation (`_find_matching_windows()`): single Dock icon per application with a subtle secondary `3×3` dot when `_window_count >= 2`.
  - Updated `dock_activate_or_launch()` click policy and `_show_dock_context_menu()` (per-window `[Active]` / `[Minimized]` list, `Minimize`, `Close`).
- [`tests/test_m1_2_ii_desktop_completion.py`](file:///F:/giri-os-m1-2-ii-polish/tests/test_m1_2_ii_desktop_completion.py)
  - Updated `test_15_overlay_coordinator_dock_sync_and_timers` to verify `_app_state` / `_overlay_active` separation and confirm Quick Settings does not highlight `Giri Control`.
  - Added `test_18_dock_app_lifecycle_and_overlay_separation` covering the pure classifier, `x11_windows.py` `_NET_WM_STATE_HIDDEN` / `WM_CHANGE_STATE` integration, closed/running/active/minimized states, minimized→restored, running→closed, multi-window count & focus cycling, overlay transitions preserving real app states, and genuine tracking when a real Control Center X11 window exists.

---

## 2. Four Application States & Overlay Behavior

| State | Visual Presentation (508×64, r=32 pill Dock) | Click Policy |
|---|---|---|
| `closed` | Normal icon, no bottom indicator | Launches installed executable |
| `running` (inactive) | Normal icon, subtle slate pill (`6×3`, `#94a3b8`) beneath | Focuses first non-minimized matching window |
| `active` | Restrained `card_active` backing + electric-cyan bar (`16×3`, `#00d2ff`) beneath | Single window: minimizes (`WM_CHANGE_STATE`); Multi-window: cycles focus to next matching window |
| `minimized` | Dimmed 45%-opacity icon + amber-muted dash (`10×2`, `#f59e0b`) beneath; brightens on hover | Restores & focuses via `_NET_ACTIVE_WINDOW` |
| Multi-window (`count >= 2`) | Secondary `3×3` dot next to the active/running/minimized indicator on the single Dock icon | Cycles on active click; right-click menu lists all windows with status |
| Overlay: Launcher open | Cyan Dock outer rim + rounded cyan-bordered highlight on `Giri Launch`; **zero** running-app bar | Toggles Launcher overlay |
| Overlay: Quick Settings open | Blue Dock outer rim; **`Giri Control` unchanged** (unless a real Control Center window is running) | Toggles Quick Settings overlay |
| Overlay: Session Control open | Muted outer rim; hover cleared; all real app states preserved | Closes on Cancel / Esc / WM delete |

---

## 3. Validation Results

### Executed Locally (Windows Host) — PASS
| Check | Command | Result |
|---|---|---|
| Python syntax check | `py -m py_compile desktop/giri-space/shell/x11_windows.py desktop/giri-space/shell/giri_space.py tests/test_m1_2_ii_desktop_completion.py` | **PASS** (exit 0) |
| Modern profile verify | `py desktop/giri-space/shell/giri_space.py --profile modern --verify` | **PASS** |
| Classic profile verify | `py desktop/giri-space/shell/giri_space.py --profile classic --verify` | **PASS** |
| Full Python test suite | `py -m unittest discover -s tests -v` | **PASS** (`87/87` OK in `25.230s`, including `test_15` and `test_18`) |
| v5 Dock preview capture | `py F:\giri-os-m1-2-ii-polish-tmp\capture_dock_v5.py` | **PASS** (`V5_DOCK_PREVIEWS_OK`) |

### Visual Evidence (Local Windows Tk `PrintWindow` + `SetWindowRgn` — NOT Linux Xvfb CI)
All previews visually inspected:
- [`v5-dock-lifecycle-comparison.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/ui-previews-v5/v5-dock-lifecycle-comparison.png) — 4-row comparison confirming all 4 app states, multi-window dot, and overlay separation.
- [`v5-dock-four-states.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/ui-previews-v5/v5-dock-four-states.png) — Idle Dock: `Giri Files` (`closed`), `Terminal` (`active`, x2 secondary dot), `Text Editor` (`running`), `Images` (`minimized`, dimmed icon + amber dash), `Monitor` (`closed`), `Giri Control` (`closed`).
- [`v5-dock-qs-open-no-fake-settings.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/ui-previews-v5/v5-dock-qs-open-no-fake-settings.png) — Quick Settings open: blue outer rim, **no** fake Settings indicator on `Giri Control`, all running app states preserved.
- [`v5-dock-launcher-overlay.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/ui-previews-v5/v5-dock-launcher-overlay.png) — Launcher open: cyan outer rim, `Giri Launch` overlay ring (no running-app bar), all running app states preserved.

### NOT TESTED (Requires Authorization / Linux Environment)
- Debian 12 GitHub Actions CI (`native-build-test.yml`) — **NOT RUN** (commit/push not authorized).
- Live Linux Xvfb + Openbox + Picom screenshots for all 4 Dock states (including actual Openbox `_NET_WM_STATE_HIDDEN` and `WM_CHANGE_STATE` round-trip).
- Native Linux `libXext` `XShapeCombineMask` rendering, GLX blur vs XRender fallback parity, live `dunstctl`/`nmcli`/`mmcli`/`wpctl`, C++20/Qt6 build/CTest/ASan/UBSan, live PAM `i3lock`, and Intel HD 2000 physical hardware.
- `sh -n` shell syntax check (no POSIX `sh.exe` on host).

---

## 4. Remaining Limitations
- Windows previews validate layout, contrast, dimming, multi-window dots, and overlay separation via Win32 `PrintWindow` + `SetWindowRgn`, **not** real X11/Openbox EWMH messaging or Picom GLX compositing.
- `minimize_window()` sends `WM_CHANGE_STATE` (`IconicState = 3`) to the root window via `XSendEvent` (`SubstructureRedirectMask | SubstructureNotifyMask`), which follows ICCCM 4.1.4 and requires live Openbox verification in Debian 12 CI to confirm round-trip iconification sets `_NET_WM_STATE_HIDDEN` as expected.
- Uncommitted local changes span previous M1.2-II polish tasks plus this Dock lifecycle update; nothing has been committed, pushed, or merged.

---

## 5. Git Status & Protected Worktrees (Read-Only Verified)

| Worktree | Branch | HEAD | Dirty | Deleted |
|---|---|---|---|---|
| `F:\giri-os-m1-2-ii-polish` | `feat/m1-2-ii-desktop-polish` | `77028f3` | 26 (after this report) | 0 |
| `C:\Users\abhin\Desktop\giri-os` | `feature/genesis-stabilization` | `1f9675c` | 196 | 0 |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation` | `ci/m1-2-native-recovery-validation` | `5e5852a` | 8 | 0 |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-p2-rec-1796793860` | detached `HEAD` | `ac5d5b3` | 184 | 173 |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-wallpapers` | `feature/official-wallpaper-collection` | `1f9675c` | 49 | 24 |
| `F:\giri-os-m1-2-ii` | `feat/m1-2-ii-desktop-completion` | `77028f3` | 1 | 0 |

All protected worktrees remain untouched. No commits, pushes, or merges were performed.

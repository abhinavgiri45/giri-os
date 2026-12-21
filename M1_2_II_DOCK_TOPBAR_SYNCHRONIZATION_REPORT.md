# Giri OS — Giri Space Dock Synchronization & Topbar Refinement Report

**Milestone:** M1.2-II Desktop Polish (Overlay Synchronization + Topbar Simplification)  
**Worktree:** `F:\giri-os-m1-2-ii-polish`  
**Branch:** `feat/m1-2-ii-desktop-polish`  
**Base Commit:** `77028f3c731fd67cef659a9eb2162fb3ba710a22`  
**Git State:** Uncommitted, unpushed (awaiting explicit authorization to commit/push for Debian 12 CI)  
**Temp/Evidence Dir:** `F:\giri-os-m1-2-ii-polish-tmp\ui-previews-v3\`

---

## 1. Executive Verdict

| Scope | Verdict | Notes |
|---|---|---|
| **Dock & Overlay Synchronization (`OverlayCoordinator`)** | **PASS** (local unit + Windows Tk `PrintWindow`) / **NOT TESTED** (live Linux Xvfb) | Centralized state machine, generation-guarded timers, mutually exclusive transitions, coordinated Dock capsule rim & slot indicators, zero stale callbacks |
| **Topbar Simplification (`Core`/`Dev`/`Media`/`Game`/`Modern` removed)** | **PASS** (local unit + `1600`/`800` renders) / **NOT TESTED** (live Linux Xvfb) | All five elements and obsolete Topbar references cleanly removed; underlying EWMH workspace switching (`Alt+1..4`/`Ctrl+1..4`) and Modern/Classic profiles preserved |
| **Visual Design & Rounded Pill Geometry (`508×64`, `r=32`)** | **PASS** (local Win32 `SetWindowRgn` + `PrintWindow`) / **NOT TESTED** (`libXext` `XShapeCombineMask` on Linux) | Full semicircular pill ends, 360° unbroken hairline rim, cohesive glass-styled Launcher/QS/Session/Topbar/Dock |
| **Honest Glass / Compositor Reporting (`glx` vs `xrender`)** | **PARTIAL** | Implemented & unit-tested; Tk 8.6 explicitly reported as 24-bit (`tk_window_argb=False`), never falsely claimed ARGB or `FULL GLASS`; live Debian 12 GLX/XRender verification pending CI run |
| **Debian 12 CI / Xvfb / C++20 / CTest / ASan / UBSan** | **NOT TESTED** | Commit/push NOT authorized by this prompt, so remote GitHub Actions could not be dispatched on the modified working tree |
| **Live PAM Lock (`i3lock` / `xss-lock`) & Intel HD 2000 Hardware** | **NOT TESTED** | Requires live Debian 12 session and physical hardware |

**Overall status:** Ready for owner visual inspection and separate authorization to commit/push `feat/m1-2-ii-desktop-polish` for remote Debian 12 CI verification.

---

## 2. Original Dock Synchronization Root Causes

Source-level inspection of `desktop/giri-space/shell/giri_space.py` identified five concrete defects:

1. **Fragmented visibility flags with no central coordinator:** `self.launcher_open`, `self.quick_settings_open`, and a local untracked `dialog` inside `show_session_dialog()` mutated state independently with zero observer notifications.
2. **Untracked `Session Control` dialog:** Opening Launcher or Quick Settings did not close an active `Session Actions` modal; clicking `Power` left Launcher/Quick Settings open behind the modal; closing `Session Actions` via `Cancel`/`<Escape>`/`WM_DELETE_WINDOW` never notified the Dock.
3. **Uncancelled fade-in `after()` animation callbacks:** `_animate_overlay_fade_in()` scheduled 3 `win.after(...)` callbacks only cancelled inside `destroy()`, NOT inside `_withdraw_overlay()` or before starting a new transition—allowing overlapping duplicate animations and stale `-alpha` writes during rapid open/close sequences.
4. **State mutated *after* `_present_overlay()`:** `self.launcher_open = True` ran after mapping/focusing, so callbacks fired during presentation observed stale state (`False`).
5. **No coordinated Dock visual response:** `update_dock_indicators()` only updated `Giri Launch` for `launcher_open` and ignored Quick Settings / Session Control completely.

---

## 3. Implemented Architecture & State Transitions

Added `OverlayCoordinator` inside `desktop/giri-space/shell/giri_space.py`:

- **Valid states:** `"idle"`, `"launcher"`, `"quick_settings"`, `"session"`.
- **Single source of truth:** `launcher_open`, `quick_settings_open`, and `session_open` are now `@property` views over `self.overlays.state`.
- **Generation-guarded timers:** Tracks `anim:{role}` and `sync:{role}` timers per overlay. `_withdraw_overlay()` cancels pending timers and resets `-alpha` to `1.0`. `_animate_overlay_fade_in()` cancels prior animation timers and checks `self.overlays.generation == expected_gen` before every step.
- **Observer (`_on_overlay_state_change`):** Atomically synchronizes Topbar pills (`btn_logo`, `btn_qs`, `btn_power`), Dock capsule border/specular sheen, Dock slot indicators, and X11 stacking on every transition:

| Event | `overlays.state` | Dock Capsule Rim | Dock Slot State | Topbar Trigger |
|---|---|---|---|---|
| Desktop idle | `idle` | Normal `#21365e` + specular sheen | Real running/active EWMH apps only | Normal |
| Launcher opens | `launcher` | Coordinated cyan `#00d2ff` | `Giri Launch` → `active` pill + cyan bar | `Giri` active |
| Launcher closes | `idle` | Normal restored | Restored cleanly | Normal |
| Quick Settings opens | `quick_settings` | Coordinated electric blue `#2563eb` | `Giri Control` → `coordinated` ring (no fake running dot) | `Controls` active |
| Quick Settings closes | `idle` | Normal restored | Restored cleanly | Normal |
| Session Control opens | `session` | Calm muted `#1a2947` (stays visible, no flicker) | Hover cleared; no competing visual grab | `Power` active |
| Session Control closes (`Cancel`/`Esc`/`WM_DELETE_WINDOW`) | `idle` | Normal restored | Restored cleanly | Normal |
| App launches from Launcher | `idle` | Normal restored | EWMH updates running/active app | Normal |
| Resolution changes | unchanged | Redrawn & re-shaped (`r=32`) | Preserved | Geometry updated |

---

## 4. Before / After Topbar Simplification

**Removed completely from `setup_topbar()` (and all obsolete Topbar references cleaned from `refresh_running_windows()`, `switch_space()`, `switch_profile()`):**
1. `Core` workspace pill
2. `Dev` workspace pill
3. `Media` workspace pill
4. `Game` workspace pill (`self.spaces_frame`, `self._ws_holder`, `self._ws_bg_ref`, `self.space_btns`, and left vertical divider)
5. `MODERN` / `CLASSIC` badge (`self.lbl_tier`)

**Preserved functionality:**
- Underlying EWMH 4-workspace system (`self.active_space`, `switch_space(1..4)`, `<Alt-1..4>`, `<Control-1..4>`, `_win_tracker.switch_desktop()`, per-space wallpaper loading, Openbox `<desktops>`).
- Modern / Classic profile switching (`self.profile`, `switch_profile()`, `--profile`, Quick Settings segmented switcher).

**Simplified Topbar (`40px` height):**
- **Left:** `Giri` rounded pill (`giri-mark.png` + `"Giri"`).
- **Center:** Live clock (`Sun Dec 20 • 22:14:13`), truly centered (`place(relx=0.5)`) at `sw >= 880` and packed `expand=True` below `880px`.
- **Right:** Grouped `CPU | RAM | Net` capsule (`Net` hidden at `compact <= 1040`), optional `Bat`, borderless `Vol` pill, `Alerts`, `Controls`, red-tinted `power.png` pill.

---

## 5. Files Modified (`F:\giri-os-m1-2-ii-polish`)

**Modified in this task:**
- `desktop/giri-space/shell/giri_space.py` — added `OverlayCoordinator`, `@property` overlay state accessors, `_on_overlay_state_change()`, `_destroy_session_dialog_widget()`, `close_session_dialog()`, generation-guarded animations/GLX timers, coordinated Dock capsule/slot states, and complete removal of `Core`/`Dev`/`Media`/`Game`/`Modern` from Topbar.
- `tests/test_m1_2_ii_desktop_completion.py` — added `test_15_overlay_coordinator_dock_sync_and_timers` and `test_16_simplified_topbar_contract`.
- `.github/workflows/native-build-test.yml` — updated Step 8 Topbar click coords (`Giri` `49,20`, `Controls` `1838,20`, `Power` `1893,20`), added `xprop-launcher.txt`, `xprop-dock.txt`, and `10b-desktop-shell-session-control.png`, and switched workspace-switch assertion from removed Topbar button to `xdotool key Alt+2` / `Alt+1`.

**Added in this task:**
- `M1_2_II_DOCK_TOPBAR_SYNCHRONIZATION_REPORT.md` — this report.

**Cumulative uncommitted files in worktree (`17` tracked modified, `2110 insertions(+), 645 deletions(-)` vs `77028f3`):**
`.github/workflows/native-build-test.yml`, `branding/wallpapers/giri-os-default-{dark,light}.png` (+ thumbnails, untouched since earlier pass), `desktop/giri-space/session/giri-session`, `desktop/giri-space/shell/giri_space.py`, `native/cpp/giri-glass/{demo/main.cpp,include/giriglass/GlassThemeManager.hpp,src/GlassThemeManager.cpp}`, `scripts/build-iso.sh`, `system/skel/.config/{dunst/dunstrc,openbox/rc.xml,picom/picom-modern.conf}`, `system/skel/.themes/Giri-Elegance/openbox-3/themerc`, `tests/{test_graphics_and_boot_stabilization.py,test_m1_2_ii_desktop_completion.py}`, plus untracked `desktop/giri-space/shell/{giri_ui_tokens.py,icons/}` and reports.

---

## 6. Automated Test Results

| Check | Result | Details |
|---|---|---|
| `py -m py_compile` (tokens, shell, tests) | **PASS** | `rc=0` |
| `giri_space.py --profile modern --verify` | **PASS** | Verified cleanly |
| `giri_space.py --profile classic --verify` | **PASS** | Verified cleanly |
| `quick_search.py --verify` | **PASS** | 13 applications indexed; calculator checks passed |
| XML & YAML parse (`rc.xml`, `menu.xml`, `native-build-test.yml`) | **PASS** | `XML_YAML_OK` |
| `sh -n` syntax checks | **NOT TESTED** | `C:\Program Files\Git\bin\sh.exe` not present on this host |
| `py -m unittest discover -s tests` | **PASS** | **85/85 OK** (`33.798s`, `UNITTEST_RC=0`), including new `test_15` & `test_16` |
| Debian 12 C17/C++20 build, CTest, ASan/UBSan | **NOT TESTED** | Commit/push not authorized; requires remote GitHub Actions |
| Live Xvfb + Openbox + Picom GLX/XRender (`00`–`12`, `09b`, `09c`, `10b`) | **NOT TESTED** | Commit/push not authorized; requires remote GitHub Actions |
| Live Dunst 1.9 daemon | **NOT TESTED** | Requires Linux CI session |
| Live PAM lock/unlock (`i3lock` / `xss-lock`) | **NOT TESTED** | Requires real Debian 12 session (`--verify` does NOT prove PAM) |
| Physical hardware / Intel HD 2000 | **NOT TESTED** | No physical target hardware |

---

## 7. GLX & XRender Glass Reporting

- `get_compositor_state()` probes real `_NET_WM_CM_S0` ownership, `_GIRI_COMPOSITOR_BACKEND` root property, and `XMatchVisualInfo(depth=32)`.
- Explicitly reports **`tk_window_argb=False`** (Tkinter 8.6 uses a 24-bit TrueColor visual; only native Qt6 `GiriGlassKit` `GlassWindow` uses 32-bit ARGB).
- **GLX active (`backend == "glx"`):** clears `_GIRI_GLASS_NO_BLUR`, letting Picom `opacity-rule` (`82%`–`88%`) + `dual_kawase` blur apply over genuine `XShapeCombineMask` silhouettes.
- **XRender fallback (`backend == "xrender"`):** sets `_GIRI_GLASS_NO_BLUR=1`, displays `"XRender Fallback (No Blur)"` honestly, and never advertises `"FULL GLASS"`.

---

## 8. Local Windows Tk Screenshot Index (NOT Linux Xvfb Screenshots)

All captures rendered offscreen via Win32 `PrintWindow` + real Win32 `SetWindowRgn` in `F:\giri-os-m1-2-ii-polish-tmp\ui-previews-v3\` (zero screen grabs; representative sample telemetry/app entries injected strictly in the preview script):

| File | Size | Resolution | Shows |
|---|---:|---:|---|
| `v3-topbar-simplified-1600.png` | `7,895 B` | `1600×40` | Simplified Topbar (zero `Core`/`Dev`/`Media`/`Game`/`Modern`) |
| `v3-topbar-launcher-active.png` | `8,146 B` | `1600×40` | Topbar `Giri` pill highlighted while Launcher open |
| `v3-topbar-narrow-800.png` | — | `800×40` | Compact narrow Topbar (`Net` hidden, zero overlap/clipping) |
| `v3-dock-idle.png` | `9,213 B` | `508×64` | Normal `r=32` pill Dock |
| `v3-dock-launcher-open.png` | `10,633 B` | `508×64` | Cyan coordinated rim + `Giri Launch` active pill |
| `v3-dock-quick-settings.png` | `10,529 B` | `508×64` | Electric-blue coordinated rim + `Giri Control` ring |
| `v3-dock-session-open.png` | `8,965 B` | `508×64` | Calm muted rim during `Session Control` modal |
| `v3-launcher.png` | `34,107 B` | `640×460` | Centered floating 4×3 Giri Launcher |
| `v3-quick-settings.png` | `28,415 B` | `364×532` | Full Quick Settings (all footer buttons crisp) |
| `v3-session-control.png` | `11,783 B` | `368×316` | Rounded `Session Control` modal |
| `v3-layout-clean-desktop.png` | `1,275,010 B` | `1600×900` | Simplified Topbar + idle pill Dock |
| `v3-layout-launcher-synced.png` | `1,006,749 B` | `1600×900` | Launcher open centered above cyan-coordinated Dock |
| `v3-layout-qs-synced.png` | `1,172,483 B` | `1600×900` | Quick Settings open with blue-coordinated Dock |
| `v3-layout-session-synced.png` | `1,179,047 B` | `1600×900` | Session Control modal with calm coordinated Dock |

*Linux Xvfb screenshots (`00`–`12`, `09b`, `09c`, `10b`) and `xwininfo`/`xprop` outputs are wired in `.github/workflows/native-build-test.yml` and pending remote CI authorization.*

---

## 9. Responsive Geometry Results

Verified across all 6 target resolutions (prior run + unchanged geometry helpers):

| Resolution | Dock (`508×64`) | Launcher (`640×460`, centered above Dock) | Quick Settings (`364×532`) | Topbar (`40px`) |
|---|---|---|---|---|
| `1920×1080` | `(508, 64, 706, 1002)` | `(640, 460, 640, 528)` | `(364, 532, 1536, 44)` | `(1920, 40, 0, 0)` |
| `1600×900` | `(508, 64, 546, 822)` | `(640, 460, 480, 348)` | `(364, 532, 1216, 44)` | `(1600, 40, 0, 0)` |
| `1366×768` | `(508, 64, 429, 690)` | `(640, 460, 363, 216)` | `(364, 532, 982, 44)` | `(1366, 40, 0, 0)` |
| `1280×720` | `(508, 64, 386, 642)` | `(640, 460, 320, 168)` | `(364, 532, 896, 44)` | `(1280, 40, 0, 0)` |
| `1024×768` | `(508, 64, 258, 690)` | `(640, 460, 192, 216)` | `(364, 532, 640, 44)` | `(1024, 40, 0, 0)` |
| `800×600` | `(508, 64, 146, 522)` | `(640, 456, 80, 52)` | `(364, 532, 416, 44)` | `(800, 40, 0, 0)` |

---

## 10. Known Defects & Remaining Acceptance Blockers

1. **No Linux CI run on these uncommitted edits yet** — must authorize commit + push to `origin/feat/m1-2-ii-desktop-polish` to verify `libXext` `XShapeCombineMask`, Picom `dual_kawase` blur behind `82%`–`88%` windows, Openbox Launcher placement (`X=640, Y=528`), `Alt+2` workspace switching, `Session Actions` `<decor>no</decor>`, Dunst 1.9, GCC/Qt6 compile (`CompositorBackend`), and Step 9 `xrender-fallback`.
2. **POSIX `sh -n` not run locally** (`Git\bin\sh.exe` unavailable on host).
3. **Live PAM `i3lock`/`xss-lock` authentication & physical Intel HD 2000 validation** remain untested.
4. **Pre-existing non-shell test side effect:** `test_27` / `test_phase1_welcome` write `C:\Users\abhin/.config/giri\user-setup.json`. Left untouched to avoid unrelated scope changes.

---

## 11. Protected Worktree Verification (Read-Only)

| Worktree | Branch | HEAD | Dirty | Deleted |
|---|---|---|---:|---:|
| `C:\Users\abhin\Desktop\giri-os` | `feature/genesis-stabilization` | `1f9675c` | `196` | `0` |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation` | `ci/m1-2-native-recovery-validation` | `5e5852a` | `8` | `0` |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-p2-rec-1796793860` | detached `HEAD` | `ac5d5b3` | `184` | `173` |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-wallpapers` | `feature/official-wallpaper-collection` | `1f9675c` | `49` | `24` |
| `F:\giri-os-m1-2-ii` | `feat/m1-2-ii-desktop-completion` | `77028f3` | `1` | `0` |

All five protected worktrees remain byte-for-byte unchanged.

---

**Stopped awaiting explicit approval** before committing, pushing, running remote Debian 12 CI, merging, or starting M1.3.

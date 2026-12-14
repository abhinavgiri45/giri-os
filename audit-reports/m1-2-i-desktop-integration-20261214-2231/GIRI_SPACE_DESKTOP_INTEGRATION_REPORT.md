# GIRI OS M1.2-I — Giri Space Genuine Desktop Integration Report

- **Generated:** 2026-12-14 22:31 IST
- **Repository:** `https://github.com/abhinavgiri45/giri-os`
- **Authorized Worktree:** `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation`
- **Branch:** `ci/m1-2-native-recovery-validation`
- **Starting / Current Unmodified HEAD:** `685424c6d39291c48b5039a093fa43e72173b5c9` *(uncommitted local changes per Section 8 & Section 11 no-commit/no-push boundary)*

---

## A. Executive Verdict

**`CONDITIONALLY ACCEPTED`**

Genuine X11/EWMH desktop, panel, floating dock, overlay stacking, resolution adaptation, Openbox startup synchronization, Picom 9.1 post-map GLX synchronization, Python unit/mock tests (`69/69`), and expanded CI workflow checks have been implemented and verified locally. However, **remote Debian 12 Xvfb/Openbox/Picom CI validation of these new uncommitted edits has NOT YET EXECUTED** because committing and pushing are withheld per Section 8 / Section 11 awaiting explicit user approval.

---

## B. Architecture Before and After

### Before (`685424c6`)
- `GiriSpaceDesktop(tk.Tk)` mapped as a single ordinary `_NET_WM_WINDOW_TYPE_NORMAL` application window.
- Openbox decorated it with a `22 px` titlebar (`y=0..21`).
- `self.topbar`, `self.dock_frame`, `self.launcher_frame`, and `self.qs_frame` were child `tk.Frame` widgets placed inside `GiriSpaceDesktop`.
- No X11/EWMH properties (`_NET_WM_WINDOW_TYPE_DESKTOP`, `_NET_WM_WINDOW_TYPE_DOCK`, `_NET_WM_STRUT_PARTIAL`, `_NET_WM_STATE_BELOW`) were set.
- Under Picom 9.1 `--experimental-backends` + Mesa `llvmpipe` (Xvfb), missing post-map `ConfigureNotify` left the Tkinter client interior blank over `desktop_backdrop` (`diff_pct=0.0`, `distinct=3` in run `49337406517`).

### After (Uncommitted Working Tree)
- **Desktop Background (`GiriSpaceDesktop(tk.Tk)`, `"Giri Space — Desktop Environment"`):** Withdraws prior to map, realizes Tk wrapper X11 IDs via pure-ctypes `_X11EwmhHelper`, sets `_NET_WM_WINDOW_TYPE = _NET_WM_WINDOW_TYPE_DESKTOP`, `_NET_WM_STATE = [_NET_WM_STATE_BELOW, _NET_WM_STATE_SKIP_TASKBAR, _NET_WM_STATE_SKIP_PAGER]`, `_NET_WM_DESKTOP = 0xFFFFFFFF`, `_NET_WM_PID`, and `_MOTIF_WM_HINTS = [2, 0, 0, 0, 0]`, then maps `sw x sh + 0 + 0`, enforces `XLowerWindow` + `_NET_WM_STATE_BELOW`, and triggers one-shot post-map GLX sync (`_schedule_glx_post_map_sync`).
- **Top Bar (`tk.Toplevel` -> `self.topbar_win`, `"Giri Top Bar"`):** Independent `_NET_WM_WINDOW_TYPE_DOCK` panel at `sw x 38 + 0 + 0` with `_NET_WM_STRUT` / `_NET_WM_STRUT_PARTIAL` reserving top `38 px` (`top_end_x = sw - 1`) without stealing focus (`takefocus=0`).
- **Floating Dock (`tk.Toplevel` -> `self.dock_win`, `"Giri Floating Dock"`):** Independent `_NET_WM_WINDOW_TYPE_DOCK` floating dock (`460x58` centered horizontally near bottom), with `_NET_WM_STRUT` / `_NET_WM_STRUT_PARTIAL` explicitly deleted so it stays visually floating and reserves zero bottom taskbar space.
- **Launcher & Quick Settings (`self.launcher_win`, `self.qs_win`):** Independent undecorated `tk.Toplevel` overlays (`_NET_WM_WINDOW_TYPE_DIALOG`, `_MOTIF_WM_HINTS` `decorations=0`, `_NET_WM_STATE_ABOVE`, `SKIP_TASKBAR`, `SKIP_PAGER`, no `WM_TRANSIENT_FOR` to desktop so they stack cleanly above apps and receive keyboard/mouse input), clearing `_glx_synced_wid` on `withdraw()` so reopening re-syncs with Picom.
- **Resolution & Recovery:** `<Configure>` on desktop runs `sync_layout_to_screen()` (skipping `_nudge_in_progress`), updating wallpaper, panel geometries, and topbar `_NET_WM_STRUT_PARTIAL`. `desktop/giri-space/session/giri-session` waits up to `2s` for `_NET_SUPPORTING_WM_CHECK` after launching `openbox --sm-disable &` before launching `giri_space.py`.

---

## C. Changed Files (`+1013 / -162` uncommitted)

| File | Purpose |
|---|---|
| `desktop/giri-space/shell/giri_space.py` | `_X11EwmhHelper` (pre-map client resolution, EWMH types/states/struts, Motif hints, stacking, XSync), separated `topbar_win`, `dock_win`, `launcher_win`, `qs_win`, one-shot GLX post-map sync (`_schedule_glx_post_map_sync`), dynamic resolution layout, clean timer/overlay teardown. |
| `desktop/giri-space/session/giri-session` | Bounded `_NET_SUPPORTING_WM_CHECK` readiness wait after starting Openbox before shell launch while preserving compositor-only and fail-safe recovery paths. |
| `tests/test_graphics_and_boot_stabilization.py` | Added `test_19_giri_space_desktop_ewmh_surfaces_and_sync` testing surface separation, multi-resolution geometry, Launcher/QuickSettings lifecycle, and mocked X11/EWMH properties/struts/stacking. |
| `.github/workflows/native-build-test.yml` | Expanded Step 8 to verify EWMH desktop/dock/strut properties, zero Openbox titlebar (`Y: 0`, `1920x1080`), application window stacking & focus (`giri-glass-demo` above desktop), no checkerboard bleed-through, Launcher interactive keyboard typing + `<Escape>` dismissal, and clean orphan-free exit. |

*(No custom `system/skel/.config/openbox/rc.xml` was needed because Openbox honors `_NET_WM_WINDOW_TYPE_DESKTOP`, `_NET_WM_WINDOW_TYPE_DOCK`, and `_MOTIF_WM_HINTS` `decorations=0` natively on stock config.)*

---

## D, E, F, G. Verification Scope Matrix (Local vs Pending CI)

| Area | Local Evidence Verified | Pending Remote Debian 12 CI Evidence |
|---|---|---|
| **Desktop & EWMH (`desktop`, `topbar`, `dock`)** | `test_19_giri_space_desktop_ewmh_surfaces_and_sync` verified mocked `_NET_WM_WINDOW_TYPE_DESKTOP`, `DOCK`, top-only `_NET_WM_STRUT_PARTIAL`, deleted Dock struts, `BELOW` / `XLowerWindow`, `ABOVE` / `XRaiseWindow`, and resolution repositioning (`1920x1080` & `800x600`). | Live Xvfb/Openbox `xprop`, `xwininfo`, `_NET_CLIENT_LIST_STACKING`, and `_NET_ACTIVE_WINDOW` checks in `.github/workflows/native-build-test.yml` (awaiting commit+push). |
| **Dock, Launcher & Quick Settings** | `GiriSpaceDesktop` verified separated `Toplevel` windows, `toggle_launcher()`, `filter_apps()`, `toggle_quick_settings()`, `close_all_overlays()`, and `--verify` (`classic` & `modern`). | Live `08-desktop-shell-dock.png`, `09-desktop-shell-launcher.png`, `xdotool type`, and `<Escape>` checks (awaiting commit+push). |
| **Picom GLX & XRender / Recovery** | Baseline run [`49337406517`](https://github.com/abhinavgiri45/giri-os/actions/runs/49337406517) already proved `00`–`06`, XRender `03`, and `GlassWindow` GLX `01`/`02`/`05`/`06` pass; `giri-session` Openbox sync & recovery policy verified by Python tests. | Full rerun with updated `giri_space.py` under `picom-modern.conf` plus Step 9 `07-compositor-recovery-fallback.png` (awaiting commit+push). |

---

## H. Exact Local Test & Command Results

| Check | Result |
|---|---|
| `yaml.safe_load` on `.github/workflows/native-build-test.yml` | **PASS** (`YAML_OK`) |
| `py -m py_compile desktop/giri-space/shell/giri_space.py tests/test_graphics_and_boot_stabilization.py` | **PASS** (`exit 0`) |
| `py desktop/giri-space/shell/giri_space.py --verify --profile classic` & `--profile modern` | **PASS** (`exit 0` both profiles) |
| `py -m unittest discover -s tests -v` | **PASS — 69 / 69 tests in `18.826s`** (`test_giri_suite`: 37, `test_graphics_and_boot_stabilization`: 20, `test_phase1_welcome`: 12) |
| Post-EOL-normalization rerun `py -m unittest tests.test_graphics_and_boot_stabilization tests.test_giri_suite` | **PASS — 57 / 57 tests in `16.826s`** |
| Debian 12 CMake / CTest / ASan / Xvfb / Openbox / Picom (`49337406517` prior to this patch) | **NOT RUN ON NEW PATCH** *(withheld pending commit & push authorization)* |
| Physical Intel HD Graphics 2000 & VirtualBox ISO boot | **NOT RUN** |

---

## I & J. Screenshots, Baseline Evidence & Remaining Defects
- **Preserved Prior CI Captures (`49337406517`, `685424c6`):** `C:\Users\abhin\.gemini\antigravity\brain\2c3a2295-0cc9-4bb2-8436-e996fc3279f4\scratch\ci-artifacts-49337406517\giri-os-phase2-bookworm-evidence\` (`00`–`06` passing; pre-patch `08` failed prior to this fix).
- **Remaining Unverified Gap:** Remote Debian 12 CI execution of the new `giri_space.py`, `giri-session`, and workflow Step 8 stacking/EWMH assertions cannot execute until commit & push are authorized; physical Intel HD 2000 hardware & VirtualBox ISO boot remain unverified.

---

## K. Git State & Protected Worktree Audit (No Commit / No Push)

| Worktree | Branch | HEAD Commit | Status | Integrity |
|---|---|---|---|---|
| `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation` | `ci/m1-2-native-recovery-validation` | `685424c6d39291c48b5039a093fa43e72173b5c9` | 5 (`M .github/workflows/native-build-test.yml`, `M desktop/giri-space/session/giri-session`, `M desktop/giri-space/shell/giri_space.py`, `M tests/test_graphics_and_boot_stabilization.py`, `?? audit-reports/`) | **UNCOMMITTED / NO PUSH** |
| `C:\Users\abhin\Desktop\giri-os` (Main) | `feature/genesis-stabilization` | `1f9675c67584ab87087aa63ac19b59e033d1fc1c` | `196` | **UNTOUCHED** |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-p2-rec-1796793860` (Recovery) | detached | `ac5d5b39ee554cf6145629d4e4455ed6f29aa8bc` | `11` | **UNTOUCHED** |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-wallpapers` (Wallpaper) | `feature/official-wallpaper-collection` | `1f9675c67584ab87087aa63ac19b59e033d1fc1c` | `49` | **UNTOUCHED** |

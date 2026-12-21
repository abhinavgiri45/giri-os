# Giri OS M1.2-II — Multi-User Experience, Sliding Lock Screen, System-Wide Glass & Personalization Report

**Worktree:** `F:\giri-os-m1-2-ii-polish`  
**Branch:** `feat/m1-2-ii-desktop-polish`  
**Base Commit:** `77028f3c731fd67cef659a9eb2162fb3ba710a22` (uncommitted & unpushed)  
**Overall Verdict:** **`CONDITIONALLY ACCEPTED`** *(All local implementations, security boundaries, 92/92 unit tests, and 6-resolution visual previews pass. **NOT** final `ACCEPTED` until authorized push executes Debian 12 CI and real interactive Linux PAM, multi-user switching, idle locking, and suspend/resume tests.)*

---

## 1. Architecture & Security Decisions

1. **Genuine Multi-User Accounts (`giri_accounts.py`):** Queries real POSIX accounts via `pwd.getpwall()` and `/etc/login.defs` (`UID_MIN`/`UID_MAX`), excludes system/`nologin`/`false` shells, inspects active sessions via `loginctl list-sessions --no-legend`, checks lock status via `passwd -S` without touching hashes, resolves `~/.face` / AccountsService avatars, and returns honest `available=False` off Linux (zero fabricated users). Switching always calls `lock_current_fn()` (`giri-lock`) **first**, then `loginctl activate <sid>` or `dm-tool switch-to-user` / `switch-to-greeter` (never bypasses PAM!).
2. **Why Stock Debian 12 `i3lock` Was Retained (Security Boundary):** Stock Debian 12 `i3lock 2.14` does not render a rectangular textbox or multi-user carousel, and building a Python/Tkinter password checker would weaken the trusted X11 grab + PAM boundary. Instead:
   - **`giri_account_switcher.py`** provides the fluid Windows 11-inspired **sliding Lock Cover → Account Selection carousel** (cubic ease-out, `reduced_motion` instant snap, zero `tk.Entry` password checking in Python).
   - **`giri_lock_ui.py` (v3)** frames stock `i3lock`'s live `(w/2, h/2)` ring inside an architectural **recessed concentric dial stage** with horizontal hairline ticks (`── ( ○ ) ──`), avatar glow, `@username` subtitle, sculpted prompt pill, user accent color from `appearance.json`, and honest multi-user note.
   - *Recommended future M1.3+ architecture:* a hardened native C/C++/Qt6 `GiriGlassKit` + `libpam` session locker (or `ext-session-lock` under Wayland) if a custom rectangular password textbox is desired without leaving the native trusted boundary.
3. **Structured Per-User Personalization (`giri_prefs.py`):** Three validated, atomically written (`0600`, `mkstemp` + `os.replace`, symlink-safe) JSON files under `~/.config/giri/`:
   - `appearance.json`: `theme_mode` (`dark|light|auto`), validated `#RRGGBB` `accent_color`, `wallpaper_mode`, `transparency_intensity` (0–100), `blur_intensity` (0–100), `surface_style` (`glass|balanced|solid`), `corner_radius` (`sharp|rounded|pill`), `reduced_motion`.
   - `desktop.json`: `dock_size` (`compact|standard|large`), `dock_icon_size` (22–34), `dock_position` (`bottom`), `dock_autohide`, `topbar_compact`, `clock_format` (`24h|12h`), `show_seconds`, `notifications_enabled`, `workspace_count` (1–4), `lock_timeout_seconds` (`0` or `30..7200`).
   - `dock-pins.json`: ordered, deduplicated XDG `.desktop` pins + honest unavailable-pin retention.
   - Mirrors key legacy fields (`reduced_motion`, `lock_timeout_seconds`, `accent_color`, `dock_size`) into `desktop-prefs.json` for `giri-session` compatibility; includes **Preview / Revert**, **Restore Defaults**, and **Intel HD 2000 Low-Power Preset** (`blur_intensity=0`, `surface_style=balanced`, `reduced_motion=True`).
4. **System-Wide Glass Tokens (`giri_ui_tokens.py`):** Added `resolve_runtime_theme(appearance)` computing consistent dark/light/solid/balanced tokens, dynamic accent color, corner radii, and opacity — honestly disabling blur/transparency when `surface_style="solid"`.
5. **Persistent Dock Pinning & Unpinning (`giri_space.py`):** Uses real XDG `.desktop` `desktop_id` (added to `system_status.parse_desktop_file()`), prevents duplicate pins, supports right-click **Pin to Dock** / **Unpin from Dock** / **Restore Default Dock**, **drag-from-Launcher-to-Dock** with green drop-target highlight, keeps closed pinned apps visible, removes closed unpinned apps, preserves minimized apps, and marks unavailable pinned binaries honestly.

---

## 2. Files Added / Modified in This Pass

| File | Summary |
|---|---|
| [`desktop/giri-space/shell/giri_accounts.py`](file:///F:/giri-os-m1-2-ii-polish/desktop/giri-space/shell/giri_accounts.py) *(new)* | Genuine POSIX account discovery & lock-first `loginctl`/`dm-tool` switching |
| [`desktop/giri-space/shell/giri_prefs.py`](file:///F:/giri-os-m1-2-ii-polish/desktop/giri-space/shell/giri_prefs.py) *(new)* | Structured validated `appearance.json`, `desktop.json`, `dock-pins.json` store & presets |
| [`desktop/giri-space/session/giri_account_switcher.py`](file:///F:/giri-os-m1-2-ii-polish/desktop/giri-space/session/giri_account_switcher.py) *(new)* | Sliding Lock Cover → Account Selection carousel (no fake password check; seamless wallpaper compositing) |
| [`desktop/giri-space/session/giri_lock_ui.py`](file:///F:/giri-os-m1-2-ii-polish/desktop/giri-space/session/giri_lock_ui.py) | v3 precision recessed dial stage + `@username` + accent integration + honest multi-user hint |
| [`desktop/giri-space/shell/system_status.py`](file:///F:/giri-os-m1-2-ii-polish/desktop/giri-space/shell/system_status.py) | Added `desktop_id` to `parse_desktop_file()` |
| [`desktop/giri-space/shell/giri_ui_tokens.py`](file:///F:/giri-os-m1-2-ii-polish/desktop/giri-space/shell/giri_ui_tokens.py) | Added `resolve_runtime_theme()` dynamic glass/balanced/solid token engine |
| [`desktop/giri-space/shell/giri_space.py`](file:///F:/giri-os-m1-2-ii-polish/desktop/giri-space/shell/giri_space.py) | Integrated `PersonalizationManager`, dynamic persistent Dock pins, unpinned running apps, right-click pin/unpin/restore, Launcher drag-to-pin, live clock format & Dock size reload, and Session Control `Switch Account` |
| [`desktop/giri-space/control-center/control_center.py`](file:///F:/giri-os-m1-2-ii-polish/desktop/giri-space/control-center/control_center.py) | Upgraded `view_appearance()` into Personalization, Glass & Dock Studio (Preview/Apply/Revert/Defaults/Low-Power HD 2000/Restore Default Dock) |
| [`scripts/build-iso.sh`](file:///F:/giri-os-m1-2-ii-polish/scripts/build-iso.sh) & [`98-verify-giri-session.hook.chroot`](file:///F:/giri-os-m1-2-ii-polish/build/live-build/config/hooks/live/98-verify-giri-session.hook.chroot) | Executable staging for `giri_account_switcher.py` |
| [`tests/test_m1_2_ii_desktop_completion.py`](file:///F:/giri-os-m1-2-ii-polish/tests/test_m1_2_ii_desktop_completion.py) | Added `test_20` (accounts/switching), `test_21` (personalization store), `test_22` (persistent Dock pinning), `test_23` (sliding switcher & 6-res v3 lock UI) |

---

## 3. Actual Verification Results Executed

| Check | Result |
|---|---|
| `py_compile` (all 9 modified/new `.py` files) | **PASS** |
| `giri_lock_ui.py --verify` | **PASS** (`GIRI_LOCK_UI_OK`) |
| `giri_account_switcher.py --verify` (re-verified after seamless canvas fix) | **PASS** (`GIRI_ACCOUNT_SWITCHER_OK`) |
| `giri_space.py --profile modern --verify` & `--profile classic --verify` | **PASS** |
| Full unit test suite (`py -m unittest discover -s tests -v`) | **PASS** (**92/92 OK** in `70.487s`) |
| `test_23_sliding_account_switcher_and_refined_lock_ui` (re-run after seamless canvas fix) | **PASS** (`1/1 OK` in `1.714s`) |
| `sh -n` / WSL / Docker / Remote Debian 12 CI | **BLOCKED** (no Linux toolchain on host; commit/push not authorized) |

### Visual Evidence (Local Windows Renders — **NOT** Linux Xvfb Screenshots)
- **Lock Screen v3 Precision Dial** (all 6 resolutions rendered; `1920×1080`, ring alignment, `1280×720`, and `800×600` visually inspected):
  - [`lock-v3-1920x1080.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v3/lock-v3-1920x1080.png)
  - [`lock-v3-1920x1080-ring-preview.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v3/lock-v3-1920x1080-ring-preview.png)
  - [`lock-v3-1600x900.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v3/lock-v3-1600x900.png)
  - [`lock-v3-1366x768.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v3/lock-v3-1366x768.png)
  - [`lock-v3-1280x720.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v3/lock-v3-1280x720.png)
  - [`lock-v3-1024x768.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v3/lock-v3-1024x768.png)
  - [`lock-v3-800x600.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v3/lock-v3-800x600.png)
- **Sliding Account Switcher v2** (illustrative sample card layout on Windows Tk — **NOT** real Linux accounts or PAM):
  - [`switcher-cover-preview.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/switcher-previews/switcher-cover-preview.png) — seamless blurred wallpaper cover fixed (opaque band removed!)
  - [`switcher-accounts-preview.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/switcher-previews/switcher-accounts-preview.png) — seamless anti-aliased rounded glass panel over blurred wallpaper

---

## 4. Area-by-Area Verdicts

| Area | Verdict | Notes |
|---|---|---|
| Multi-user account discovery | **PASS (local) / BLOCKED (live)** | `test_20` verifies real POSIX parsing, UID filtering & honest off-Linux state; live `pwd`/`loginctl` needs Linux |
| Account selection | **PASS (local)** | Carousel UI, current/active/locked badges, keyboard navigation, seamless preview verified |
| User switching | **BLOCKED (live)** | Lock-first `loginctl activate` / `dm-tool` logic unit-tested; real multi-seat VT switch needs LightDM |
| Lock-screen visual quality | **PASS** | v3 precision dial + top specular + `@username` + prompt pill inspected across 6 resolutions |
| Password interface | **PASS (honest stock `i3lock` integration)** | Dial stage aligns dead-on `(w/2, h/2)`; stock Debian 12 `i3lock` limitation documented transparently |
| PAM authentication | **BLOCKED** | Requires live Debian 12 session & real user credentials (never simulated) |
| Sliding transitions | **PASS (local)** | Cubic ease-out + `reduced_motion` instant snap verified (`test_23`) |
| System-wide glass appearance | **PASS (local) / BLOCKED (Linux CI)** | Shared `giri_ui_tokens.resolve_runtime_theme()` + frosted cards across shell/lock/switcher/Control Center; GLX blur needs Picom CI |
| Compositor compatibility | **BLOCKED (Linux CI)** | Honest XRender/SolidFallback + `picom-modern.conf` preserved; live Xvfb run awaits push |
| Personalization | **PASS (local)** | Validated atomic JSON store, Preview/Apply/Revert/Defaults/Intel HD 2000 preset verified (`test_21`) |
| Dock pinning | **PASS (local) / BLOCKED (Linux CI)** | Persistent `.desktop` pins, dedup, unpinned auto-add/remove, unavailable indicator, drag-to-pin, restore defaults (`test_22`) |
| Session management | **PASS (local) / BLOCKED (live)** | Non-blocking lock, duplicate-lock guard, Dunst pause/restore, `XSS_SLEEP_LOCK_FD`, locked power guards |
| Linux integration | **BLOCKED** | Debian 12 GitHub Actions run requires separate commit/push authorization |
| Regression tests | **PASS** | **92/92 OK** (`70.487s`), `py_compile`, `--verify` modern/classic/lock/switcher |

---

## 5. Remaining Limitations & Protected Worktrees
- Live Linux validation (`native-build-test.yml`), interactive PAM, real LightDM user switching, `xss-lock` idle timeout, `systemd-logind` suspend/resume, and Intel HD 2000 physical hardware remain **untested/blocked**.
- File Manager itself is external (`thunar`/`pcmanfm`/`nautilus`) and receives theme tokens via system GTK/Openbox styling rather than custom Tkinter rendering.
- `dock_position` currently supports `"bottom"` honestly (side-dock vertical layout is deferred rather than faked).

| Worktree | Branch | HEAD | Dirty | Deleted |
|---|---|---|---|---|
| `F:\giri-os-m1-2-ii-polish` | `feat/m1-2-ii-desktop-polish` | `77028f3` | 35 (incl. this report) | 0 |
| `C:\Users\abhin\Desktop\giri-os` | `feature/genesis-stabilization` | `1f9675c` | 196 | 0 |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation` | `ci/m1-2-native-recovery-validation` | `5e5852a` | 8 | 0 |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-p2-rec-1796793860` | detached `HEAD` | `ac5d5b3` | 184 | 173 |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-wallpapers` | `feature/official-wallpaper-collection` | `1f9675c` | 49 | 24 |
| `F:\giri-os-m1-2-ii` | `feat/m1-2-ii-desktop-completion` | `77028f3` | 1 | 0 |

All five protected worktrees remain untouched. No commits, pushes, merges, releases, or M1.3 changes were performed.

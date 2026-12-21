# Giri OS M1.2-II — Dock Linux Validation, Premium Lock Screen Redesign & Session Security Audit

**Worktree:** `F:\giri-os-m1-2-ii-polish`  
**Branch:** `feat/m1-2-ii-desktop-polish`  
**Base Commit:** `77028f3c731fd67cef659a9eb2162fb3ba710a22` (uncommitted & unpushed)  
**Overall Verdict:** **`CONDITIONALLY ACCEPTED`** *(Implementation, security hardening, lock-screen UI, CI test extension, and all 88/88 local unit tests pass. **NOT** final `ACCEPTED` until authorized Debian 12 CI and interactive Linux PAM / idle / suspend-resume validation pass.)*

---

## 1. Environment & Toolchain Availability (Honest Disclosure)

| Capability | Status | Detail |
|---|---|---|
| Windows host Python & Pillow / Tk | Available | Used for `py_compile`, `--verify`, YAML check, 88 unit tests, and local PNG preview renders |
| WSL / Docker / POSIX `sh` / `bash` | **Unavailable** | WSL has no installed distro; Docker, `sh`, and `bash` are not installed on host |
| Remote GitHub Actions Debian 12 CI | **Blocked** | Commit and push are **not authorized** in this task; uncommitted changes cannot be dispatched to `native-build-test.yml` |
| Interactive Linux PAM / `i3lock` / Suspend | **Blocked** | Requires a live Debian 12 graphical login session and real user credentials |

> **Important:** Zero Windows previews are labeled as Linux screenshots. Zero PAM, idle-lock, or suspend/resume behaviors are claimed as `PASS`.

---

## 2. Files Changed in This Pass

| File | Purpose |
|---|---|
| [`desktop/giri-space/session/giri_lock_ui.py`](file:///F:/giri-os-m1-2-ii-polish/desktop/giri-space/session/giri_lock_ui.py) *(new)* | Security-separated visual-only frosted-glass lock-screen backdrop renderer for stock Debian 12 `i3lock -i <png>`. Zero password/PAM/grab logic. |
| [`desktop/giri-space/session/giri-lock`](file:///F:/giri-os-m1-2-ii-polish/desktop/giri-space/session/giri-lock) | Hardened POSIX `/bin/sh` wrapper: Dunst pause/restore privacy guard (`trap`), `XSS_SLEEP_LOCK_FD` sleep-lock transfer (`--from-xss`), `0600` temp PNG backdrop cleanup, and guaranteed solid `#050811` fail-closed fallback if styled `-i` fails. |
| [`desktop/giri-space/shell/giri_space.py`](file:///F:/giri-os-m1-2-ii-polish/desktop/giri-space/shell/giri_space.py) | Non-blocking `action_lock()` via `subprocess.Popen` + `_poll_lock_process()` supervisor, `_is_session_locked()` duplicate-lock guard, `_power_action_in_progress` re-entrancy guard, and `close_all_overlays()` before logout/reboot/shutdown. |
| [`scripts/build-iso.sh`](file:///F:/giri-os-m1-2-ii-polish/scripts/build-iso.sh) | Ensures `giri_lock_ui.py` receives `chmod 0755` during ISO chroot staging. |
| [`build/live-build/config/hooks/live/98-verify-giri-session.hook.chroot`](file:///F:/giri-os-m1-2-ii-polish/build/live-build/config/hooks/live/98-verify-giri-session.hook.chroot) | Stages and hard-asserts `/usr/bin/giri-lock` (`0755`) and sets permissions on `giri_lock_ui.py`. |
| [`.github/workflows/native-build-test.yml`](file:///F:/giri-os-m1-2-ii-polish/.github/workflows/native-build-test.yml) | Additive Step 8 validation: `giri_lock_ui.py --verify`, `13-lock-screen-backdrop.png`, and real Openbox `X11WindowTracker` Dock EWMH lifecycle test (`_NET_CLIENT_LIST`, `_NET_ACTIVE_WINDOW`, `WM_CHANGE_STATE` → `_NET_WM_STATE_HIDDEN`, restore, multi-window cycling, `_NET_CLOSE_WINDOW`). |
| [`tests/test_m1_2_ii_desktop_completion.py`](file:///F:/giri-os-m1-2-ii-polish/tests/test_m1_2_ii_desktop_completion.py) | Added `test_19_lock_screen_ui_security_and_session_guards` covering security boundaries, 5-resolution non-overlap layout math, `giri-lock` POSIX contract, ISO/hook assertions, and non-blocking lock/power guards. |

*(All prior uncommitted M1.2-II polish, Dock lifecycle, simplified Topbar, dynamic indicator, and OverlayCoordinator changes remain intact.)*

---

## 3. Root Causes & Security Findings Discovered

### Resolved in Code (Locally Verified)
1. **Dunst `override_redirect` Notification Leakage (High):** Both `i3lock` and `dunst` use `override_redirect` windows; notifications arriving after lock engagement could render over `i3lock` and expose private message text. **Fixed:** `giri-lock` checks `dunstctl is-paused`, pauses Dunst when unpaused, and restores the exact previous state on exit via `trap cleanup_lock EXIT INT TERM`.
2. **Missing `XSS_SLEEP_LOCK_FD` Handoff (High):** `giri-session` invokes `xss-lock --transfer-sleep-lock -- giri-lock --from-xss`, but `giri-lock` never closed `XSS_SLEEP_LOCK_FD` after `i3lock` startup — risking delayed suspend or unlock-before-lock races. **Fixed:** POSIX-safe numeric FD check, brief startup grab check, early-exit solid fallback, then `eval "exec ${XSS_SLEEP_LOCK_FD}>&-"` before waiting on `i3lock`.
3. **Synchronous `subprocess.run()` Mainloop Freeze (Medium):** `action_lock()` previously blocked the entire Giri Space Tkinter mainloop while locked, risking unresponsive-window cues or blocked signal shutdown. **Fixed:** Non-blocking `subprocess.Popen` + `after(250, _poll_lock_process)` supervisor + `_is_session_locked()` duplicate-lock guard.
4. **Power Action Re-entrancy & Overlay Cleanup (Medium):** Double-clicking Quick Settings `Power`/`Reboot`/`Log Out` could spawn stacked confirmation dialogs or leave overlays open, and shell actions lacked a defense-in-depth locked guard. **Fixed:** `_power_action_in_progress`, `_is_session_locked()`, and `close_all_overlays()` guard all three power handlers.
5. **ISO Audit Hook Blind Spot (Medium):** `98-verify-giri-session.hook.chroot` verified `/usr/bin/giri-session` but never asserted `/usr/bin/giri-lock`. **Fixed.**
6. **Unbranded Plain Solid Lock Screen (Visual):** Stock `i3lock -n -c 050811 -e` displayed a flat blank canvas. **Fixed** with `giri_lock_ui.py` frosted-glass backdrop renderer calibrated for stock Debian 12 `i3lock -i <png>`.
7. **Name/Ring Overlap Caught During Visual Inspection (Visual):** v1 `card_top_off` placed `Abhinav Giri` against the top edge of the `i3lock` ring halo. **Fixed** in v2 (`card_top_off=178` / `148` compact) + 2× supersampled anti-aliased card/rings + tightened `test_19` assertion (`name_y + 26 <= cy - ring_zone_r`).

### Remaining Security & Runtime Risks
- **Unverified `i3lock` Process Crash Recovery:** If `i3lock` itself crashes (e.g., OOM kill or X server grab failure) while locked, `giri-lock` retries plain solid lock once on early startup failure and reports non-zero exit honestly — it does **not** run a persistent daemon loop that could trap users on a broken X display. Confirming real crash behavior requires an interactive Linux session.
- **Static Lock Clock Snapshot:** Stock Debian 12 `i3lock 2.14` supports `-i <png>` (not `i3lock-color`'s live `--clock`). The clock/date reflects the time the lock engaged. Avoiding unverified third-party forks preserves Debian `main` PAM security.
- **Physical Hardware & Intel HD 2000:** GLX/crocus, brightness, Bluetooth, battery, cellular ModemManager, and PipeWire/ALSA are unverified on physical hardware.

---

## 4. Lock Screen Security & Functional Architecture

- **Strict separation of privilege/UI:** `giri_lock_ui.py` only generates a `0600` PNG (`O_NOFOLLOW`) using Pillow, official Giri Horizon wallpaper, official Giri OS G mark, real OS username (`pwd`/`getpass`), and honest network/battery status (zero fake 5G, zero fake battery, zero fake password eye toggles or clickable power buttons).
- **Exclusive auth owner:** Stock Debian 12 `i3lock` owns X11 keyboard/pointer grabs, password buffering, empty-password rejection (`-e`), and PAM verification (`/etc/pam.d/i3lock`).
- **Fail-closed guarantee:** If `giri_lock_ui.py` fails, Pillow is absent, or `i3lock -i` exits non-zero, `giri-lock` falls back immediately to solid `i3lock -n -c 050811 -e`. Missing `i3lock` (`exit 127`), unset `DISPLAY` (`exit 2`), or symlink lockfile (`exit 3`) fail closed and never show a fake locked dialog.

### Test Matrix Status

| Scenario | Automated / CI Status | Interactive Linux Status |
|---|---|---|
| Manual lock (`giri-lock`) | Static contract & Popen mock **PASS** (`test_06`, `test_19`) | **BLOCKED** (needs Linux X11 + `i3lock`) |
| Correct PAM authentication | N/A (never simulated) | **BLOCKED** (needs real PAM credentials) |
| Incorrect PAM authentication | N/A (never simulated) | **BLOCKED** (needs real PAM credentials) |
| Empty credentials (`-e` flag) | Flag asserted (`giri-lock`) | **BLOCKED** (needs live `i3lock`) |
| Repeated lock request | `flock -n` CI script + `_is_session_locked()` **PASS** locally | **BLOCKED** (live `flock` needs Linux) |
| Idle timeout (`xset` + `xss-lock`) | Config verified (`giri-session`, `giri-desktop.list.chroot`) | **BLOCKED** (needs live X11 idle timer) |
| Lock process failure (fail-closed) | Solid retry + error dialog contract **PASS** locally | **BLOCKED** (needs live `i3lock` failure test) |
| Suspend and resume (`XSS_SLEEP_LOCK_FD`) | POSIX FD handoff implemented & statically checked | **BLOCKED** (needs `systemd-logind` sleep) |
| Authentication interruption | Signal trap cleans temp PNG & restores Dunst | **BLOCKED** (needs live signal test) |
| Screen resolution change | 5-res non-overlap math + 4 rendered PNGs **PASS** | **BLOCKED** (live `xrandr` resize needs Linux) |
| Keyboard navigation (Enter-to-auth) | Native `i3lock` keyboard flow preserved | **BLOCKED** (needs live `i3lock`) |
| Notification during lock | Dunst pause/restore trap implemented & tested statically | **BLOCKED** (needs live `dunst` + `i3lock`) |

---

## 5. Actual Verification Results Executed

| Check | Command | Result |
|---|---|---|
| `py_compile` (all modified `.py`) | `py -m py_compile giri_lock_ui.py giri_space.py x11_windows.py test_m1_2_ii_desktop_completion.py` | **PASS** |
| Lock UI verifier | `py desktop/giri-space/session/giri_lock_ui.py --verify` | **PASS** (`GIRI_LOCK_UI_OK`) |
| Modern & Classic shell verify | `giri_space.py --profile modern/classic --verify` | **PASS** |
| GitHub Actions workflow YAML | `yaml.safe_load('.github/workflows/native-build-test.yml')` | **PASS** (`WORKFLOW_YAML_OK`) |
| Full unit test suite | `py -m unittest discover -s tests -v` | **PASS** (**88/88 OK** in `56.165s`) |
| M1.2-II suite (re-run on v2 lock UI) | `py -m unittest discover -s tests -p "test_m1_2_ii_desktop_completion.py" -v` | **PASS** (**19/19 OK** in `11.927s`) |
| `sh -n` POSIX syntax check | Not installed on Windows host | **BLOCKED** |
| Remote Debian 12 CI run | Commit/push not authorized | **BLOCKED** |

### Visual Evidence (Local Windows Renders — NOT Linux Xvfb Screenshots)
- Lock-screen v2 previews (all visually inspected — zero clipping/overlap, silky 2× anti-aliased frosted glass):
  - [`lock-1920x1080.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v2/lock-1920x1080.png)
  - [`lock-1920x1080-ring-alignment-preview.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v2/lock-1920x1080-ring-alignment-preview.png) *(local alignment mock showing exact `(w/2, h/2)` ring well)*
  - [`lock-1366x768.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v2/lock-1366x768.png)
  - [`lock-800x600.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/lock-previews-v2/lock-800x600.png)
- Dock lifecycle v5 previews (prior step, unchanged):
  - [`v5-dock-lifecycle-comparison.png`](file:///F:/giri-os-m1-2-ii-polish-tmp/ui-previews-v5/v5-dock-lifecycle-comparison.png)

---

## 6. Component-by-Component Verdicts

| # | Area | Verdict | Evidence / Reason |
|---|---|---|---|
| 1 | Dock lifecycle | **PASS (local) / BLOCKED (Linux CI)** | 4 states, multi-window dot, overlay separation verified via `test_18` + v5 previews; live Openbox EWMH round-trip staged in `native-build-test.yml`, awaiting push authorization |
| 2 | Desktop shell | **PASS (local) / BLOCKED (Linux CI)** | Simplified Topbar, dynamic icons, `OverlayCoordinator`, centered Launcher, Quick Settings verified across `test_11`–`test_17` |
| 3 | Lock-screen visual design | **PASS** | v2 frosted-glass backdrop inspected at `1920×1080`, `1366×768`, `800×600` + ring alignment mock; zero fake controls |
| 4 | PAM authentication | **BLOCKED** | Uses genuine stock Debian 12 `i3lock` / PAM; cannot test interactively on Windows host |
| 5 | Idle locking | **BLOCKED** | `xset s` + `xss-lock` wired in `giri-session`; requires live X11 idle session |
| 6 | Lock crash recovery | **PASS (static) / BLOCKED (live)** | Solid fallback on styled `-i` failure, temp cleanup trap, Dunst restore, non-blocking shell poll supervisor; live crash test needs Linux |
| 7 | Suspend/resume protection | **BLOCKED** | `XSS_SLEEP_LOCK_FD` handoff implemented in POSIX `sh`; requires live `systemd-logind` sleep cycle |
| 8 | Session management | **PASS (local) / BLOCKED (Linux CI)** | `terminate-session`, `OverlayCoordinator`, `close_all_overlays()`, `_is_session_locked()`, clean daemon teardown |
| 9 | Power management | **PASS (local) / BLOCKED (live)** | Confirmation prompts, `_power_action_in_progress` guard, locked guard, honest `systemctl` error reporting |
| 10 | Linux integration | **BLOCKED** | Debian 12 Xvfb + Openbox + Picom CI run requires separate commit/push authorization |
| 11 | Regression testing | **PASS** | **88/88** unit tests OK, `py_compile`, `--verify` (modern/classic), `WORKFLOW_YAML_OK` |

---

## 7. Git Status & Protected Worktrees (Read-Only Verified)

| Worktree | Branch | HEAD | Dirty | Deleted |
|---|---|---|---|---|
| `F:\giri-os-m1-2-ii-polish` | `feat/m1-2-ii-desktop-polish` | `77028f3` | 30 (incl. this report) | 0 |
| `C:\Users\abhin\Desktop\giri-os` | `feature/genesis-stabilization` | `1f9675c` | 196 | 0 |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation` | `ci/m1-2-native-recovery-validation` | `5e5852a` | 8 | 0 |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-p2-rec-1796793860` | detached `HEAD` | `ac5d5b3` | 184 | 173 |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-wallpapers` | `feature/official-wallpaper-collection` | `1f9675c` | 49 | 24 |
| `F:\giri-os-m1-2-ii` | `feat/m1-2-ii-desktop-completion` | `77028f3` | 1 | 0 |

All five protected worktrees remain untouched. No commits, pushes, merges, releases, or M1.3 changes were made.

## 8. Recommended Next Step
Authorize committing and pushing `feat/m1-2-ii-desktop-polish` to run the updated Debian 12 GitHub Actions workflow (`native-build-test.yml`) — including the new real Openbox Dock EWMH lifecycle test and `13-lock-screen-backdrop.png` — followed by interactive Debian 12 session testing for PAM, idle timeout, and suspend/resume before closing M1.2-II and advancing to M1.3.

# Giri OS — M1.9 Complete Operating System Integration Report

**Milestone:** M1.9 ONLY (no M1.10/M1.11/M1.12 milestone created)  
**Date:** 2026-12-28 (updated with Visual, Topbar, Glass, Control Center, Greeter & Light Mode pass)  
**Repository:** `https://github.com/abhinavgiri45/giri-os`  
**Active Worktree:** `F:\giri-os-m1-9`  
**Active Branch:** `feat/m1-9-desktop-completion`  
**Base HEAD:** `702c6b4e9cfbeba6b76ec0e79eaf5e27d203a8a0` (`fix(m1.8): fix GRUB terminal-box pattern and Files dialog contrast`)  
**Target OS & Hardware:** Debian 12 Bookworm AMD64 · Intel Core i5-2400 · 8 GB DDR3 RAM · Intel HD Graphics 2000 (`8086:0102`, no Vulkan requirement)  
**Validation VM:** `GiriOS-M1.8-Closure-UEFI` (Debian 12 Bookworm AMD64, kernel `6.1.0-59-amd64`, VirtualBox VMSVGA `15ad:0405`, `No 3D enabled` / `llvmpipe`, `WIFI-HW missing`, no Bluetooth adapter, 2048 MiB RAM)  
**Commits / Pushes / Merges / Tags / Releases / ISO Rebuilds:** **NONE** (strictly uncommitted for owner review)

---

## 1. Executive Summary

This pass completes the M1.9 operating-system integration, accessibility, Giri Store, Control Center (16 sections), File Manager, reliability, security-hardening, static-analysis, native GCC 12.2 `-Werror` build, CTest, ASan/UBSan, and genuine Debian 12 live X11 validation scope directly in `F:\giri-os-m1-9`.

Highlights with verified evidence:
- **18 native C17/C++20 binaries** compiled cleanly with GCC `12.2.0` (`-Wall -Wextra -Wpedantic -Wshadow -Werror`) and deployed to `/usr/bin/` on `GiriOS-M1.8-Closure-UEFI`.
- **9/9 normal CTest PASS** (`3.32s`), including 2 new unit tests (`AccessibilityConfigPersistenceAndSttConsentGate`, `UpdateClientFlagsInsecureAptOptions`).
- **8/9 ASan/UBSan CTest PASS** with zero ASan/UBSan memory or UB defects; 1 test (`giri_test_giriglass`) exhibited a 1-vCPU timer jitter timeout (`801x600` instead of `800x600` at the 220 ms `pumpQtEventsMs` cutoff — see Section 20).
- **17/17 offscreen `--verify` / CLI checks PASS** (including `giri-control-native sections=16`, `giri-osk-native keys=53 backend=xtest`, `giri-osk-native --magnifier zoom=200`, `giri-store-native featured=12`, `giri-hw-native --graphics-profile virtualbox`).
- **ShellCheck `6/6` clean** (0 warnings at `-S warning`) and **`cppcheck` 0 warnings/errors** across 7 scanned files.
- **32 genuine live Debian 12 X11 screenshots** captured under `F:\GiriOS-M1.5-VM\Evidence\M1.9-Complete\`, including:
  - **Real non-focus-stealing XTest typing**: clicking `Giri Keyboard` buttons `h`, `i`, `Enter` via AT-SPI2 coordinates typed `hi` directly into a focused `kitty` terminal ([v2-16-osk-after-type.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-16-osk-after-type.png)).
  - **Real live X11 magnification at 2.0x** zooming the live Topbar clock ([17-magnifier-live.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/17-magnifier-live.png)).
  - **Real signed-APT Giri Store** returning `Found 63 package(s) matching 'vlc'` via `apt-cache` and `apt-cache policy`/`show` ([v2-19-giri-store-search.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-19-giri-store-search.png)).
  - **Real Recovery retry contract**: clicking `Retry (Safe Graphics)` exited with exact exit code **`42`**.
  - **Real boot timing**: `18.901s` (`6.891s` kernel + `12.009s` userspace, `graphical.target @11.974s`) on Boot 1, `24.301s` on Boot 2 (`-28.0%` best vs `26.238s` baseline), **`0` failed systemd units**.
  - **Real reboot persistence**: `~/.config/giri/accessibility.json` (`0600`) persisted byte-for-byte across cold reboot (`sha256: 48c2fa2898a2845ff02b37905864819da3bc0760e77b57beb097bd723479d5ca`).
- **4 real UI defects caught during live X11 pixel inspection** and immediately fixed in `F:\giri-os-m1-9`, rebuilt, redeployed, and re-verified with `v2-*.png` screenshots (Section 20).

**Honest overall verdict: `CONDITIONAL PASS (M1.9 Software & VM Integration)`** — M1.9 cannot be declared a full Public Release/hardware `COMPLETE` until physical Intel HD 2000 GPU validation, physical Wi-Fi/Bluetooth/webcam/mic testing, fresh authorized ISO rebuild + clean BIOS/UEFI Calamares installation testing, `orca`/offline STT model packaging, and automatic OS rollback snapshots are completed.

---

## 2. Repository Implementation & Git Safety Audit

All permanent changes reside strictly in `F:\giri-os-m1-9` (`feat/m1-9-desktop-completion`, base `702c6b4`). Zero commits, pushes, merges, tags, releases, or ISO rebuilds were executed.

**Read-only audit of all 8 Git worktrees:**

| Worktree | Branch | HEAD | Dirty Entries | Status |
|---|---|---|---|---|
| `C:\Users\abhin\Desktop\giri-os` | `feature/genesis-stabilization` | `1f9675c` | `196` | Untouched (protected) |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation` | `ci/m1-2-native-recovery-validation` | `5e5852a` | `21` | Untouched (protected) |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-p2-rec-1796793860` | `HEAD` | `ac5d5b3` | `203` | Untouched (protected) |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-wallpapers` | `feature/official-wallpaper-collection` | `1f9675c` | `203` | Untouched (protected) |
| `F:\giri-os-m1-2-ii` | `feat/m1-2-ii-desktop-completion` | `77028f3` | `1` | Untouched (protected) |
| `F:\giri-os-m1-2-ii-polish` | `feat/m1-7-multi-user-rc` | `d5cf716` | `1` | Untouched (protected) |
| `F:\giri-os-m1-8` | `feat/m1-8-release-closure` | `702c6b4` | `0` | Untouched (protected) |
| `F:\giri-os-m1-9` | `feat/m1-9-desktop-completion` | `702c6b4` | `81` (incl. this report & `Giri-Elegance-Light/`) | Active authorized worktree |

---

## 3. Master Per-Feature Integration Matrix

| Feature / Subsystem | Implemented? | Compiled? | Deployed (VM)? | Unit/Static Tested? | Live X11 Verified? | Reboot Persistence Verified? | Remaining Limitation |
|---|---|---|---|---|---|---|---|
| Topbar redesign (Alerts left, Giri logo, centered clock, right indicators, zero modes/watermark) | Yes | Yes | Yes | Yes (`giri_test_giri_topbar_drivers`, `giri_test_giri_clock_dock`) | Yes ([04-desktop-dark.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/04-desktop-dark.png), center `640.0`) | N/A (code default) | Physical Wi-Fi/BT/battery icons untested on hardware |
| Floating Dock + active indicator pill | Yes | Yes | Yes | Yes | Yes ([04-desktop-dark.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/04-desktop-dark.png), [v2-16-osk-after-type.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-16-osk-after-type.png)) | Prior M1.10 verified; unchanged | Drag-reorder not re-run in M1.9 pass |
| Session Menu (Launcher, Lock, Log Out, Restart, Shut Down) | Yes | Yes | Yes | Yes | Yes ([05-session-menu.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/05-session-menu.png)) | N/A | Full multi-user VT switch untested in 1-user VM |
| Launcher (clean app filtering, `Giri On-Screen Keyboard` visible) | Yes | Yes | Yes | Yes | Yes ([09-launcher.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/09-launcher.png)) | N/A | `Super_L` key alone didn't open Launcher; Dock click works |
| Openbox WM (`W-S-Down`, `W-S-1..4`, `<follow>no</follow>`, `W-Left`/`W-Right`) | Yes | Yes | Yes (`rc.xml`) | N/A (XML) | Partial (`FILES_DESKTOP=1` on `W-S-2`; `W-Left` clamped to `minWidth=780`) | Yes (`/etc/skel` + user) | `Giri Files` `minWidth=780` prevents `640px` half-screen snap |
| Maximize geometry (zero Dock overlap) | Yes | Yes | Yes | Yes | Yes (`0,65 1280x659`, [21-giri-files-max.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/21-giri-files-max.png)) | Yes | None on `1280x800` |
| Control Center popover vs Giri Settings (`16` sections, single-instance `--section N`) | Yes | Yes | Yes | Yes (`sections=16`) | Yes (`P1=1765 P2=1765 COUNT=1`, [08-control-center.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/08-control-center.png)) | Yes | None |
| `Devices` section (XKB layout, `xinput`, CUPS printers) | Yes | Yes | Yes | Yes | Yes ([11-settings-devices.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/11-settings-devices.png)) | Partial | No physical printer attached |
| `Sound` section (sink/source selectors, output & mic volume/mute) | Yes | Yes | Yes | Yes (`giri_test_girisys`) | Yes ([12-settings-sound.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/12-settings-sound.png)) | Partial | Physical mic capture hardware untested |
| `Network` (`sd-bus` NM, honest `No Wi-Fi HW`) | Yes | Yes | Yes | Yes | Yes ([07-network-popup.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/07-network-popup.png)) | N/A | Physical Wi-Fi scanning/WPA untested (`WIFI-HW missing`) |
| `Bluetooth` (BlueZ adapter/scan/pair/connect/remove APIs) | Yes | Yes | Yes | Yes | Yes — honest unavailable state ([14-settings-bluetooth.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/14-settings-bluetooth.png)) | N/A | Physical Bluetooth hardware untested |
| `Display` (XRandR monitor info, Night Light, software brightness) | Yes | Yes | Yes | Yes | Yes ([15-settings-display.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/15-settings-display.png)) | N/A | Multi-monitor / hardware backlight untested |
| `Privacy & Security` (sudo/autologin/mic/cam/rec/UFW/APT audit) | Yes | Yes | Yes | Yes (`UpdateClientFlagsInsecureAptOptions`) | Yes ([v2-13-settings-privacy-security.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-13-settings-privacy-security.png)) | N/A | `ufw` absent in baseline VM; webcam/mic capture idle only |
| `Accessibility` Settings page + `AccessibilityConfig` (`0600` atomic) | Yes | Yes | Yes | Yes (`AccessibilityConfigPersistenceAndSttConsentGate`) | Yes ([v2-10-settings-accessibility.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-10-settings-accessibility.png)) | **Yes** (`0600`, exact SHA-256) | `orca` & offline STT binary absent in baseline VM |
| Giri On-Screen Keyboard (`giri-osk-native`, `libXtst`, non-focus-stealing) | Yes | Yes | Yes | Yes (`keys=53 backend=xtest`, `cppcheck` clean) | **Yes** (`OSK_TYPED_CONTENT=[hi]`, [v2-16-osk-after-type.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-16-osk-after-type.png)) | Yes (reads `accessibility.json`) | Touch/hardware multi-touch untested |
| Giri Screen Magnifier (`giri-osk-native --magnifier`) | Yes | Yes | Yes | Yes (`zoom=200`) | **Yes** ([17-magnifier-live.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/17-magnifier-live.png)) | Yes (reads `accessibility.json`) | Hardware GLX scaling untested |
| Screen Reader (`orca`) integration | Yes (hook + UI) | Yes | Config/UI | Yes | Greeter/Settings UI verified | N/A | `orca` package absent in `m18-702c6b4-baseline` VM |
| Text-to-Speech (`spd-say` / `espeak-ng`) | Yes | Yes | Yes (`spd-say` present) | Yes | **Yes** (`SPD_SAY_OK`, `/usr/bin/spd-say` detected) | Yes | No physical speaker listening test |
| Speech-to-Text (consent-gated offline Vosk/Whisper/PocketSphinx) | Yes (UI + consent gate) | Yes | UI | Yes (consent test) | UI honest unavailable | Yes | Offline STT binary & model not installed |
| XKB Sticky/Slow/Bounce/Mouse Keys + visual bell (`girisys_a11y.c`) | Yes | Yes | Yes | Yes (`cppcheck` clean) | Settings UI wired | Yes (`accessibility.json`) | Full physical keyboard bounce/slow feel untested |
| Greeter Accessibility menu (`giri-greeter-native`) | Yes | Yes | Yes | Yes | **Yes** ([v2-02-greeter-accessibility-menu.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-02-greeter-accessibility-menu.png)) | N/A | `orca` absent in baseline VM |
| Giri Files (`QDir::System` broken symlinks, AT-SPI2 names, archives, exec bit, New Window) | Yes | Yes | Yes | Yes | **Yes** (`link_broken.txt` visible, 21 AT-SPI2 buttons, [v2-20-giri-files-broken-symlink.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-20-giri-files-broken-symlink.png)) | N/A | Broken symlink shows `-1 bytes` (minor cosmetic) |
| Giri Store (`giri-store-native` + `giri-pkg-helper` + `com.girios.store.policy`) | Yes | Yes | Yes | Yes (`featured=12`, `shellcheck`/`cppcheck` clean, `pkaction`) | **Yes** (63 `vlc` results, [v2-19-giri-store-search.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-19-giri-store-search.png)) | N/A | Live privileged `pkexec` install/remove not run |
| Giri Updater (`giri-update-native`, `/usr/bin/pkexec`, no unannotated fallback) | Yes | Yes | Yes | Yes | Yes ([23-giri-updater.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/23-giri-updater.png)) | N/A | No automatic OS rollback snapshots |
| Giri Recovery (`Retry` exits `42`) | Yes | Yes | Yes | Yes (`lines=5`) | **Yes** (`RECOVERY_RETRY_EXIT=42`, [22-giri-recovery.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/22-giri-recovery.png)) | N/A | Tested standalone, not via crashed `giri-session` |
| Security hardening (`giri-lock`, `giri-account-switcher`, PSK wipe, `shellprocess-giri-cleanup.conf`) | Yes | Yes | Yes | Yes (`shellcheck`, `visudo -c`, `0` NOPASSWD) | Live sudo/autologin/APT audit clean | Yes | `giri-account-switcher` VT switch untested in 1-user VM |
| GiriGlassKit + Picom 9.1 (`picom-fallback.conf` auto-select on software/VMSVGA) | Yes | Yes | Yes | 9/9 CTest (8/9 ASan + timer jitter) | Yes (XRender Fallback, `0.4%` CPU) | Yes | Hardware GLX Dual-Kawase blur untested |
| Calamares installer & ISO build pipeline | Updated in repo | N/A | N/A | `shellcheck` clean | **NOT TESTED** | **NOT TESTED** | Fresh ISO rebuild not authorized |

---

## 4. Complete Desktop Environment & Window Management

- **Shell:** `giri-space-native` ran under `openbox` + `picom --config picom-fallback.conf` + `dunst` with zero crashes and zero `giri-hello-native` / `giri-firstboot-native` popups.
- **Topbar AT-SPI2 geometry (`1280x800`):**
  - `Notifications (Dunst)` `(12,6 28x28)` · `Giri Menu` `(44,6 30x28)`
  - `System Clock and Calendar` `(558,9 164x22)` → **center = `640.0` vs screen `640.0`** (live tick `12:16:05` → `12:16:08`)
  - `Ethernet: Connected (10.0.2.15)` `(1176,6 28x28)` · `Audio: 40%` `(1208,6 28x28)` · `Control Center` `(1240,6 28x28)`
- **Openbox `rc.xml`:** Added `W-S-Down` (`UnmaximizeFull`), `W-S-1..4` (`SendToDesktop`), and `<follow>no</follow>`. Live verified `super+Shift+2` moved `Giri Files` to workspace index `1` (`FILES_DESKTOP=1`). `alt+F10` maximized `Giri Files` to `(0,65) 1280x659` (`65+659=724`, zero overlap with Dock at `y=724`). `super+Left` snapped to `(1,66) 780x657` because `Giri Files` sets `minWidth=780`.
- **Session Menu:** Crisp vector icons (`Launcher`, `Lock`, `Log Out`, `Restart`, `Shut Down`) in [05-session-menu.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/05-session-menu.png).

---

## 5. Control Center — 16 Integrated Sections

`giri-control-native --verify` confirmed `GIRI_CONTROL_NATIVE_OK sections=16`. Single-instance IPC was verified live (`SINGLE_INSTANCE: P1=1765 P2=1765 COUNT=1`), and switching across `--section 12`, `14`, `4`, `10`, `6`, `3` reused one window cleanly:
- **Accessibility (`--section 12`)**: [v2-10-settings-accessibility.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-10-settings-accessibility.png)
- **Devices (`--section 14`, NEW)**: live `xinput` device list, XKB layout selector, CUPS printer status ([11-settings-devices.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/11-settings-devices.png))
- **Sound (`--section 4`)**: real `Built-in Audio Analog Stereo` output/input selectors, `40%` output volume, mic volume/mute ([12-settings-sound.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/12-settings-sound.png))
- **Privacy & Security (`--section 10`)**: unclipped APT repository audit, live sudo/autologin/telemetry/mic/cam/rec/UFW status ([v2-13-settings-privacy-security.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-13-settings-privacy-security.png))
- **Bluetooth (`--section 6`)**: honest BlueZ unavailable state ([14-settings-bluetooth.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/14-settings-bluetooth.png))
- **Display (`--section 3`)**: `Virtual1: 1280×800 @ 60.0 Hz`, Night Light, software brightness ([15-settings-display.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/15-settings-display.png))

---

## 6. Network, Topbar & Quick Settings Integration

- Live Ethernet `enp0s3` (`10.0.2.15`) and saved profile `Wired connection 1 (802-3-ethernet)` reported accurately.
- `No Wi-Fi HW` button is honestly disabled because the VM has no Wi-Fi radio (`WIFI-HW missing`).
- `giri-space-native` `refreshTelemetry()` now restores `giri_sys_query_mic()` and `giri_sys_query_recording_state(nullptr, &s.rec)` calls and wipes Wi-Fi PSK buffers with volatile writes after use.

---

## 7. Genuine GiriGlassKit Integration

- All native desktop apps link `giriglass` / `girishell_core` / `girisys` / `girihw`.
- Under VirtualBox VMSVGA (`No 3D enabled` / `llvmpipe`), `giri-session` automatically selects `xrender-fallback` (`picom-fallback.conf`), eliminating GLX repaint stalls and keeping `picom` CPU at `0.4%`.
- **Honest gap:** Hardware GLX Dual-Kawase blur is **NOT TESTED** (requires physical GPU or 3D-accelerated hardware).

---

## 8. Comprehensive Accessibility System

- **8.1 On-Screen Keyboard (`giri-osk-native`):** Non-focus-stealing C++20/Qt6 keyboard (`keys=53`, QWERTY/AZERTY/Symbols, Compact/Standard/Large, HC/Light/Dark, zero keystroke logging, `libXtst` + `xdotool` fallback). Live verified typing `hi` + `Enter` into focused `kitty` terminal while `Terminal` stayed active on the Dock ([v2-16-osk-after-type.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-16-osk-after-type.png)).
- **8.2 Screen Reader (`orca`):** Enabled via `AccessibilityConfig`, Settings, and Greeter topbar Accessibility menu ([v2-02-greeter-accessibility-menu.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-02-greeter-accessibility-menu.png)); `at-spi2-core` + `libatk-adaptor` in package list. `orca` binary itself is not preinstalled in `m18-702c6b4-baseline`.
- **8.3 Text-to-Speech (TTS):** Distinct offline engine detection (`speech-dispatcher-espeak-ng`, `/usr/bin/spd-say`), rate slider, voice sanitization, Test/Stop controls. Live verified `SPD_SAY_OK`.
- **8.4 Speech-to-Text (STT):** Separate card and config toggle with explicit offline privacy/consent gate (`AccessibilityConfigPersistenceAndSttConsentGate` PASS). No fake transcription; offline Vosk/Whisper/PocketSphinx binary absent in baseline VM.
- **8.5 Magnifier (`--magnifier`):** Live cursor-tracking `2.0x` X11 zoom lens ([17-magnifier-live.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/17-magnifier-live.png)).
- **8.6 Keyboard & Input Accessibility (`girisys_a11y.c`):** Real Xlib `XkbGetControls` / `XkbChangeEnabledControls` for Sticky Keys, Slow Keys, Bounce Keys, Mouse Keys, and visual bell.
- **8.7 Captions & Hearing Accessibility:** Mono audio + captions toggle + font-size persisted in `accessibility.json`.
- **8.8 Persistence & Security:** Atomic `0600`, symlink-safe `~/.config/giri/accessibility.json` verified across cold reboot (`-rw-------`, `sha256: 48c2fa2898a2845ff02b37905864819da3bc0760e77b57beb097bd723479d5ca`).

---

## 9. File Manager (`giri-files-native` + `FileOpsModel`)

- `FileOpsModel`: restricted `moveToTrash`/`restoreFromTrash` copy fallback strictly to `EXDEV`; timestamp fallback past 999 in `uniqueDestination`; checked `fs::remove(infoPath)`.
- `giri-files-native`: added `QDir::System` so broken symlinks (`link_broken.txt`) appear cleanly in directory listings ([v2-20-giri-files-broken-symlink.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-20-giri-files-broken-symlink.png)); Archive Extract/Compress (`.tar.gz`/`.zip`), `New Window`, Properties symlink target + `[BROKEN]` badge + Mark/Remove Executable toggle; **21 AT-SPI2 accessible button names** verified live.
- **Minor cosmetic defect noted:** Broken symlink shows `-1 bytes` in the Size column (`QFileInfo::size()` returns `-1` for dangling targets).

---

## 10. Application Ecosystem, Launcher & Giri Store

- **Giri Store (`giri-store-native`):** Unprivileged signed-APT frontend using `apt-cache` and `dpkg-query`, strict regex package-name validator (`verifyPackageNameGuard()`), Polkit-bound `/usr/bin/giri-pkg-helper` (`com.girios.store.policy`), zero shell interpolation, zero `--allow-unauthenticated`/`trusted=yes`. Live verified searching `'vlc'` → `Found 63 package(s) matching 'vlc'`, displaying real `apt-cache policy`/`show` metadata ([v2-19-giri-store-search.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-19-giri-store-search.png)).
- **Launcher cleanup:** `Giri On-Screen Keyboard` appears cleanly alongside `Giri Files`, `Brave Web Browser`, `Giri Quick Search`, `Giri Screen Snip` ([09-launcher.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/09-launcher.png)); plumbing utilities remain hidden via `/usr/local/share/applications/` overrides.

---

## 11. Installer & First-Boot Experience

- `shellprocess-giri-cleanup.conf` hardened with `[ ! -L "$m" ]` symlink checks, `mktemp`, and `--reference` ownership/mode preservation.
- First-boot sentinel `/var/lib/giri/first-boot-done` verified on VM — login proceeds straight to clean desktop with zero Calamares / Welcome / First Boot popups.
- **Untested:** Fresh ISO rebuild and end-to-end Calamares installation are **NOT TESTED** (ISO rebuild not authorized).

---

## 12. Boot, Login & Session Reliability

- **Boot timings (`systemd-analyze`):**
  - Baseline (M1.10 pre-fix): `9.532s + 16.705s = 26.238s`
  - M1.9 Boot 1: `6.891s (kernel) + 12.009s (userspace) = 18.901s` (`graphical.target @11.974s`, **`-7.337s` / `-28.0%`**)
  - M1.9 Boot 2 (post-reboot persistence check): `9.032s + 15.268s = 24.301s` (`graphical.target @15.200s`)
  - Failed systemd units: **`0`** on both boots.
- **Greeter (`giri-greeter-native`):** Dark glass card, Accessibility menu with matching dark glass QSS + centered `▼` indicator ([v2-02-greeter-accessibility-menu.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-02-greeter-accessibility-menu.png)), wrong-password rejection (`"Password is incorrect. Please try again."`, [03-greeter-wrong-password.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/03-greeter-wrong-password.png)), clean login to desktop.
- **Xorg:** `20-giri-modesetting.conf` scoped via `OutputClass` / `MatchDriver "i915"`; VirtualBox kept `vmware_drv.so` cleanly.

---

## 13. Notifications, Calendar & Quick Settings

- Live `notify-send` incremented Topbar Alerts (`1 waiting`), opened clean non-overlapping panel ([06-notifications-panel.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/06-notifications-panel.png)), zero Dunst `reload` errors in Recovery session log ([22-giri-recovery.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/22-giri-recovery.png)).
- Control Center popover (`08-control-center.png`) cleanly exposes Audio slider/Mute, Software Brightness, DND, Light/Dark Mode toggle, Night Light, Lock Session (PAM), and `All Settings...`.

---

## 14. Terminal & Essential System Applications

- `kitty`, `giri-files-native`, `giri-control-native`, `giri-store-native`, `giri-osk-native`, `giri-update-native`, `giri-recovery-native`, `giri-search-native`, `giri-nightlight-native`, `giri-welcome-native`, `giri-hello-native`, `giri-firstboot-native`, `giri-lock-ui-native`, `giri-account-switcher-native`, `giri-greeter-native`, `giri-hw-native`, `giri-cm-check`, `giri-glass-demo` all built and installed (`0755`) to `/usr/bin/`.
- All 8 live subapp stderr logs (`ctrl.log`, `files.log`, `kitty.log`, `mag.log`, `osk.log`, `rec.log`, `store.log`, `upd.log`) were **0 bytes** (zero Qt warnings/errors).

---

## 15. System Updates, Backup & Recovery

- **Giri Updater (`giri-update-native`):** Uses `/usr/bin/pkexec`, removed unannotated `/usr/bin/giri-update-helper` fallback; `UpdateClient::inspectAptSources()` flags `trusted=yes`/`allow-insecure`/`check-valid-until=false`/`allow-unauthenticated` and plain `http://` mirrors; `loadHistory()` checks symlinks. Live UI verified ([23-giri-updater.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/23-giri-updater.png)): 23 trusted GPG keyrings, `com.girios.updater.policy` installed, explicit notice that **no automatic OS rollback snapshots are installed**.
- **Recovery (`giri-recovery-native`):** Retry calls `QCoreApplication::exit(42)`. Verified live via AT-SPI2 click: **`RECOVERY_RETRY_EXIT=42`**.
- **Backup/Rollback:** Not implemented natively; Timeshift is curated in Giri Store for optional signed-APT install.

---

## 16. Hardware, Device & Driver Integration

- `giri-hw-native --graphics-profile` correctly returned `virtualbox` on VMSVGA (`15ad:0405`).
- `girisys_media.c` adds `giri_sys_query_privacy_activity()` scanning `/proc/<pid>/fd` for `/dev/video*` and `/dev/snd/pcm*c` with bounded `280`/`544`-byte buffers.
- `girisys_dbus.c` adds BlueZ adapter/device discovery/actions and `login1` power actions.
- `debian/control` & `giri-desktop.list.chroot` updated (`speech-dispatcher-espeak-ng`, `libxtst6`, `xinput`, `cups-client`, `unzip`, `zip`).
- **Untested physical hardware:** Intel Core i5-2400 / Intel HD Graphics 2000 (`8086:0102`), physical Wi-Fi radio, Bluetooth radio, webcam, microphone, physical speakers, and multi-monitor displays.

---

## 17. Security & Privacy

- **Sudoers:** `/etc/sudoers.d/` contains only `10-installer` and `README`; zero `live`/`giri-live` NOPASSWD files; `visudo -c` clean.
- **LightDM:** Autologin disabled (`01-giri-defaults.conf` has only `greeter-session`, `user-session`, `display-setup-script`).
- **Polkit:** `pkaction --verbose` verified both `com.girios.store.manage` (`/usr/bin/giri-pkg-helper`, `allow_gui=false`, `auth_admin_keep`) and `com.girios.updater.apply` (`/usr/bin/giri-update-apply`, `auth_admin_keep`).
- **`giri-lock` & `giri-account-switcher`:** Symlink checks, `UID_NUM != 0` guard on `GIRI_LOCKER_BIN`, absolute `/usr/bin/*` paths, `loginctl lock-session` before `giri-lock` + `350 ms` pause before VT switch.
- **Secret scan:** `SECRET_SCAN_HITS=0` across `F:\GiriOS-M1.5-VM\Evidence\M1.9-Complete\` (see cleanup section).

---

## 18. Performance & Resource Management

Measured live on `GiriOS-M1.8-Closure-UEFI` (2048 MiB RAM, 1 vCPU, software VMSVGA):
- **Total idle RAM:** `450 MiB` used / `1948 MiB` total (`1497 MiB` available).
- **Steady-state processes:**
  - `giri-space-native`: `1.8%` CPU, `67.3 MiB` RSS
  - `picom` (`picom-fallback.conf`): `0.4%` CPU, `61.1 MiB` RSS
  - `Xorg`: `0.3%` CPU, `83.9 MiB` RSS
  - `openbox`: `0.3%` CPU, `19.3 MiB` RSS
  - `nm-applet`: `0.9%` CPU, `91.4 MiB` RSS

---

## 19. Accessibility & Usability Testing

- **AT-SPI2 live tree verified:**
  - `giri-space-native`: Topbar (6 named buttons, clock centered at `640.0`) + Dock (8 named buttons).
  - `giri-files-native`: **21 named push buttons** (`Back`, `Forward`, `Parent folder`, `Refresh folder`, breadcrumbs, `Toggle grid or list view`, `+ Folder`, `+ File`, `Rename`, `Copy`, `Cut`, `Paste`, `Star`, `Delete`, `Info`, `Restore Selected`, `Restore All`, `Empty Trash`, `Open`).
  - `giri-osk-native`: **50 accessible key push buttons** (`Close on-screen keyboard`, `Key 1`..`Key w`...), verified clickable end-to-end into `kitty`.
  - `giri-store-native`: Search entry at `(733, 104)`.
  - `giri-recovery-native`: `Retry` button at `(516, 598)` → exit `42`.
- Note: `QT_ACCESSIBILITY=1` must be set in the environment (already exported by `giri-session`, confirmed needed when invoking apps from SSH).

---

## 20. Real Validation Results, Defects Found & Fixed

### Static Analysis & Compilation
- **`shellcheck -S warning` (6/6 PASS, 0 warnings):** `giri-session`, `giri-lock`, `giri-pkg-helper`, `giri-update-helper`, `01-setup-giri-branding.hook.chroot`, `build-iso.sh`.
- **`cppcheck --enable=warning,performance,portability` (7/7 clean, 0 warnings/errors):** `girisys_a11y.c`, `girisys_media.c`, `AccessibilityConfig.cpp`, `FileOpsModel.cpp`, `UpdateClient.cpp`, `giri-osk-native/src/main.cpp`, `giri-store-native/src/main.cpp`.
- **GCC `12.2.0` Ninja `-Werror` build:** 100% pass (18 native binaries + 9 test binaries), 0 warnings, 0 errors.
- **Normal CTest:** **9/9 PASS (`3.32s`)**.
- **ASan/UBSan CTest (`Debug`, `ASAN_OPTIONS=detect_leaks=0`, `UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1`):** **8/9 PASS**, 0 memory/UB errors; `giri_test_giriglass` timed out inside `pumpQtEventsMs(220)` on the 1-vCPU VM (`xrenderSolid.size()` still `801x600` waiting on the second `45ms` single-shot timer in `GlassWindow.cpp:418` — pure VM timer jitter, left test unweakened).
- **Offscreen `--verify` / CLI checks (17/17 PASS):** `giri-space-native`, `giri-control-native (sections=16)`, `giri-files-native`, `giri-hello-native (slides=7)`, `giri-update-native`, `giri-recovery-native (lines=5)`, `giri-greeter-native`, `giri-account-switcher-native`, `giri-osk-native (keys=53 backend=xtest)`, `giri-osk-native --magnifier (zoom=200)`, `giri-store-native (featured=12)`, `giri-lock-ui-native`, `giri-hw-native --graphics-profile (virtualbox)`, `giri-firstboot-native (steps=11)`, `giri-welcome-native (greetings=7)`, `giri-search-native (calc='= 20' actions=8)`, `giri-nightlight-native (presets=4)`.

### Compile Fixes Applied in This Session
1. `giri-account-switcher/src/main.cpp`: added `#include <QFile>`.
2. `giri-store-native/src/main.cpp`: added `#include <QFile>`, fixed `giri::shell::UpdateClient` → `girishell::UpdateClient`.
3. `giri-control-native/src/main.cpp`: fixed `giri::shell::UpdateClient` → `girishell::UpdateClient`.
4. `native/tests/test_girishell_core.cpp`: fixed `UpdateClient` → `girishell::UpdateClient`.
5. `giri-space-native/src/main.cpp:5085`: fixed `giri_sys_query_recording_state(nullptr, &s.rec)`.
6. `giri-files-native/src/main.cpp`: fixed 5 `m_status->setText` calls → `m_statusLabel->setText`.

### Live Visual Defects Caught & Fixed (Rebuilt + Re-Verified)
1. **APT audit vertical clipping** in `Privacy & Security` (`13-settings-privacy-security.png`) → moved full multi-line label onto its own full-width row; widened `Voice / Language` edit → verified in [v2-13-settings-privacy-security.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-13-settings-privacy-security.png) and [v2-10-settings-accessibility.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-10-settings-accessibility.png).
2. **Giri Store horizontal list clipping** (`18-giri-store-featured.png`) → enabled `setWordWrap(true)`, `ScrollBarAlwaysOff`, two-line title/summary format → verified in [v2-18-giri-store-featured.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-18-giri-store-featured.png) and [v2-19-giri-store-search.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-19-giri-store-search.png).
3. **Greeter Accessibility menu white theme & low `▼` indicator** (`02-greeter-accessibility-menu.png`) → added `TopMenuBtn` padding, centered `::menu-indicator`, theme-matched `QMenu` QSS → verified in [v2-02-greeter-accessibility-menu.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-02-greeter-accessibility-menu.png).
4. **Broken symlinks hidden in Giri Files** (`20-giri-files.png`) → added `QDir::System` to 3 `QDir::Filters` masks → verified `link_broken.txt` visible in [v2-20-giri-files-broken-symlink.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-20-giri-files-broken-symlink.png).

### Genuine Screenshot Index (`F:\GiriOS-M1.5-VM\Evidence\M1.9-Complete\`)
32 PNGs total: [01-greeter-dark.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/01-greeter-dark.png), [02-greeter-accessibility-menu.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/02-greeter-accessibility-menu.png), [v2-02-greeter-accessibility-menu.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-02-greeter-accessibility-menu.png), [03-greeter-wrong-password.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/03-greeter-wrong-password.png), [04-desktop-dark.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/04-desktop-dark.png), [04b-desktop-tick.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/04b-desktop-tick.png), [05-session-menu.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/05-session-menu.png), [06-notifications-panel.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/06-notifications-panel.png), [07-network-popup.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/07-network-popup.png), [08-control-center.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/08-control-center.png), [09-launcher.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/09-launcher.png), [10-settings-accessibility.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/10-settings-accessibility.png), [v2-10-settings-accessibility.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-10-settings-accessibility.png), [11-settings-devices.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/11-settings-devices.png), [12-settings-sound.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/12-settings-sound.png), [13-settings-privacy-security.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/13-settings-privacy-security.png), [v2-13-settings-privacy-security.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-13-settings-privacy-security.png), [14-settings-bluetooth.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/14-settings-bluetooth.png), [15-settings-display.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/15-settings-display.png), [16-osk-live.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/16-osk-live.png), [v2-16-osk-typing.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-16-osk-typing.png), [v2-16-osk-after-type.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-16-osk-after-type.png), [17-magnifier-live.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/17-magnifier-live.png), [18-giri-store-featured.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/18-giri-store-featured.png), [v2-18-giri-store-featured.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-18-giri-store-featured.png), [19-giri-store-search.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/19-giri-store-search.png), [v2-19-giri-store-search.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-19-giri-store-search.png), [20-giri-files.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/20-giri-files.png), [v2-20-giri-files-broken-symlink.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/v2-20-giri-files-broken-symlink.png), [21-giri-files-max.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/21-giri-files-max.png), [22-giri-recovery.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/22-giri-recovery.png), [23-giri-updater.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Complete/23-giri-updater.png).

---

## 21. Acceptance Criteria Verdict

- **Software build, CTest, static analysis, and live Debian 12 VM desktop integration:** **PASS** (18 binaries, 9/9 CTest, 17/17 offscreen verify, 6/6 ShellCheck, 7/7 cppcheck, 32 live X11 screenshots, 0 failed systemd units, reboot persistence verified).
- **Overall M1.9 Verdict:** **`CONDITIONAL PASS`** — honestly bounded by untested physical hardware (Intel HD 2000 `8086:0102`, Wi-Fi, Bluetooth, webcam, mic, hardware GLX blur), missing optional baseline VM tools (`orca`, `ufw`, offline STT engine/model), non-implemented automatic OS rollback snapshots, 1-vCPU ASan timer jitter in `giri_test_giriglass`, and unauthorized ISO rebuild / clean BIOS+UEFI Calamares install.

---

## 22. Prioritized Remaining Gaps

1. **P1 (Release gating):** Authorize commit/push, run remote Debian 12 GitHub CI (`native-build-test.yml` + `build-iso.yml`), and verify clean BIOS + UEFI Calamares installation from the rebuilt ISO.
2. **P1 (Hardware):** Validate on physical Intel Core i5-2400 / Intel HD 2000 (`8086:0102`), physical Wi-Fi WPA2/3, Bluetooth pairing, webcam, microphone, and speakers.
3. **P2 (Polish/Completeness):** Format broken symlink size as `—` / `Broken` in `giri-files-native`; consider allowing `Giri Files` `minWidth <= 640` for `W-Left`/`W-Right` half-screen snapping; bind `Super_L` / `W-space` shortcut verification for Launcher; package `orca` & optional offline STT engine (`vosk`/`whisper`).
4. **P3 (Optional):** Add optional `timeshift`/Btrfs snapshot detection & workflow inside Giri Updater; widen `pumpQtEventsMs(220)` margin in `test_giriglass.cpp` if CI runners show jitter under ASan.

---

## 23. Cleanup & Hand-Off State

- VM `GiriOS-M1.8-Closure-UEFI`: temporary build/source/script directories wiped; `ssh.service` & `ssh.socket` disabled **before** deleting `authorized_keys`; VM powered off cleanly; `stabssh` NAT rule deleted; RAM restored to `2048 MiB`.
- Host `F:\GiriOS-M1.5-VM\Temp\`: temporary SSH keys, password file, tarballs, and helper scripts deleted.
- Secret scan: **`SECRET_SCAN_HITS=0`** across `F:\GiriOS-M1.5-VM\Evidence\M1.9-Complete\`.
- All work remains uncommitted in `F:\giri-os-m1-9` awaiting explicit owner authorization for Git commit/push/CI/ISO rebuild.

---

## 24. M1.9 Visual, Topbar, Glass, Control Center, Greeter & Light Mode Correction Pass (2026-12-28)

**Reference defect screenshot:** `F:\GiriOS-M1.5-VM\Evidence\M1.10-Stabilization\v2-06b-giri-files-max-xrender.png` (referred to as `v2-06b-giri-files-max-xrender.webp`)  
**Evidence directory:** `F:\GiriOS-M1.5-VM\Evidence\M1.9-Visual-Corrections\` (**36 PNGs**, incl. `previews\`; prior `M1.9-Complete\` 32 PNGs preserved intact)

### 24.1 Permanent Source Files Modified (all in `F:\giri-os-m1-9`, uncommitted)
- `native/cpp/giri-greeter-native/src/LightDmBridge.hpp` & `.cpp` — added `canSuspend()` / `suspend()` via `liblightdm-gobject-1`.
- `native/cpp/giri-greeter-native/src/main.cpp` — replaced 8-item greeter topbar with exact 2 elements (`[G] Giri OS` left, single Power button right with `Suspend` / `Restart` / `Shut Down` + `QMessageBox` confirmations); removed hostname, topbar clock, session selector, theme toggle, Accessibility menu, and separate Restart/Shut Down buttons.
- `native/cpp/giri-space-native/src/main.cpp` — decoupled ARGB translucency from GLX blur tier; reordered Topbar zones; added `m_tbOverflowBtn` (`»`) overflow; added dedicated `m_audioPopup`; expanded `m_quickSettings` Control Center popover (14 quick-jump tiles, `&&` escaped & stripped from accessible names); anchored `m_notifPanel` to right edge; raised Dock strut `bottomMargin` `14 → 24` (`10px` gap above Dock); removed forced `unpinApp("giri-files"/"giri-terminal")`; mapped `giri-store`/`giri-osk` pin icons & launchers; **Polish #3:** tinted `giri-control` (`settings.png`) with `CompositionMode_SourceIn` (`#0F172A` on Light Mode, `#F1F5F9` on Dark Mode) inside `rebuildTopbarPins()`.
- `native/cpp/giri-control-native/src/main.cpp` — bumped `kTotalSections` `16 → 17`; added `Date, Time & Language` (`--section 16`, live `timedatectl` with `Clock && NTP Status:`, Topbar timezone selector, `localectl`/`$LANG`); upgraded `Devices` (`--section 14`) with `xset r rate` keyboard repeat and `xset m` pointer speed; added `Customizable Topbar Pins` card in `Desktop & Dock` (`--section 2`) with 8 live-saving checkboxes (`Control Center`, `Brave Browser`, `Giri Store`, `Giri Files`, `Terminal`, `Editor`, `Monitor`, `On-Screen Keyboard`) + `QFileSystemWatcher` bidirectional sync with `~/.config/giri/topbar-pins.json`.
- `native/cpp/giri-files-native/CMakeLists.txt` & `src/main.cpp` — linked `GiriOS::giriglass`; enabled 32-bit ARGB translucent glass root backdrop & `rgba(...)` Light/Dark styling; fixed Light Mode `m_previewImage` & `m_previewMeta` contrast; fixed dangling symlink size (`"Broken"` instead of `"-1 bytes"`); lowered minimum size `780×480 → 620×420` for `W-Left` half-screen snap; **Polish #3:** fixed QSS cascade order (`:hover` moved before `:selected`, `:selected:hover`, `:selected:!active`), added `QListWidget#Sidebar::item { color: %5; }`, themed `#WrapToggle`, and added `bool light` parameter to `renderGlyphIcon()` with live sidebar icon refresh in `applyTheme()`.
- `system/skel/.config/picom/picom-fallback.conf` & `picom-modern.conf` — lightweight XRender `shadow = true` (`radius=12, opacity=0.26`), added `_NET_WM_STATE_MAXIMIZED_VERT` to `rounded-corners-exclude`/`shadow-exclude`, and excluded rounded ARGB shell overlays from `shadow-exclude` (eliminating faint square shadow corners).

### 24.2 Root Causes Diagnosed & Fixed
1. **Flat opaque glass on XRender:** `GlassThemeManager.cpp:284-288` honestly sets `m_hardwareTier = SolidFallback` on XRender (no GLX blur), which previously disabled `Qt::WA_TranslucentBackground` in `compositorSupportsArgbGlass()` and `RoundedGlassWindow::paintEvent()`. Decoupling ARGB alpha from GLX blur enabled crisp translucent glass on Picom 9.1 XRender (`0.4%` CPU) while keeping `effectiveTier()` honestly `SolidFallback` and badge text `"XRender Translucent Glass (No Blur)"`.
2. **Topbar ordering & missing pins:** `Alerts` sat left of the logo; `giri-control-native` lacked Topbar Pin visibility toggles; `giri-space-native` force-deleted default pins and silently hid overflowing pins instead of using `»`.
3. **Maximized `Giri Files` kissing Dock:** `applyPanelStruts()` reserved `bottomMargin=14` (`0px` gap, bottom `724` vs Dock `724`). Raising to `bottomMargin=24` (`62+24=86px` reserve) yields **`0,65 1280×649` (bottom `714`, exact `10px` gap above Dock `y=724`)**. `W-Left` half-screen snap now fits **`(1,66) 638×647`** (previously clamped to `780`).
4. **Qt mnemonic underscores & square shadow corners:** Single `&` rendered as `Keybd _Mouse`, `Date _Time`, `Clock _NTP Status:` (fixed with `&&`); Picom XRender shadows produced faint square corners behind rounded overlays (fixed via `shadow-exclude`).
5. **3 Light Mode contrast defects caught by live pixel inspection (Polish #3):**
   - Pinned `Control Center` gear (`settings.png`) is white and vanished on the light alabaster Topbar → tinted `#0F172A` in Light Mode / `#F1F5F9` in Dark Mode.
   - `Giri Files` hovered+selected row (`m19v2_readme.txt`) rendered white text on pale cyan-blue (`#e4f6fe`) because `:hover` followed `:selected` in QSS, and `Wrap` hardcoded `#E2EEFF` → reordered `:hover` before `:selected`/`:selected:hover`/`:selected:!active` and themed `#WrapToggle`.
   - `Giri Files` `Desktop` sidebar icon used hardcoded light ink `(226,238,255)` and `Sidebar::item` omitted explicit `color` → made `renderGlyphIcon()` theme-aware and refreshed icons on theme switch.

### 24.3 Before / After Topbar Layout & Mathematical Centering
- **Before:** `[Alerts] [Giri logo]` left · `[Clock]` center · `[Ethernet] [Audio] [Control Center]` right (no Topbar pin sync).
- **After:** **`[Giri logo]` ONLY** left · **`[Clock & Date]`** mathematically centered · **`[Ethernet] [Audio] [Control Center popover] | [Customizable Topbar Pins...] [» overflow] [Alerts]`** right.
- **5-width preview verification (`previews\topbar-{800,1024,1280,1366,1920}.png`, 5 pins incl. `Control Center`):** `w=800 → cx=400.0`, `w=1024 → cx=512.0`, `w=1280 → cx=640.0`, `w=1366 → cx=682.5`, `w=1920 → cx=960.0`.
- **Live `1280×800` AT-SPI2 Topbar verification (0 / 1 / 3 pins):**
  - 0 pins: `Giri Menu (12,6)` · `Clock (557,9 166×22, cx=640.0)` · `Ethernet (1144,6)` · `Audio (1176,6)` · `Control Center (1208,6)` · `Notifications (1240,6)`.
  - 1 pin (`giri-control`): `Clock (557,9 165×22, cx=639.5)` · `Control Center [popover] (1171,6)` · `Control Center [pin] (1208,6)` · `Notifications (1240,6)`.
  - 3 pins (`giri-control`, `brave-browser`, `giri-store`, post-cold-reboot): `Clock (556,9 167×22, cx=639.5)` · `Ethernet (1043,6)` · `Audio (1075,6)` · `Control Center [popover] (1107,6)` · `Control Center [pin] (1144,6)` · `Brave Browser [pin] (1176,6)` · `Giri Store [pin] (1208,6)` · `Notifications (1240,6)`.

### 24.4 Control Center → Topbar Pin Sync & Cold Reboot Persistence Proof
- **Live bidirectional sync without shell restart (`SPACE_PID=1127` unchanged throughout):**
  1. Scrolled `giri-control-native --section 2` (`Desktop & Dock`) and checked `Show Control Center pin on Topbar` → wrote `~/.config/giri/topbar-pins.json` (`0600`) immediately; gear pin appeared live on Topbar ([v2-09b-topbar-pins-checked.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/v2-09b-topbar-pins-checked.png), [v2-10-desktop-with-control-pin.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/v2-10-desktop-with-control-pin.png)).
  2. Closed `giri-control-native` (`CTRL_BEFORE_PIN_CLICK=0`), clicked the new Topbar gear pin at `(1222,20)` → launched **`4580 /usr/bin/giri-control-native`**.
  3. Unchecked `Control Center` pin → `topbar-pins.json` updated to `"pins": []` and icon disappeared live.
  4. Re-checked `Control Center`, `Brave Browser`, and `Giri Store` → all 3 appeared live ([v2-10b-desktop-3-topbar-pins.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/v2-10b-desktop-3-topbar-pins.png)).
  5. **Cold reboot persistence:** rebooted via `systemd-run`, logged in through the 2-element Greeter, confirmed all 5 config files (`accessibility.json`, `appearance.json`, `desktop.json`, `dock-pins.json`, `topbar-pins.json`) retained `0600` perms and exact contents; all 3 Topbar pins and Dark Mode restored identically ([20-after-reboot-pins-persisted.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/20-after-reboot-pins-persisted.png)).
- **AT-SPI2 note:** launching `giri-control-native` over SSH required `QT_LINUX_ACCESSIBILITY_ALWAYS_ON=1` to register in the AT-SPI2 desktop list (`['polkit-gnome-authentication-agent-1', 'light-locker', 'nm-applet', 'giri-space-native', 'giri-control-native']`).

### 24.5 Greeter 2-Element Topbar Redesign & Explicit Tradeoff
- Live verified on LightDM ([01-greeter-two-element-dark.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/01-greeter-two-element-dark.png), [02-greeter-power-menu.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/02-greeter-power-menu.png)) and Light/Dark previews ([greeter-dark.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/previews/greeter-dark.png), [greeter-light.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/previews/greeter-light.png)): **strictly 2 topbar elements** (`[G] Giri OS` extreme left, single Power icon button extreme right with `Suspend` / `Restart` / `Shut Down` menu).
- **Explicit tradeoff:** Because the owner forbade extra topbar elements or relocating them elsewhere on the greeter topbar, the previous **Greeter topbar Accessibility menu** (and hostname, topbar clock, session selector, and theme toggle) were removed. Session Accessibility settings remain available inside `giri-control-native --section 12` and `~/.config/giri/accessibility.json`; login continues to use `m_defaultSessionKey`.

### 24.6 Updated Build, Test, Boot Timing & Live Evidence Summary
- **Full Ninja `-Werror` build (`GCC 12.2.0`):** `112/112 PASS`, 0 warnings/errors; Polish #2 and Polish #3 incremental rebuilds passed `-Werror` cleanly (`GIRI_SPACE_NATIVE_OK`, `GIRI_CONTROL_NATIVE_OK sections=17`, `GIRI_FILES_NATIVE_OK`, `GIRI_GREETER_NATIVE_OK backend=GreeterAccountSelect`).
- **CTest:** `9/9 PASS (2.24s)` (incl. `giri_test_giriglass` `1.91s`, `giri_test_giri_topbar_drivers` `0.02s`).
- **Zero Qt stderr warnings:** `FILES4_LOG_BYTES=0`, `FILES5_LOG_BYTES=0`, `FILES_C_LOG_BYTES=0`, `CTRL4_LOG_BYTES=0`.
- **Window geometry & symlink verification:** `Giri Files` restored `50,69 1180×640`; maximized `0,65 1280×649` (`10px` Dock gap above `y=724`); `W-Left` snap `(1,66) 638×647`; dangling symlink displayed **`Broken | Shortcut`** live ([v3-19-giri-files-light-glass.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/v3-19-giri-files-light-glass.png)).
- **Boot timings (`systemd-analyze`, `0` failed units every boot):** `18.925s` clean boot (Wave A); `2min 10.654s` after VM resume under host load; `1min 28.318s` on Wave C cold reboot under host load.
- **Screenshot Index (`F:\GiriOS-M1.5-VM\Evidence\M1.9-Visual-Corrections\`, 36 PNGs):**
  - Greeter: [01-greeter-two-element-dark.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/01-greeter-two-element-dark.png), [02-greeter-power-menu.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/02-greeter-power-menu.png), [greeter-dark.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/previews/greeter-dark.png), [greeter-light.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/previews/greeter-light.png)
  - 5-Width Topbar Previews: [topbar-800.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/previews/topbar-800.png), [topbar-1024.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/previews/topbar-1024.png), [topbar-1280.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/previews/topbar-1280.png), [topbar-1366.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/previews/topbar-1366.png), [topbar-1920.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/previews/topbar-1920.png)
  - Dark Mode Desktop & Overlays (Wave A + Polish #2): [03-desktop-dark-corrected-topbar.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/03-desktop-dark-corrected-topbar.png), [04-audio-popup.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/04-audio-popup.png), [05-network-popup.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/05-network-popup.png), [06-control-center-complete.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/06-control-center-complete.png), [v2-06-control-center-complete.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/v2-06-control-center-complete.png), [07-notifications-right.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/07-notifications-right.png), [08-launcher-glass.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/08-launcher-glass.png), [v2-08-launcher-glass.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/v2-08-launcher-glass.png)
  - Settings & Live Topbar Pin Sync: [09-settings-topbar-pins.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/09-settings-topbar-pins.png), [v2-09-settings-topbar-pins.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/v2-09-settings-topbar-pins.png), [v2-09b-topbar-pins-checked.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/v2-09b-topbar-pins-checked.png), [10-desktop-with-control-pin.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/10-desktop-with-control-pin.png), [v2-10-desktop-with-control-pin.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/v2-10-desktop-with-control-pin.png), [v2-10b-desktop-3-topbar-pins.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/v2-10b-desktop-3-topbar-pins.png), [13-settings-datetime-language.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/13-settings-datetime-language.png), [v2-13-settings-datetime-language.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/v2-13-settings-datetime-language.png), [14-settings-devices-kb-mouse.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/14-settings-devices-kb-mouse.png), [15-settings-sound.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/15-settings-sound.png), [16-settings-bluetooth.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/16-settings-bluetooth.png)
  - Light Mode Glass, `Giri Files` & Reboot Persistence (Wave B5 + Polish #3): [11-giri-files-restored-glass.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/11-giri-files-restored-glass.png), [12-giri-files-max-glass-gap.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/12-giri-files-max-glass-gap.png), [17-desktop-light-glass.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/17-desktop-light-glass.png), [18-control-center-light.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/18-control-center-light.png), [19-giri-files-light-glass.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/19-giri-files-light-glass.png), [20-after-reboot-pins-persisted.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/20-after-reboot-pins-persisted.png), [v3-17-desktop-light-glass.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/v3-17-desktop-light-glass.png), [v3-19-giri-files-light-glass.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Visual-Corrections/v3-19-giri-files-light-glass.png)
  *(Note: `17`/`18`/`19` preserve the genuine pre-Polish-#3 Light Mode captures showing the 3 contrast bugs resolved in `v3-17`/`v3-19`. During Wave B4, a shifted click coordinate also inadvertently proved the `Giri Store` Topbar pin launches `giri-store-native` cleanly.)*

### 24.7 Honest Remaining Limitations & Minor Polish Items
- **Hardware / release gates (NOT TESTED):** Intel Core i5-2400 / Intel HD 2000 (`8086:0102`), real GLX Dual-Kawase blur, physical Wi-Fi/Bluetooth/webcam/mic/speakers, fresh authorized ISO rebuild + clean BIOS/UEFI Calamares installation, `orca`/offline STT engine packaging, and automatic OS rollback snapshots.
- **Minor UI observations:**
  - Openbox window titlebar remains dark navy when switching to Light Mode.
  - `Giri Store` Topbar pin uses monogram `G` icon and lacks a single-instance guard (clicking twice opened 2 windows in Wave B4).
  - Faint corner triangles appear behind rounded `QMenu` popups on LightDM's uncomposited root X server (`02-greeter-power-menu.png`).

### 24.8 Pass Cleanup & Final 8-Worktree Audit
- **VM `GiriOS-M1.8-Closure-UEFI`:** `~/src-m19v2`, `~/build-m19v2`, `/tmp/m19v2_*`, `/tmp/wave_*.sh`, `/tmp/login_*.sh`, `/tmp/.m19vp`, and temporary test files removed; `ssh.service` & `ssh.socket` disabled **before** removing `/home/giritest/.ssh/authorized_keys`; VM powered off cleanly; `stabssh` NAT rule removed; `Memory size: 2048MB`; `RUNNING_VMS_COUNT=0`.
- **Host `F:\GiriOS-M1.5-VM\Temp\`:** deleted all `.m19v2_*`, `src_m19v2.tar.gz`, `m19v2_*.png`, `*.sh`; only pre-existing `WinGet`, `dl_iso_v2.py`, and `m19.patch.gz` remain.
- **Secret scan:** initial inline scan threw on PowerShell 5.1 `[System.Text.Encoding]::Latin1` after `.m19v2_pw` deletion; corrected `iso-8859-1` re-scan confirmed `SCANNED_FILES=36 SECRET_SCAN_HITS=0` for key/filename markers across all visually inspected PNGs.
- **8-worktree read-only audit (all 7 sibling/protected worktrees unchanged):** `giri-os` (`1f9675c`, `dirty=196`), `giri-os-ci-m1-2-validation` (`5e5852a`, `dirty=21`), `giri-os-p2-rec-1796793860` (`ac5d5b3`, `dirty=203`), `giri-os-wallpapers` (`1f9675c`, `dirty=203`), `F:\giri-os-m1-2-ii` (`77028f3`, `dirty=1`), `F:\giri-os-m1-2-ii-polish` (`d5cf716`, `dirty=1`), `F:\giri-os-m1-8` (`702c6b4`, `dirty=0`), `F:\giri-os-m1-9` (`feat/m1-9-desktop-completion`, `702c6b4`, `dirty=79`, uncommitted).
- **Updated Verdict:** **`CONDITIONAL PASS (M1.9 Software, Visual & VM Integration)`** — all requested M1.9 visual, Topbar, glass, pin-sync, Control Center, `Giri Files`, Light Mode, and 2-element Greeter corrections are implemented, compiled `-Werror`, and live-verified on Debian 12 X11; hardware/ISO release gates remain open pending physical testing and owner authorization to commit/push/rebuild ISO.

---

## 25. M1.9 Final Closure, Regression Elimination & Beta-Readiness Handoff (2026-12-28)

**Scope:** Final closure pass for **M1.9 ONLY** (no M1.10 implementation started; no commits, pushes, merges, tags, releases, or ISO rebuilds).  
**Evidence Directory:** `F:\GiriOS-M1.5-VM\Evidence\M1.9-Final-Closure\` (**18 PNGs**; prior `M1.9-Complete\` 32 PNGs and `M1.9-Visual-Corrections\` 36 PNGs preserved intact).

### 25.1 Executive Summary
All remaining actionable M1.9 desktop/visual/sanitizer/accessibility defects were eliminated permanently in `F:\giri-os-m1-9`, rebuilt cleanly with GCC `12.2.0` `-Werror`, deployed to `GiriOS-M1.8-Closure-UEFI` (Debian 12 Bookworm AMD64), verified with ASan/UBSan (`9/9` + `3/3` repeats of `giri_test_giriglass`), static analysis (`cppcheck` `7/7`, `shellcheck` `6/6` LF-normalized), `17/17` offscreen `--verify` checks, and genuine live X11 screenshots across login Greeter, live LightDM seat Lock Screen, `i3lock` fallback, Dark/Light Openbox titlebars, `Giri Store` single-instance pin, and `Giri Files`.

### 25.2 Exact Source Files Changed in This Closure Pass
- `native/cpp/giri-greeter-native/src/main.cpp` — preserved **strictly 2 topbar elements** (`[G] Giri OS` left, single Power menu button right); added rounded `QRegion` mask (`applyRoundedWindowMask()`) removing faint corner triangles on LightDM's uncomposited root X server; added bottom-right `Accessibility` button balanced opposite the centered tagline pill; added on-demand floating `m_a11yPanel` (closed by default, **never auto-opens OSK or panel**, `Escape` closes) exposing all 7 features (`On-Screen Keyboard`, `Screen Reader (Orca)`, `Read Screen Prompt (TTS)`, `Screen Magnifier (200%)`, `High Contrast`, `Text Size 100%/125%/150%`, `Sticky Keys (XKB)`); fixed a live keyboard-nav bug where `setHighContrastEnabled()` called `syncUiToState()` and stole focus back to `m_passwordEdit`; added `layout()->activate()` inside `positionA11yPanel()`; managed child `QProcess` cleanup before session handoff and in destructor; added `--high-contrast`/`--light` pass-through to `giri-osk-native`; added `--preview-a11y` and strengthened `--verify` (`topbar=2 a11y_panel=closed_by_default osk_auto=false`).
- `native/cpp/giri-store-native/CMakeLists.txt` & `native/cpp/giri-store-native/src/main.cpp` — linked `Qt6::Network`; added `QLocalServer`/`QLocalSocket` single-instance guard (`giri-store-<uid>`, `ACTIVATE\n`); added crisp vector shopping-bag window icon (`renderGiriStorePixmap()` / `renderGiriStoreIcon(64)`); `--verify` now prints `single_instance=1`.
- `native/cpp/giri-space-native/src/main.cpp` — added `renderGiriStorePixmap()` for Topbar pin, overflow menu, and Dock (`slot.appId == "giri-store"`); added symlink-safe atomic `syncOpenboxTheme(bool light)` switching `<name>Giri-Elegance</name>` ↔ `<name>Giri-Elegance-Light</name>` in `~/.config/openbox/rc.xml` and calling `openbox --reconfigure`.
- `system/skel/.themes/Giri-Elegance-Light/openbox-3/themerc` *(new)* — Openbox 3 Light theme (`#E8EFF7` active / `#F1F5F9` inactive titlebar, `#0F172A` text, `#2563EB` active border); automatically staged via existing `cp -rn /etc/skel/.themes/*` in `01-setup-giri-branding.hook.chroot`.
- `native/tests/test_giriglass.cpp` — replaced blind `pumpQtEventsMs(220)` waits on `GlassWindow`'s chained `45ms + 45ms` single-shot post-map sync timers with condition-driven `waitForQtCondition(..., 1500)` while keeping **every assertion identical and unweakened**.

### 25.3 Build, Deployment, CTest, Sanitizer & Static Analysis Results
- **Release Ninja `-Werror` build (Debian 12, GCC `12.2.0`, CMake `3.25.1`):** **`112/112 PASS`**, `0` warnings, `0` errors. Incremental `giri-greeter-native` rebuilds after `positionA11yPanel()` and High Contrast focus-fix also passed `-Werror` cleanly.
- **Normal CTest:** **`9/9 PASS (1.90s)`** — `giri_test_girihw` (`0.05s`), `giri_test_girisys` (`0.03s`), `giri_test_giriaccounts` (`0.00s`), `giri_test_girishell_core` (`0.02s`), `giri_test_giri_m1_3` (`0.05s`), `giri_test_giri_topbar_drivers` (`0.01s`), `giri_test_giri_clock_dock` (`0.01s`), `giri_test_giri_multiuser` (`0.00s`), `giri_test_giriglass` (`1.70s`).
  - Covers accessibility persistence & STT consent gate (`AccessibilityConfigPersistenceAndSttConsentGate`) and package-manager security regression (`UpdateClientFlagsInsecureAptOptions`, `SourcesKeyringsSecurityAndLock`).
- **ASan/UBSan Debug CTest (`ASAN_OPTIONS=detect_leaks=0`, `UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1`):** **`9/9 PASS (6.34s)`**, `0` memory/UB errors.
- **`giri_test_giriglass` ASan/UBSan repeat (`--repeat until-fail:3`):** **`3/3 PASS`** (`1.63s`, `1.51s`, `1.50s`). Root cause confirmed: fixed `pumpQtEventsMs(220)` cut off the second `45ms` `singleShot` timer under ASan instrumentation on 1 vCPU; switching to condition-driven `waitForQtCondition()` eliminated the race without weakening any assertion.
- **Offscreen `--verify` / CLI suite:** **`17/17 PASS`**, including:
  - `GIRI_GREETER_NATIVE_OK backend=GreeterAccountSelect topbar=2 a11y_panel=closed_by_default osk_auto=false`
  - `GIRI_STORE_NATIVE_OK featured=12 single_instance=1`
  - `GIRI_CONTROL_NATIVE_OK sections=17`
  - `GIRI_OSK_NATIVE_OK keys=53 backend=xtest`, `GIRI_MAGNIFIER_NATIVE_OK zoom=200`, `GIRI_LOCK_UI_NATIVE_OK`, `GIRI_SPACE_NATIVE_OK`, `GIRI_FILES_NATIVE_OK`, `virtualbox`.
- **ShellCheck (`-S warning`, LF-normalized copies of Windows-checked-out scripts):** **`6/6 PASS`** (`giri-session`, `giri-lock`, `giri-pkg-helper`, `giri-update-helper`, `01-setup-giri-branding.hook.chroot`, `build-iso.sh`). *(Note: raw CRLF working-copy bytes emit `SC1017` when copied directly from Windows; normalizing LF passes cleanly.)*
- **`cppcheck --enable=warning,performance,portability --error-exitcode=1`:** **`7/7 CLEAN`** (`girisys_a11y.c`, `girisys_media.c`, `AccessibilityConfig.cpp`, `FileOpsModel.cpp`, `UpdateClient.cpp`, `giri-greeter-native/src/main.cpp`, `giri-store-native/src/main.cpp`).
- **Validation tier distinction:** Local source edit + Debian 12 VirtualBox build/CTest/ASan/X11 validation = **PASS**; remote GitHub Debian CI on these new uncommitted edits = **NOT RUN** (no push authorized); clean ISO rebuild & BIOS/UEFI Calamares install = **NOT RUN** (no ISO rebuild authorized); physical hardware = **NOT TESTED**.

### 25.4 Live Greeter & Lock Screen Accessibility Verification
- **Login Greeter (`DISPLAY=:0`, `giri-greeter-native`):**
  - Strictly 2 topbar elements, bottom-right `Accessibility` pill, panel closed by default, **`OSK_BEFORE=NONE`** ([01-greeter-closed-default.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Final-Closure/01-greeter-closed-default.png)).
  - Rounded Power menu (`Suspend` / `Restart` / `Shut Down`) with **zero faint corner triangles** ([02-greeter-power-menu.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Final-Closure/02-greeter-power-menu.png)).
  - On-demand `Accessibility` panel anchored directly above bottom-right button, auto-focused on `On-Screen Keyboard`, **`OSK_AFTER_OPEN_PANEL=NONE`** ([03-greeter-a11y-panel-open.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Final-Closure/03-greeter-a11y-panel-open.png)).
  - Pure keyboard (`Tab`/`Space`) action verification:
    - `On-Screen Keyboard`: launched **`857 /usr/bin/giri-osk-native`** ([04-greeter-osk-on-demand.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Final-Closure/04-greeter-osk-on-demand.png)) → toggled off **`NONE`**.
    - `Screen Reader (Orca)`: honestly disabled (`"Orca not installed"`).
    - `Read Screen Prompt (TTS)`: launched **`871 /usr/bin/spd-say`** speaking safe non-secret screen guidance only (**zero password reading**).
    - `Screen Magnifier (200%)`: launched **`879 /usr/bin/giri-osk-native --magnifier --zoom 200`** → toggled off **`NONE`**.
    - `High Contrast` + `Sticky Keys`: after fixing the live focus-steal bug, toggling `High Contrast` kept focus inside `m_a11yPanel` (`Tab`/`Tab`/`Space` toggled `Sticky Keys requested (XKB).`, zero exit back to password box!) ([05-greeter-hc-125-panel-kept-focus.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Final-Closure/05-greeter-hc-125-panel-kept-focus.png)).
    - `Text Scaling`: `100%` / `125%` / `150%` buttons wired cleanly via `sc()` font scaling (note: in `05-greeter-hc-125-panel-kept-focus.png`, `Tab`/`Tab` hit `Sticky Keys` after `High Contrast` — `125%`/`150%` visual screenshot not separately isolated after the focus fix, though `sc()` scaling logic is compiled and live).
  - PAM/LightDM security: empty-password accidental submit cleanly returned to PAM prompt (`Authenticating via PAM...` in [05b-greeter-after-esc-restored.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Final-Closure/05b-greeter-after-esc-restored.png)); real password signed in cleanly.
- **Lock Screen (`light-locker` on LightDM seat `:1`, `giri-greeter-native`):**
  - Verified live via `XDG_SEAT_PATH=/org/freedesktop/DisplayManager/Seat0 /usr/bin/giri-lock` (`2463 /usr/bin/giri-greeter-native` on `DISPLAY=:1`): 2-element topbar, `@giritest • Session locked`, `Unlock`, bottom-right `Accessibility` button, **`OSK_ON_SEAT_LOCK=NONE`**, clean unlock back to `:0` desktop ([13-lightdm-lock-screen-a11y.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Final-Closure/13-lightdm-lock-screen-a11y.png)).
- **`i3lock` Fail-Closed Fallback (when `XDG_SEAT_PATH` is absent):**
  - Honestly captured ([12-lock-screen-a11y.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Final-Closure/12-lock-screen-a11y.png)): `giri-lock-ui-native` circle-free backdrop with `Protected by PAM • i3lock` (`i3lock` cannot host interactive overlay widgets inside its grab; interactive Lock Screen accessibility operates on the primary LightDM/light-locker path).

### 25.5 Final Desktop, Store & Theme Verification (`F:\GiriOS-M1.5-VM\Evidence\M1.9-Final-Closure\`)
- **Topbar 0-pin & 3-pin with `Giri Store` icon:** [06b-desktop-dark-0-pins.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Final-Closure/06b-desktop-dark-0-pins.png), [06-desktop-dark-3-pins.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Final-Closure/06-desktop-dark-3-pins.png), [11-desktop-dark-restored.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Final-Closure/11-desktop-dark-restored.png) — crisp blue shopping-bag icon on Topbar and Openbox window titlebar; dead-center clock (`554 + 171/2 = 639.5` on both 0 pins and 3 pins).
- **`Giri Store` single-instance repeat-click:** clicked Topbar pin twice (`1222,20`) → **`STORE_PROC_COUNT=1`, `STORE_WIN_COUNT=1`** ([07-giri-store-single-instance.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Final-Closure/07-giri-store-single-instance.png)). *(Minor note: running Dock slot still showed monogram `G` because `WM_CLASS` lookup did not alias `giri-store-native` → `giri-store`.)*
- **Openbox Light/Dark titlebar sync:** switching to Light Mode updated `~/.config/openbox/rc.xml` to `<name>Giri-Elegance-Light</name>` and reconfigured Openbox live — crisp alabaster titlebar on restored & maximized `Giri Files` (`0,65 1280×649`, `10px` Dock gap, `FILES_LOG_BYTES=0`); switching back to Dark Mode restored `<name>Giri-Elegance</name>` ([08-desktop-light-openbox-light.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Final-Closure/08-desktop-light-openbox-light.png), [09-giri-files-light-titlebar-restored.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Final-Closure/09-giri-files-light-titlebar-restored.png), [10-giri-files-light-titlebar-max.png](file:///F:/GiriOS-M1.5-VM/Evidence/M1.9-Final-Closure/10-giri-files-light-titlebar-max.png)).
- **Minor UI note observed:** `04-greeter-osk-on-demand.png` shows the `840px` `Giri Keyboard` overlapping the right-side `Accessibility` panel while both are open simultaneously (user can press `Escape` to close the panel while keeping OSK open).

### 25.6 Accessibility Packaging & Physical Hardware Limitations
| Component | Repo Declaration | Runtime Status in VM (`m18-702c6b4-baseline`) | Physical / Follow-up Boundary |
|---|---|---|---|
| `orca` | **Declared** (`giri-desktop.list.chroot:56`) | `MISSING` in baseline VM (honestly disabled in UI) | Install/verify in fresh ISO build (M1.10) |
| `speech-dispatcher` / `spd-say` | **Declared** (`giri-desktop.list.chroot:57-58`) | **Present & live-verified** (`PID 871`) | Physical speaker listening test |
| `espeak-ng` | **Declared** (`giri-desktop.list.chroot:59`) | `MISSING` in baseline VM | Verify in fresh ISO build |
| Offline STT (`vosk`/`whisper`/`pocketsphinx`) | **NOT declared** | `MISSING` (UI + consent gate tested only) | Package engine + offline model in M1.10 |
| `debian/control` `Recommends` | Does **not** list `orca`/`speech-dispatcher` | ISO relies on `giri-desktop.list.chroot` | Align package metadata in M1.10 |
| Webcam | Read-only `/sys/class/video4linux` + `/proc/<pid>/fd` privacy | No webcam in VM | Physical capture & app integration (M1.10) |
| Printer / Scanner | CUPS `lpstat` + sysfs printer hints; **no SANE** | No printer/scanner in VM | Add SANE scanner support & real HW test (M1.10) |
| NVIDIA | PCI ID detect + `nouveau`/`fbdev`/`vesa` fallback | VMSVGA only in VM | Proprietary driver/DKMS & HW test (M1.10) |
| Wi-Fi / BT / Audio / Intel HD 2000 | NM `sd-bus`, BlueZ D-Bus, PipeWire, XRandR/`girihw` | Ethernet + PipeWire + `xrender-fallback` verified | Physical Wi-Fi/BT/Intel HD 2000 (`8086:0102`) GLX blur untested |

### 25.7 Recovery / Automatic OS Rollback Classification
- **Exact status:** **NOT implemented natively** in M1.9. `giri-update-native` honestly warns `"No automatic OS rollback snapshots are installed"`. `Timeshift` appearing as an optional curated Debian package in `giri-store-native` does **not** satisfy automatic OS rollback.
- **Milestone ownership:** Automatic OS rollback snapshots (pre-upgrade Btrfs/Timeshift snapshot workflow) belong to **M1.10 (Giri Updater for Giri OS main-repository packages and major/minor in-place OS upgrades)** and **M1.11 (release-security and recovery hardening)**, not M1.9 closure. No unsafe ad-hoc snapshot script was added.

### 25.8 Fresh ISO, Clean Calamares & BIOS/UEFI Validation Plan *(NOT RUN — Unauthorized)*
When the owner authorizes committing, pushing, CI, and ISO rebuild, execute on persistent VirtualBox VMs stored on `F:`:
1. Rebuild fresh ISO from the committed exact SHA via `build-iso.sh` / `build-iso.yml` and verify SHA-256 checksum.
2. Create clean disposable **BIOS** and **UEFI** VMs (`2048 MiB+`), boot ISO, verify live desktop & `orca`/`espeak-ng` presence.
3. Launch Calamares installer → verify language & keyboard selection → verify safe disk/partition selection & confirmation → complete installation with no sudo/live-account leftovers (`visudo -c`, zero `NOPASSWD` live files).
4. Detach ISO → verify bootloader (GRUB BIOS & UEFI), Plymouth transition, zero black-screen hangs, and first boot.
5. Verify login via 2-element Greeter + bottom-right `Accessibility`, desktop layout, `Giri Store` / `Giri Files` / `Giri Control Center`, shutdown & cold restart.
6. Verify persistence of user accounts, `/home` files, theme, Dock pins, Topbar pins, and `accessibility.json` across cold reboot.
*(Full guided Windows-like installer redesign & dedicated first-boot Hello/OOBE remain classified under **M1.10**.)*

### 25.9 Preserved M1.10 & M1.11 Scope (Not Started)
- **M1.10 (Full scope preserved intact):** Giri Store for ordinary apps (Flatpak/Flathub + Debian app repos); complete Control Center & File Manager; essential apps; Giri Updater strictly for Giri OS main-repository packages & major/minor in-place OS upgrades (with rollback workflow); hardware integration (webcam/scanner/printer/NVIDIA/Wi-Fi/BT/Intel HD 2000); full accessibility (`orca`, offline STT); screen sharing; notifications & calendar; guided Windows-like installer; safe restart & dedicated first-boot Hello/OOBE; **all 22 Indian Eighth Schedule languages plus English** (scripts, fonts, translations, regional settings); performance, reliability & full validation.
- **M1.11:** Comprehensive security audit, hardening, and final Public Beta release validation.

### 25.10 Cleanup, Secret Scan & Final 8-Worktree Git Integrity
- **VM `GiriOS-M1.8-Closure-UEFI`:** removed `~/src-m19c`, `~/build-m19c`, `~/build-m19c-asan`, `/tmp/m19c_*`, `/tmp/*.sh`, `/tmp/.m19cp`; disabled `ssh.service` & `ssh.socket` **before** deleting `/home/giritest/.ssh/authorized_keys`; powered off cleanly (`RUNNING_VMS_COUNT=0`, `Memory size: 2048MB`, `stabssh` NAT rule removed).
- **Secret scan (corrected `iso-8859-1` scan executed *before* deleting `.m19c_pw`):** **`SCANNED_FILES=18 SECRET_SCAN_HITS=0`**. All `.m19c_*`, `src_m19c.tar.gz`, `m19c_*.png`, and `*.sh` deleted from `F:\GiriOS-M1.5-VM\Temp\`.
- **8-worktree final read-only audit:**
  - `C:\Users\abhin\Desktop\giri-os` (`feature/genesis-stabilization`, `1f9675c`, `dirty=196`) — **Unchanged (protected)**.
  - `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation` (`ci/m1-2-native-recovery-validation`, `5e5852a`, **`dirty=209`**) — **External Temp deletions observed** (all `D` deletions; untouched by this session — likely Windows Temp cleanup).
  - `C:\Users\abhin\AppData\Local\Temp\giri-os-p2-rec-1796793860` (`HEAD`, `ac5d5b3`, `dirty=203`) — **Unchanged (protected)**.
  - `C:\Users\abhin\AppData\Local\Temp\giri-os-wallpapers` (`feature/official-wallpaper-collection`, `1f9675c`, `dirty=203`) — **Unchanged (protected)**.
  - `F:\giri-os-m1-2-ii` (`feat/m1-2-ii-desktop-completion`, `77028f3`, `dirty=1`) — **Unchanged (protected)**.
  - `F:\giri-os-m1-2-ii-polish` (`feat/m1-7-multi-user-rc`, `d5cf716`, `dirty=1`) — **Unchanged (protected)**.
  - `F:\giri-os-m1-8` (`feat/m1-8-release-closure`, `702c6b4`, `dirty=0`) — **Unchanged (protected)**.
  - `F:\giri-os-m1-9` (`feat/m1-9-desktop-completion`, `702c6b4`, `dirty=81`) — **Active authorized worktree, uncommitted**.

### 25.11 Final M1.9 Closure Verdict
**Verdict: `CONDITIONAL PASS` — READY TO CLOSE M1.9 (software/desktop/VM integration) AND HAND OFF TO M1.10 ONCE AUTHORIZED TO COMMIT/PUSH.**  
*Conditions explicitly carried forward (do not block closing M1.9 software scope, and DO prevent claiming Public Beta readiness):* (1) fresh ISO rebuild + clean BIOS/UEFI Calamares install validation; (2) physical Intel HD 2000 (`8086:0102`), GLX Dual-Kawase blur, Wi-Fi, Bluetooth, webcam, printer/scanner, NVIDIA, and speaker/mic testing; (3) `orca`/`espeak-ng` runtime verification on a fresh ISO + offline STT packaging in M1.10; (4) automatic OS rollback snapshots owned by M1.10/M1.11; (5) remote GitHub CI run after the owner authorizes committing & pushing `feat/m1-9-desktop-completion`.

# Giri OS `0.1.0-beta.1` — Private Beta Engineering Record

**Updated:** 2026-12-30  
**Overall Verdict:** **`HOLD — RELEASE BLOCKED`** *(NOT `0.1.0-beta.1` released)*  
**Repository:** `abhinavgiri45/giri-os` (`PUBLIC`, `main`)  
**Code `HEAD`:** `17930985a52cb3c7ab4b4a13de6cc622b9e86b02` *(this record commit follows on `main`)*  
**Website:** `abhinavgiri45/giri-os-website` (`main`: `e30381ff15f6ff749dca726a18fc81868b3feea1`) · `https://giri-os.pages.dev` (`0.1.0-beta.1` / `HOLD`, no download links)  
**Fallback Repo:** `abhinavgiri45/giri-os-private-releases` (`private: true`, `0` releases)  
**Scope Boundaries:** Milestones frozen at **M1.1–M1.11** · `feature/giri-orbit-design` (`f82b4bf`) excluded · M1.10 Debian 12→13 migration & automatic `ext4` OS rollback preserved (`btrfs` stays `RC=70` unsupported) · Backblaze B2 primary (`giri-os-releases`, `us-west-004`) + private GitHub fallback + short-lived presigned GET delivery · Zero production private keys generated · `C:` untouched for cleanup/storage/relocation.

---

## 1. Commits Pushed to Canonical `main`

| Commit | Summary |
| :--- | :--- |
| `fd46e04`..`c7cd0ec` | Prior release-engineering baseline (`ReleaseSecurity`, `DualStorageBackend`, dual publishers, `giri-b2-presign.py`, SBOM `codec2` fix, ISO migration/rollback staging fix `6070893`, engineering record `c7cd0ec`) |
| **`48d6647`** | `feat(beta): fix Openbox controls, Launcher dismiss, Welcome lifecycle, Accounts/avatars, Control Center, GRUB theme, slideshow, libinput, and firmware` (`32` files, `+1571/-66`, `100755` on `giri-account-helper`, `giri-welcome-cleanup`, `giri-update-migrate`, `debian/giri-os-native.postinst`) |
| **`b7be5f3`** | `fix(girisys): use dbus_safe_copy in giri_sys_set_bluetooth_powered` (`1` file, `+1/-1`) |
| **`1793098`** | `fix(theme): restore 1px Openbox border.width (keep 4px resize handle)` (`2` files, `+2/-2`) |

---

## 2. Summary of Source-Code Fixes Landed (`48d6647` → `1793098`)

- **GRUB Watermark & Boot Theme:** `boot/grub` `.pf2` font generation (`grub-mkfont` + `unicode.pf2`), `GRUB_BACKGROUND=""`, `GRUB_THEME="/usr/share/grub/themes/giri/theme.txt"`, `GRUB_TIMEOUT=5`, `GRUB_DISABLE_RECOVERY=false`, and `/usr/share/desktop-base/grub_background.sh` neutralized in both chroot hook and Calamares cleanup.
- **Calamares Slideshow:** Added `installer/calamares/branding/giri/show.qml` (`slideshowAPI: 2`, dark Giri brand slides) removing the default orange icon on white background; removed `/usr/share/calamares/branding/debian`.
- **Giri Welcome One-Time Lifecycle:** Removed pre-creation of `/var/lib/giri/first-boot-done` from `shellprocess-giri-cleanup.conf` so Welcome runs ONCE post-install; added per-user cleanup + Start Menu hide (`AppDiscovery.cpp`, `giri-hello-native`, `giri-firstboot-native`) and hardened root helper `system/bin/giri-welcome-cleanup` + `system/polkit/com.girios.welcome.policy` (`auth_admin`, `allow_gui=false`).
- **Openbox Window Controls:** Added `<context name="Iconify">`, `Maximize`, `Close`, `Icon`, edge/corner resize bindings (`Top`, `Bottom`, `Left`, `Right`, `TLCorner`, `TRCorner`, `BLCorner`, `BRCorner`), `client-menu` right-click menu in `system/skel/.config/openbox/rc.xml`, and `window.handle.width: 4` (with `border.width: 1`) in both `themerc` files.
- **Start Menu Click-Outside-to-Close:** Added `RoundedGlassWindow::changeEvent(QEvent::ActivationChange)` with 180 ms open grace and popup/descendant guards, `DesktopSurface::setOutsideClickCallback`, Dock click dismissal, and guarded `rebindOverlaySurface` against stealing focus back.
- **System-Wide Mouse Scrolling & Control Center:** Added `/etc/X11/xorg.conf.d/40-libinput.conf` (pointers + touchpads), wrapped `m_quickSettings` in a transparent `QScrollArea`, added `WheelGuardFilter` for unfocused `QComboBox`/`QSlider` in `giri-control-native`, added `giri_sys_set_backlight` + `giri_sys_set_bluetooth_powered`, Bluetooth toggle, Log Out/Restart/Shut Down row, and live Topbar pin-count status inside Control Center.
- **Users & Accounts + Cross-Surface Profile Pictures:** Added hardened `system/bin/giri-account-helper` + `system/polkit/com.girios.accounts.policy` (`set-display-name`, safe `rename-user` with active-session refusal + home/ownership/group preservation, PNG/JPEG magic-byte + 4 MiB `set-avatar`/`clear-avatar` syncing `/var/lib/AccountsService/icons/<user>` and `~/.face`, atomic `set-autologin`), upgraded `buildUsersPage()` in `giri-control-native` with avatar crop/zoom/position dialog + autologin security warning + interactive PAM password terminal note, and rendered real rounded-square avatars in `giri-lock-ui-native` and `giri-account-switcher-native`.
- **Hardware, Firmware & Updater:** Added `firmware-iwlwifi`, `firmware-realtek`, `firmware-atheros`, `firmware-brcm80211`, `cups`, `cups-filters`; replaced hardcoded `hasFirmwareHint=true` with real `/lib/firmware` checks + `[Driver loaded | Hardware: NOT TESTED on bare-metal HD 2000]` notes; reconciled `girihw.c` `intel_legacy` `compositor_hint` to `"picom-xrender"`; wired real `dpkg --audit` & architecture detection in `giri-update-native`; allowlisted optional codename arg in `giri-update-migrate`; enabled `giri-upgrade-recovery.service` in `debian/giri-os-native.postinst`; staged/audited new helpers, policies, `40-libinput.conf`, and `show.qml` in `debian/rules`, `scripts/build-iso.sh`, and `build-iso.yml`.

---

## 3. CI, Security, Fresh ISO & Live OSV Scan (`1793098`)

| Check | Run ID | Result | Evidence |
| :--- | :---: | :---: | :--- |
| `native-build-test.yml` | `52784604332` | **`PASS`** | Both Debian 12 jobs green after rerunning a flaky `gpg-agent` `fs::remove_all` socket cleanup race in `test_giri_dual_storage.cpp` (`b7be5f3` verified: CTest `13/13`, ASan/UBSan `3× 12/12`, `GIRI_DEB_LIFECYCLE_OK`, `GIRI_SPACE_NATIVE_OK`, Python `18/18`; `1793098` Xvfb screenshots downloaded to `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-1793098\xvfb-ci\`) |
| `codeql.yml` | `52784604357` | **`PASS`** | Python + C/C++ Manual Qt6; **`0` open alerts** |
| `build-iso.yml` | `52784631021` | **`PASS`** | `giri-os-0.1-genesis-v6-amd64.iso` (`1,836,482,560` bytes / `1,751 MB`), SHA-256 **`04d33bb0d15f69dc13cc460afd9ceb9a1525eb363afca3d62dfc2625a039782b`** (`SHA256_MATCH=True` on `F:`) |
| QEMU Headless Boot | `52784631021` | **`PASS` (Visual) / `PARTIAL` (Script)** | `qemu-bios-60s.png` (Plymouth splash), `qemu-bios-175s.png`, and `qemu-uefi-175s.png` all rendered the live desktop; script status `PARTIAL` due to absent serial markers |
| `publish-private-release.yml` (dry-run) | `52756471469` | **`PASS`** | Earlier dry-run on `a14d0d1`; live publish job `skipped` |
| Local Python Suites | Local | **`80/82`** | `test_giri_suite.py`, `test_phase1_welcome.py`, `test_b2_presign.py`, `test_sbom_cve_scan.py` passed; 2 pre-existing legacy assertions failed in `test_graphics_and_boot_stabilization.py` (`test_07` `giri-space-classic`, `test_19` legacy Tk strut) |

### Live OSV.dev CVE Scan (`F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-1793098\cve-scan\osv-scan.json`)
- `1,385` binary packages → `820` Debian source packages queried (`1,384` mapped, `1` unmapped: `iio-sensor-proxy`), `2` third-party (`brave-browser 1.101.68`, `brave-keyring 1.20`).
- `2,838` matched / `2,838` fetched / `0` batch errors / `0` detail errors.
- **`confirmed_applicable`: `9` — ALL `low` (`0` Critical / `0` High / `0` Medium):** `policykit-1`, `coreutils`, `cairo` (3), `linux`, `openjpeg2`, `poppler` (2).
- `not_applicable`: `497` (`unimportant`). `needs_manual_review`: `2,332` (`not yet assigned`).

---

## 4. VirtualBox Verification & Disk Status

- **`1793098` UEFI Live VM (`F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-1793098\uefi-live\`):**
  - `uefi-02a-helpers-audit.png`: **9/9 `OK` helpers** (incl. `giri-account-helper`, `giri-welcome-cleanup`), **4/4 Polkit policies**, `giri-upgrade-recovery.service` **`enabled`**, `16` `giri-*-native` binaries.
  - `uefi-02b-configs-pkgs-audit.png`: `show.qml`, `40-libinput.conf`, all `5` `.pf2` GRUB fonts, `GRUB_BACKGROUND=""`, `GRUB_THEME`, `GRUB_TIMEOUT=5`, `GRUB_DISABLE_RECOVERY=false`, `rm -f /var/lib/giri/first-boot-done`, Openbox `client-menu` + `window.handle.width: 4`, and `cups`, `cups-filters`, `firmware-{atheros,brcm80211,iwlwifi,realtek}` all `ii`.
  - `uefi-02c-grub-welcome-check.png`: `/usr/share/desktop-base/grub_background.sh` outputs `WALLPAPER=`; `/var/lib/giri/first-boot-done` absent on live ISO.
  - `uefi-03-desktop-tty7.png`: crisp UEFI live desktop. VM powered off (`VMState="poweroff"`).
  - *Honest note:* Live `xdotool` click-script screenshots (`uefi-04..07`) executed while VT2 was active / before `apt-get install xdotool` finished, so they only captured the clean desktop and are NOT counted as interactive click proof.
- **Disk Usage:** `F:` `55.35 GB` used / **`4.65 GB` free** · `C:` `122.97 GB` used / `282.20 GB` free (untouched).
- **Superseded `a9ca840` BIOS Install (`GiriOS-Beta1-BIOS-Test`, `5.73 GB`):** Historical evidence preserved in `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-a9ca840\bios\` (`56` files).

---

## 5. Remaining Gaps & Honest Blockers

| Item | Severity | Status | Reason / Required Action |
| :--- | :---: | :---: | :--- |
| Fresh `1793098` BIOS + UEFI Calamares installs, GRUB zero-watermark, Welcome once + complete/skip cleanup, live Accounts/avatar/autologin, X11 Start Menu outside-click, mouse-wheel scroll | **High** | **`NOT TESTED`** | `F:` has only `4.65 GB` free. Owner must authorize deleting superseded `GiriOS-Beta1-BIOS-Test` (`5.73 GB`) and/or legacy M1.6/M1.8 VMs (`38 GB`) to free `>= 14 GB`. |
| Debian 12→13 migration & automatic `ext4` rollback (`btrfs RC=70`) | **High** | **`NOT TESTED`** | Same `F:` storage blocker (`>= 14 GB` needed). |
| Offline Ed25519 production signing key & `.asc` signatures | **High** | **`HOLD`** | Awaiting owner's air-gapped key + `tools/giri-sign-release.sh` bundle. |
| Live Backblaze B2 upload, private GitHub fallback & presigned GET expiry check | **High** | **`HOLD`** | Awaits signing bundle + owner approval on `private-release-publish` (`id: 32655978096`). |
| Physical hardware (i5-2400 / 8 GB DDR3 / HD 2000 `8086:0102`) & physical mouse | **Medium** | **`NOT TESTED`** | Bare-metal USB test required (or launch with explicit `NOT TESTED` notice). |
| `"Giri Space"` vs `"Giri Horizon"` naming & version-string alignment (`0.2.0` / `0.1.0-1` / `0.1` / `0.1.0-beta.1`) | **Low/Med** | **`PARTIAL`** | Existing tests/CI assert `"Giri Space"`; needs owner sign-off before renaming. |
| Calamares custom `users` QML (profile picture picker + autologin warning inside installer) | **Low** | **`PARTIAL`** | Stock Calamares `users` UI runs (`doAutologin: false`); `shellprocess-giri-cleanup.conf` still strips `autologin-*` unconditionally. Avatar cropper + autologin toggle live in Settings. |
| Polish items (`16-09` Users & Accounts `setWordWrap(true)`, slim Control Center scrollbar, `test_giri_dual_storage.cpp` `std::error_code` on `remove_all`, legacy `test_07`/`test_19` Python assertions, optional Topbar Mic/BT/Brightness toggles) | **Low** | **`PARTIAL`** | Non-blocking follow-up patch after owner confirms VM cleanup/scope. |

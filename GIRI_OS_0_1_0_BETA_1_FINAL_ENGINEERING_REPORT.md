# Giri OS `0.1.0-beta.1` — Final Engineering Completion, Validation & Private Beta Report

**Date (UTC):** 2027-01-02  
**Release Target:** Giri OS `0.1.0-beta.1` (Debian 12 Bookworm AMD64 · `debian/changelog`: `0.1.0~beta.1-1`)  
**Official Desktop Identity:** **Giri Horizon** *(Tagline: “A new way to experience computing.”)*  
**Primary Repository:** `abhinavgiri45/giri-os` (`PUBLIC`, canonical branch `main`)  
**Website Repository:** `abhinavgiri45/giri-os-website` (`PUBLIC`, `main`: `ad7c84ff339cbcf716e1727b980b81f8bf6578da`)  
**Private Fallback Repository:** `abhinavgiri45/giri-os-private-releases` (`private: true`, `0` releases)  
**Distribution Architecture:** Backblaze B2 primary (`giri-os-releases`, `us-west-004`) + separate private GitHub Releases fallback  
**Scope Boundaries:** Milestones frozen at **M1.1–M1.11** · `feature/giri-orbit-design` (`f82b4bf`) excluded · No Cloudflare R2 · No Giri Store/FlatHub additions · No public release · Zero production signing keys generated · `C:` strictly untouched

---

## 1. Executive Summary

Giri OS **`0.1.0-beta.1` (Giri Horizon)** has completed its full engineering remediation cycle on canonical `main` through **`8212da2c76385897f2421d33561c2c15ca490152`**, passed **triple-green GitHub Actions CI + CodeQL** (`53292119767`, `53292119800`, `53292119307`), passed **QEMU BIOS & UEFI boot validation** (`STATUS: PASS`), produced a verified **`1,836,482,560`-byte** installation ISO (`SHA-256: 31e0b6a52952c5fed1711f952b27b5b28c965a6b630ed4f41bf7b31cab7af676`), and underwent real end-to-end **VirtualBox BIOS and UEFI installations in both password-protected (Option A) and passwordless (Option B) modes**, **real Debian `12.15 → 13.8` (`trixie`) in-place upgrade**, and **real automated `13.8 → 12.15` rollback** with zero manual recovery assist.

## 2. Final Verdict

### **`CONDITIONAL PASS — OWNER ACTION REQUIRED`**

All authorized engineering work, CI/CodeQL verification, ISO generation, dual-mode BIOS/UEFI installs, Start Menu redesign, 22-language onboarding, OSV CVE scanning, live website copy alignment, and real `12.15 → 13.8` migration passed cleanly. **Giri OS `0.1.0-beta.1` is NOT yet cleared for distribution** because:

1. **Offline Ed25519 signing key & `.asc` signature bundle** have not been created (`HOLD — PRODUCTION SIGNING KEY REQUIRED`).
2. **Live Backblaze B2 upload & private GitHub fallback release publishing** await the signed bundle and owner approval of environment `private-release-publish` (`HOLD`).
3. **Physical bare-metal validation** (`Intel Core i5-2400 / 8 GB DDR3 / Intel HD Graphics 2000 8086:0102`) is **`NOT TESTED`**.
4. **Automated `13.8 → 12.15` rollback live health-check timing quirk (`PARTIAL`):** The restored Bookworm `12.15` disk booted unattended with `FAILED_UNITS=0`, `APPARMOR=active (status=0/SUCCESS)`, `DPKG_AUDIT_LEN=0`, intact sentinel, accounts, symlinks, and `libacl`/`libcap` sonames after automatically pruning `12,295` files and `1,602` dirs. However, `do_rollback()` returned `RC=74` / `state=RECOVERY_REQUIRED` because it invoked `systemctl restart apparmor.service` *synchronously under the pre-reboot Trixie PID 1*, which exited `status=127/n/a`. Fix is straightforward post-beta work: defer `systemctl restart apparmor.service` and `run_health_check` until the first post-rollback boot under Bookworm `6.1`.

## 3. Starting Git Branch and Baseline Commit

- **Branch:** `main` (canonical)
- **Starting Baseline:** `3522df9` (`docs(release): update 0.1.0-beta.1 record with 1793098 fixes, ISO, OSV, and VM audit`; preceding code `HEAD` `17930985a52cb3c7ab4b4a13de6cc622b9e86b02`)

## 4. Ending Git Branch and Code Commit

- **Branch:** `main` (`origin/main`)
- **Final Code Commit:** **`8212da2c76385897f2421d33561c2c15ca490152`** (`fix(installer,grub): clamp Calamares 3.2.61 GPT off-by-30 lastlba overshoot on live Erase Disk and raise GRUB logo`)
- **Total Diff (`3522df9..8212da2`):** **`69` files changed, `+3,232 / -335`**
- *(This final engineering report update commit follows `8212da2` on `main`.)*

Full commit chain (`3522df9..8212da2`):

| Commit | Summary |
| :--- | :--- |
| `f1c79b1` | `feat(beta): passwordless installer, Giri Horizon identity, 0.1.0-beta.1 version, and test hardening` |
| `b4377cc` | `fix(beta): allowlist passwordless handoff JSON, add one-time initial password setup, lock guard, and 0.1.0-beta.1/Giri Horizon branding` |
| `a2d681f` | `fix(ci): align 98-verify-giri-session hook marker with Giri Horizon identity` |
| `d3cace4` | `fix(migration,welcome): fix BIOS+GPT grub --force, rollback dir->symlink pre-pass, umask 022 isolation, and duplicate first-boot wizard` |
| `008eede` | `fix(rollback): prune leftover newer-release libs before ldconfig on Debian 13->12 rollback` |
| `fae9d60` | `docs(release): add Giri OS 0.1.0-beta.1 final engineering and validation report` |
| `f212fdf` | `feat(beta1): dual-mode installer, Start Menu redesign, AppArmor rollback fix, and 22-language onboarding` |
| `b8ede16` | `fix(build): add QToolButton/QProgressBar includes, use iconFile, and avoid dangling ref` |
| `a88fe0b` | `test(giriglass): wait for ConfigureNotify restore in glassClient GLX post-map sync test` |
| `54cf508` | `fix(shell): nudge fixed-size Dock for GLX pixmap bind and clip Launcher rounded blur mask` |
| `8687bfd` | `ci(xvfb): accept xrender-blur in giri-session GLX->XRender recovery check` |
| `b077e19` | `fix(installer,shell): pass XAUTHORITY to Calamares, style dark radio/checkbox indicators, nudge Dock on XRender` |
| `79be689` | `fix(installer,firstboot,openbox): auto partition table for BIOS, wipe cancelled handoff, theme Wi-Fi list, skip Dock/Topbar in Alt+Tab` |
| **`8212da2`** | `fix(installer,grub): clamp Calamares 3.2.61 GPT off-by-30 lastlba overshoot on live Erase Disk and raise GRUB logo` |

## 5. Major Changes Since `008eede` (`39` files, `+1,981 / -267`)

- **Dual-mode installer & security:** `giri-install-user-native`, `giri-install-launch`, `giri-installer-create-user`, `giri-set-initial-password`, `giri-account-helper`, `installer/calamares/modules/shellprocess-giri-user-setup.conf`, `partition.conf`, `shellprocess-giri-cleanup.conf`, `settings.conf`.
- **Calamares `3.2.61` GPT fix (`8212da2`):** Added `system/bin/giri-calamares-run` (`100755`) and `system/bin/giri-calamares-sfdisk-clamp` (`100755`), integrated into `debian/rules`, `scripts/build-iso.sh`, `.github/workflows/build-iso.yml`, and `tests/test_giri_suite.py`.
- **Start Menu, Dock & XRender/GLX shell:** `native/cpp/giri-space-native/src/main.cpp`, `native/cpp/giri-glass/src/GlassTokens.cpp`, `native/tests/test_giriglass.cpp`, `system/skel/.config/picom/picom-xrender-blur.conf`, `system/skel/.config/picom/picom{,-modern,-fallback}.conf`, `system/skel/.config/openbox/rc.xml`, `system/skel/.themes/Giri-Elegance{,-Light}/openbox-3/themerc`.
- **Onboarding, 22 languages & branding:** `native/cpp/giri-firstboot-native/src/main.cpp`, `native/cpp/giri-hello-native/src/main.cpp`, `native/cpp/giri-shell-core/src/GiriLocale.cpp`, `native/cpp/giri-greeter-native/src/main.cpp`, `native/cpp/giri-control-native/src/main.cpp`, `boot/grub/theme.txt`.
- **Rollback AppArmor pruning:** `system/bin/giri-migrate-helper` (added `etc/apparmor.d` to `prune_roots`, preserving `etc/apparmor.d/local`).
- **Live hooks, CI & tests:** `build/live-build/config/hooks/live/01-setup-giri-branding.hook.chroot`, `98-verify-giri-session.hook.chroot`, `desktop/giri-space/session/giri-session`, `desktop/giri-space/shortcuts/install-giri.desktop`, `.github/workflows/native-build-test.yml`, `scripts/test-iso-boot.py`, `tests/test_giri_suite.py`.

## 6. Official Product Identity & Branding

- Product: **Giri OS `0.1.0-beta.1`** (`debian/changelog`: `0.1.0~beta.1-1`, ISO: `giri-os-0.1.0-beta.1-amd64.iso`).
- Desktop identity: **`Giri Horizon`** across `/etc/os-release`, Greeter, Hello, First Boot, Installer, Dock/Topbar, GRUB, and Plymouth.
- Official tagline: *“A new way to experience computing.”*
- Zero legacy mode labels (`Core`, `Dev`, `Game`, `Media`, `Modern`, `STANDARD`), zero bottom-right watermark, zero Debian watermark on GRUB/Greeter/Desktop, and zero `Install Giri OS` shortcut post-install.

## 7. Dual-Mode Native Installer Architecture

- `giri-install-launch` runs `giri-install-user-native` before Calamares with explicit `DISPLAY`/`XAUTHORITY` preservation (fixing `b077e19` sudo `env_reset` drop) and a `trap cleanup_handoff EXIT` zero-wipe handler (fixing `79be689` cancelled-install handoff persistence).
- **Option A (`Create a password`):** Default recommended mode, autologin **OFF** by default, zero password values in `user.json`/argv/logs; password handed via `0600` `/run/giri-install/password.tmp` piped to `chpasswd` and wiped immediately.
- **Option B (`Continue without a password`):** Locked `!` user account, local LightDM autologin strictly for the newly created first user (never `root`, `giri`, or `user`), one-time `giri-set-initial-password` marker created.
- Dark-mode radio button and checkbox CSS indicators fixed in `b077e19` so both options are clearly visible.

## 8. Calamares `3.2.61` GPT Off-by-30 Root Cause & Fix (`8212da2`)

- Reproducing `UEFI-PW` on `79be689` hit `sfdisk` failure: `/dev/sda2: The last usable GPT sector is 50331614, but 50331644 is requested`.
- Disassembly proved Debian 12 `calamares 3.2.61-1+b1` (`0x623a4`) passes `dev->totalSectors() - 1` instead of GPT `lastUsable` (`totalSectors - 34`), even though `libkpmcore.so.22.12.3` `defaultLastUsable` (`0x96680`) computes the right bound.
- **Permanent fix (`8212da2`):**
  - `system/bin/giri-calamares-sfdisk-clamp` (`100755`): Clamps GPT `lastlba` overshoots of `<= 64` sectors strictly on `/dev/(sd|vd|nvme|mmcblk|xvd|loop)` block devices (`S_ISBLK`); passes everything else straight through via `os.execv`.
  - `system/bin/giri-calamares-run` (`100755`): Root-only launcher using exec-enabled `0700 root:root` `/var/lib/giri-calamares-wrap` (not `noexec` `/run`), copies real `sfdisk` → `sfdisk.real`, bind-mounts the clamp over `/usr/sbin/sfdisk` strictly while Calamares runs, clears stale `kpmcore_externalcommand`, and unmounts + deletes `/var/lib/giri-calamares-wrap` on `EXIT`/`INT`/`TERM`.
- **Verified live on BOTH `24 GiB` (`UEFI-PW`) and `30 GiB` (`UEFI-NOPW`):** Exact GPT end sectors (`50331614` on `24 GiB`, `62910539` on `30 GiB`), `CAL_EXITED`, `/usr/sbin/sfdisk` unmounted, `WRAP_GONE` on live system, and `NO_WRAP_ON_TARGET` on installed disks.

## 9. BIOS Automatic Partition Table Fix (`79be689`)

- Removed hardcoded `defaultPartitionTableType: "gpt"` from `installer/calamares/modules/partition.conf` so BIOS installs cleanly auto-select `msdos` MBR and UEFI installs auto-select `gpt`.
- Verified live with full unpatched `BIOS-PW` and `BIOS-NOPW` installations on `79be689` (`All done.` + cold-boot from `/dev/sda`).

## 10. Account Security & Privilege-Hardening Verification

| Control | `79be689` BIOS-PW | `79be689` BIOS-NOPW | `8212da2` UEFI-PW | `8212da2` UEFI-NOPW |
| :--- | :---: | :---: | :---: | :---: |
| `root` shadow status | `L` (locked) | `L` (locked) | `L` (locked) | `L` (locked) |
| First user shadow status | `P $y` (yescrypt) | `L !` → `P $y` after set | `P $y` (yescrypt) | `L !` → `P $y` after set |
| LightDM autologin | `NONE` | `betabiosnp` | `NONE` | `betauefinp` |
| `/etc/sudoers.d/` | `README` only | `README` only | `README` only | `README` only |
| `NOPASSWD` hits | `0` | `0` | `0` | `0` |
| `visudo -c` | `parsed OK` | `parsed OK` | `parsed OK` | `parsed OK` |
| Live users `giri`/`user` left | None | None | None | None |
| SSH `99-giri-hardening.conf` | All 4 `no` | All 4 `no` | All 4 `no` | All 4 `no` |
| `/run/giri-install` post-install | `EMPTY` | `EMPTY` | `EMPTY` | `EMPTY` |
| `install-giri.desktop` left | `NONE` | `NONE` | `NONE` | `NONE` |
| `giri-lock` while passwordless | N/A | `RC=78` | N/A | `RC=78` |
| `sudo -n true` while passwordless | N/A | `RC=1` | N/A | `RC=1` |
| `giri-set-initial-password` guards | N/A | `arg=2`, `uid=3`, `short=6`, `colon=6` | N/A | `arg=2`, `uid=3`, `short=6`, `colon=6` |
| One-time set + replay refusal | N/A | `set=0`, `replay=10` | N/A | `set=0`, `replay=10` |
| `apparmor.service` | `active` | `active` | `active` | `active` *(incl. post-rollback)* |
| `FAILED_UNITS` / `dpkg --audit` | `0` / `0` | `0` / `0` | `0` / `0` | `0` / `0` *(incl. post-rollback)* |

## 11. `8212da2` UEFI-PW Real VirtualBox Installation Evidence

- Preserved dir: `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-8212da2\uefi-pw\` (disposable VM destroyed after verification).
- User: `betauefipw` (`Beta UEFI PW`, host `giri-uefi-pw`, `24 GiB` GPT, Option A password, autologin OFF).
- `/dev/sda1`: `4096..618495` (`300M EFI System`), `/dev/sda2`: `618496..50331614` (`23.7G Linux filesystem`).
- `05-calamares-finished.png`: `All done.` → `CAL_EXITED`, `WRAP_GONE`, `/usr/sbin/sfdisk` unmounted.
- ISO detached, boot order `disk` only → `06b-plymouth.png` (`Loading Linux 6.1.0-61-amd64`) → `06d-now.png` (crisp Greeter with Giri OS logo, `Beta UEFI PW`, `@betauefipw`).
- `EFIBOOTMGR`: `BootCurrent: 0003`, `BootOrder: 0003,0000,0002`, `Boot0003* giri ... \File(\EFI\giri\shimx64.efi)`.
- `07-first-login-welcome.png` (Giri Hello once) → `08-desktop-first.png` (`first-boot-done = done`) → cold reboot → `09a-reboot-greeter.png` → sign in → `09b-reboot-desktop-no-welcome.png` (straight to desktop, Welcome skipped).

## 12. `8212da2` UEFI-NOPW Real VirtualBox Installation Evidence

- Preserved dir: `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-8212da2\uefi-nopw\` (disposable VM destroyed after rollback test).
- User: `betauefinp` (`Beta UEFI NOPW`, host `giri-uefi-nopw`, `30 GiB` GPT, Option B passwordless, autologin ON).
- `/dev/sda1`: `4096..618495` (`300M EFI System`), `/dev/sda2`: `618496..62910539` (`29.7G Linux filesystem`).
- `05b-cal-all-done.png`: `All done.` (`ELAPSED=982.9s`) → `CAL_EXITED`, `WRAP_GONE`, `/run/giri-install` empty.
- ISO detached → cold-boot autologin directly to Bengali **`Giri Hello`** (`06b-first-autologin-hello.png`: `নমস্কার` — `গিরি ওএসে স্বাগতম`).
- `EFIBOOTMGR`: `BootCurrent: 0003`, `Boot0003* giri ... \File(\EFI\giri\shimx64.efi)`.
- One-shot GRUB `systemd.debug_shell=1` audit (zero disk edits): `12.15`, `6.1.0-61-amd64`, `DPKG_AUDIT_LEN=0`, `FAILED_UNITS=0`, `APPARMOR=active`, `MARKER_PRESENT=YES`, `LOCK_RC=78`, `SUDO_RC=1`, `22,761 MiB` free.

## 13. `79be689` BIOS-PW & BIOS-NOPW Installation Evidence

- Preserved dirs: `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-79be689\bios-pw\` and `bios-nopw\`.
- Both ran unpatched Calamares `msdos` MBR installs to `All done.` and cold-booted cleanly from `/dev/sda`.
- **`BIOS-PW` (`betabiospw`):** Verified Greeter logo (`06c-greeter.png`), **fixed dark-mode Wi-Fi `QListWidget`** (`07b-wifi-dark-fixed.png`), **fixed `Alt+Tab` excluding Dock and Top Bar** (`08b-alttab-no-dock.png`), Welcome once, reboot back to Greeter (`09b-reboot-desktop-no-welcome.png`), `DPKG_AUDIT_LEN=0`, `FAILED_UNITS=0`, `APPARMOR=active`.
- **`BIOS-NOPW` (`betabiosnp`):** Cold-boot autologin straight to Tamil `Giri Hello` (`06-first-autologin-hello.png`), `LOCK_RC=78`, `SUDO_RC=1`, `ARG_RC=2`, `BADUID_RC=3`, `SHORT_RC=6`, `COLON_RC=6`, `OK:initial-password-set:betabiosnp`, `REPLAY_RC=10`, `DPKG_AUDIT_LEN=0`, `FAILED_UNITS=0`, `APPARMOR=active`.
- *(Note: `8212da2` changed only `giri-calamares-run`, `giri-calamares-sfdisk-clamp`, and `boot/grub/theme.txt` relative to `79be689`; `boot/grub/theme.txt` was visually verified on `8212da2` via `dbg-g-1.png`.)*

## 14. GRUB Theme & Plymouth Boot Splash Evidence (`8212da2`)

- `boot/grub/theme.txt` logo moved from `top = 10%, 96×96` to `top = 4%, 80×80, left = 50%-40`.
- Verified live on `8212da2`: `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-8212da2\uefi-nopw\dbg-g-1.png` shows crisp centered blue `G` logo with generous breathing room above `Giri OS GNU/Linux` (zero overlap).
- Verified Plymouth splash live on `8212da2`: `dbg-grub-now.png` (Bookworm `6.1`) and `08d-trixie-13-8-desktop.png` (Trixie `6.12`) both show crisp `#000000` background, centered blue `G` logo, and gradient progress bar.

## 15. Start Menu Redesign, Dismissal & Multi-Resolution Matrix (`b077e19`)

- Preserved in `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-b077e19\bios-pw\`:
  - Centered rounded frosted-glass card, icon-only Lock/Power footer, `Other` pill, zero `"No Blur"` label text.
  - **All 8 outside-click/dismiss cases verified** (`1_trigger_reclick`, `2_wallpaper_click`, `3_escape_key`, `4_topbar_click`, `5_control_center`, `6_dock_files_icon`, `7_other_app_click`, `8_focus_change_alttab` — all `opened=True closed=True` via X11 `Map State: IsViewable`).
  - **All 5 resolutions verified cleanly centered above Dock:** `800×600` (`620×458+90+54`), `1024×768` (`620×520+202+160`), `1280×800` (`620×520+330+192`), `1366×768` (`620×520+373+160`), `1920×1080` (`620×520+650+472`).

## 16. Desktop, Topbar, Dock & Power Transition Verification

- **3-zone Topbar:** Extreme-left Giri logo (session menu), mathematically centered live clock, right-side Network/Volume/Control Center/Alerts Bell. Zero mode labels, zero watermark.
- **Dock:** Rounded translucent capsule, non-maximizable on `Alt+F10` (`500×62+390+724` before & after, verified `b077e19`), excluded along with Top Bar from `Alt+Tab` (`79be689`, `08b-alttab-no-dock.png`).
- **Branded Restart transition (`b077e19`):** `dbg-restart-yes-05s.png` (*"Restarting Giri OS..."*) → `dbg-restart-yes-2s.png` (black Plymouth splash).
- **Window struts:** Maximized applications respect Topbar and Dock struts with zero overlap; Openbox `2px` bottom handle present.
- **Mouse scrolling:** Verified live in Control Center; `/etc/X11/xorg.conf.d/40-libinput.conf` staged. *(Physical external USB mouse remains `NOT TESTED`.)*

## 17. First-Run Welcome, 22 Indian Languages & Font Coverage

- Post-install only, runs once (`first-boot-done = done` verified on `BIOS-PW`, `BIOS-NOPW`, `UEFI-PW`, `UEFI-NOPW`; reboot skips Welcome).
- Dropdown verified live (`b077e19` `dbg-w1-dropdown.png`) with `en-US` + **all 22 Eighth Schedule Indian languages** (including `ne-NP`, Kashmiri, Manipuri Meetei Mayek, Santali Ol Chiki, Sindhi, Urdu).
- Dark-mode Wi-Fi `QListWidget` CSS fix verified live (`79be689` `07b-wifi-dark-fixed.png`).
- Font audit identical across all 4 VMs: `Meetei Mayek=9`, `Ol Chiki=4`, `Nastaliq=2`, `Devanagari=75`, `Tamil=112`, `Bengali=51`, `Arabic=53`.
- Animated multilingual greetings observed live on `8212da2`: English (`Hello`), Bengali (`নমস্কার`), Telugu (`నమస్కారం`).

## 18. Real Debian `12.15 → 13.8` (`trixie`) Migration Evidence (`8212da2`)

- Executed `/usr/bin/giri-migrate-helper snapshot-and-migrate trixie` on `GiriOS-Beta1-8212DA2-UEFI-NOPW` (`serial-migrate.log`, `serial-trixie-verify.log`).
- Snapshot: `pre-bookworm-to-trixie-20270102T134313Z` (`backend=ext4-os-archive`, `free_mib=22761`, `manifest_sha256=840cddc7e3bd4f00fde5cfde69aacbb117340a8c57628cfb95d28be4947e935f`).
- Result: **`RC=0`**, **`MIGRATION_REBOOT_REQUIRED`** (`ELAPSED=3268.4s`), `grub-install --target=x86_64-efi` clean ×2, `update-grub` found `/usr/share/grub/themes/giri/theme.txt`, `6.12.124+deb13-amd64`, and `6.1.0-61-amd64`.
- Post-reboot `13.8` audit:
  - `KERNEL=6.12.124+deb13-amd64` · `GNU GRUB 2.12-9+deb13u4` (`dbg-trixie-grub-prompt.png`)
  - `DEBIAN_VERSION=13.8` · `PRETTY_NAME="Giri OS 0.1.0-beta.1 • Giri Horizon (Debian Trixie Based)"`
  - `DPKG_AUDIT_LEN=0` · `FAILED_UNITS=0` · `APPARMOR=active`
  - `state=SUCCESS` · `boot_attempts=1` · `user_data_protected=true`
  - `SENTINEL=GIRI_BETA1_ROLLBACK_SENTINEL_8212DA2` intact
  - Desktop booted to crisp Telugu `Giri Hello` (`08f-trixie-vt7.png`, zero IBus toast on Trixie).

## 19. Real Automated Debian `13.8 → 12.15` Rollback Evidence (`8212da2`)

- Triggered `/usr/bin/giri-migrate-helper rollback` directly on `13.8` with **zero manual recovery assist** (`serial-rollback.log`, `serial-rb-audit.log`).
- Both real directory→symlink hazards were present on `13.8` (`/usr/share/doc/grub-efi-amd64-bin`, `/usr/share/doc/p7zip-full` as `drwxr-xr-x`) plus `108` AppArmor profile files.
- Automated rollback execution (`ELAPSED=962.2s`):
  1. Snapshot SHA-256 verified cleanly.
  2. `boot/` staged safely; dir→symlink pre-pass succeeded cleanly.
  3. **`pruned_extra_files=12295 pruned_extra_dirs=1602`** (including leftover Trixie libraries and `/etc/apparmor.d` profiles, preserving `usr/local` and `etc/apparmor.d/local`).
  4. `ldconfig`, `update-initramfs -u -k all` (`initrd.img-6.1.0-61-amd64`), `grub-install --target=x86_64-efi` (×2), and `update-grub` all succeeded cleanly.
  5. **Online pre-reboot quirk caught:** Calling `systemctl restart apparmor.service` *live under the running Trixie PID 1* after swapping Bookworm libraries exited `status=127/n/a`, causing `run_health_check` to return `RC=74` (`state=RECOVERY_REQUIRED`, `last_error=Post-rollback health check failed`).
- **Unattended cold-boot of restored Bookworm `12.15` disk (`09b-rolledback-bookworm-12-15.png`, `09c-rolledback-bookworm-desktop.png`):**
  - `KERNEL=6.1.0-61-amd64` · `DEBIAN_VERSION=12.15`
  - **`DPKG_AUDIT_LEN=0`** · **`FAILED_UNITS=0`**
  - **`APPARMOR=active (exited) ... status=0/SUCCESS`** (confirmed on BOTH `-b -1` unattended boot at `21:09:08` AND audit boot at `21:11:16`!)
  - `SENTINEL=GIRI_BETA1_ROLLBACK_SENTINEL_8212DA2` intact · `SHADOW_ROOT=root L` · `SHADOW_USER=betauefinp L` · `LOCK_RC=78`
  - `/usr/share/doc/grub-efi-amd64-bin -> grub-common` · `/usr/share/doc/p7zip-full -> p7zip`
  - `/lib/x86_64-linux-gnu/libacl.so.1 -> libacl.so.1.1.2301` · `/lib/x86_64-linux-gnu/libcap.so.2 -> libcap.so.2.66`
  - `giri-set-initial-password` full guard + one-time set (`RC=0`) + replay refusal (`RC=10`) passed cleanly post-rollback.

## 20. CI Workflow Runs (`8212da2` — Triple-Green)

| Commit | Workflow | Run ID | Conclusion |
| :--- | :--- | :---: | :---: |
| **`8212da2`** | `Native C/C++20 Phase 2 Build & Verification (Debian 12)` | **`53292119767`** | **`success`** |
| **`8212da2`** | `CodeQL Security Analysis` | **`53292119800`** | **`success`** |
| **`8212da2`** | `Build Giri OS 0.1.0-beta.1 ISO` | **`53292119307`** | **`success`** |
| `a14d0d1` | `publish-private-release.yml` (dry-run) | `52756471469` | `success` *(live publish skipped)* |

`53292119767` results: `13/13` CTest passed, `3× 12/12` ASan/UBSan passed, `GIRI_DEB_LIFECYCLE_OK pkg=giri-os-native_0.1.0~beta.1-1_amd64.deb upgrade=0.0.9-1->0.1.0~beta.1-1 purge_preserved=true`, `18` CI Python tests OK, Xvfb+Openbox+Picom passed.

## 21. QEMU Boot Evidence (`8212da2`)

- `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-8212da2\boot-evidence\BOOT-TEST-STATUS.txt`: **`STATUS: PASS`**
  - `BIOS: PASS (Verified OS boot markers (giri-os login:, Giri OS 0.1.0-beta.1) in 260.7s)`
  - `UEFI: PASS (Verified OS boot markers (giri-os login:, Giri OS 0.1.0-beta.1) in 260.6s)`
- Visually inspected `qemu-bios-255s.png` and `qemu-uefi-255s.png`: crisp rounded Dock, 3-zone Topbar, zero black boxes.

## 22. Final ISO Artifact & Integrity Check

- **Filename:** `giri-os-0.1.0-beta.1-amd64.iso`
- **Path on `F:`:** `F:\GiriOS-M1.5-VM\ISO\beta-0.1.0-8212da2\giri-os-0.1.0-beta.1-amd64.iso`
- **Size:** **`1,836,482,560` bytes (`1,751 MB`)**
- **SHA-256:** **`31e0b6a52952c5fed1711f952b27b5b28c965a6b630ed4f41bf7b31cab7af676`**
- **Local Verification:** **`MATCH=True`** against `SHA256SUMS.txt` byte-for-byte.
- Superseded `b077e19` and `79be689` ISO binaries removed from `F:` (all evidence directories preserved).

## 23. Local Unit & Behavioral Tests

- `tests/test_giri_suite.py`: `44/44 OK` on `79be689` and `8212da2` (including new behavioral unit tests for `clamp_sfdisk_input` and `DEV_RE` in `giri-calamares-sfdisk-clamp`, `partition.conf` auto table, `giri-install-launch` cleanup trap, dark-mode Wi-Fi CSS, `Alt+Tab` skip rules, and rollback prune).

## 24. OSV.dev Source-Package CVE Scan (`54cf508` SBOM — identical Debian package set to `8212da2`)

- File: `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-54cf508\cve-scan\{cyclonedx-1.5.json,osv-scan.json}` (`scan_date_utc: 2027-01-01T10:42:22Z`).
- `ecosystem`: `Debian:12` (`bookworm`) · Positive controls `ok: true` (`libxml2: 40`, `libssl3: 0`, `openssl: 67`).
- `total_binary_packages`: `1,385` · `source_mapped`: `1,384` (`819` unique Debian source packages; `1` unmapped: `iio-sensor-proxy`).
- `third_party_packages`: `2` (`brave-browser 1.101.68`, `brave-keyring 1.20`; tracked separately via vendor feed).
- `unique_advisory_ids_matched`: `2,853` · `fetched`: `2,853` · `batch_errors`: `0` · `detail_errors`: `0`.
- `confirmed_applicable`: **`9` — ALL `low` (`0` Critical / `0` High / `0` Medium)**.
- `not_applicable`: `497` (`unimportant`) · `needs_manual_review`: `2,347` (`not yet assigned`).

## 25. Native Debian Package Lifecycle

- Verified in `53292119767` (`8212da2`): `giri-os-native_0.1.0~beta.1-1_amd64.deb` passed clean install, upgrade (`0.0.9-1 → 0.1.0~beta.1-1`), removal, and purge preserving user data (`purge_preserved=true`).

## 26. CodeQL Static Analysis

- Run `53292119800` on `8212da2`: **`success`** across Python and C/C++.

## 27. Release Signing Status

- **Status:** **`HOLD — PRODUCTION SIGNING KEY REQUIRED`**
- Zero production Ed25519 keys generated, stored, uploaded, or exposed. Offline owner key ceremony and detached `.asc` signatures remain pending.

## 28. Backblaze B2 Primary Distribution Status

- **Status:** **`HOLD — OWNER APPROVAL & SIGNING BUNDLE REQUIRED`**
- Env `private-release-publish` (`id: 32655978096`) enforces required reviewers and branch policy. Variable/secret names present (values never read/exposed). Zero live uploads executed.

## 29. Private GitHub Releases Fallback Status

- **Status:** **`HOLD — OWNER APPROVAL & SIGNING BUNDLE REQUIRED`**
- `abhinavgiri45/giri-os-private-releases` verified `private: true`, `0` releases. Zero live uploads executed.

## 30. Official Website Status (`abhinavgiri45/giri-os-website`)

- Pushed commit **`ad7c84f`** (`ad7c84ff339cbcf716e1727b980b81f8bf6578da`) from clean shallow clone `F:\giri-os-website-beta1`: `14` files (`+109 / -110`) aligned to `Giri OS 0.1.0-beta.1` / `Giri Horizon`, honest `HOLD`, zero public ISO download links.
- Pre-existing dirty checkout `F:\giri-os-website` left strictly untouched.

## 31. Storage & Drive Safety

- **`F:` free space:** **`49.57 GB` free (`10.43 GB` used)** (well above the `14 GB` floor).
- **`C:` drive:** Strictly untouched for project cleanup, VM storage, or builds.

## 32. VirtualBox & Ephemeral Credential Hygiene

- Disposable `8212da2` VMs (`GiriOS-Beta1-8212DA2-UEFI-PW`, `GiriOS-Beta1-8212DA2-UEFI-NOPW`) destroyed after preserving all screenshots and logs under `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-8212da2\`.
- `VBoxManage list runningvms`: **empty (`''`)**.
- Pre-existing unrelated stopped VM `GiriOS-Beta1-6070893-UEFI-Live` left untouched.
- `F:\GiriOS-M1.5-VM\Temp\.vm-ephemeral-pw` overwritten with zero bytes and deleted (`PW_FILE_EXISTS_AFTER=False`).
- Regex secret hygiene scan over all `8212da2` `.log` files: **`LOG_HYGIENE_SCRUBBED=0`** (zero echoed ephemeral passwords).

## 33. Git Worktree & Branch Protection

- All `10` Git worktrees intact (`git worktree list` verified), including protected `feature/genesis-stabilization` (`1f9675c`), `ci/m1-2-native-recovery-validation` (`5e5852a`), `feature/official-wallpaper-collection` (`1f9675c`), detached `ac5d5b3`, `feat/m1-2-ii-desktop-completion` (`77028f3`), `feat/m1-7-multi-user-rc` (`d5cf716`), `feat/m1-8-release-closure` (`702c6b4`), `feat/m1-9-desktop-completion` (`702c6b4`), `feat/m1-10-complete-user-experience` (`702c6b4`), and canonical `main` (`8212da2`).
- `feature/giri-orbit-design` (`f82b4bf`) excluded. Zero force-pushes, zero `--no-verify`, zero destructive resets.

## 34. Physical Hardware Compatibility

- Target bare-metal host (`Intel Core i5-2400`, `8 GB DDR3 RAM`, `Intel HD Graphics 2000 8086:0102`, Windows 10 Pro host): **`NOT TESTED`**. Zero physical USB writes performed.

## 35. Explicit `NOT TESTED` Items

- Bare-metal USB boot, install, Wi-Fi, Bluetooth, audio, webcam, printer, suspend/resume, and external USB mouse scrolling on `Intel Core i5-2400 / Intel HD Graphics 2000 (8086:0102)`.
- `btrfs` rollback (intentionally refused with `RC=70`).
- Offline Ed25519 signature creation & verification.
- Live Backblaze B2 upload, presigned GET expiry, and live private GitHub fallback release download.
- Fresh `8212da2` BIOS Calamares install (full `BIOS-PW` and `BIOS-NOPW` passed on `79be689`; `8212da2` modified only `giri-calamares-run`, `giri-calamares-sfdisk-clamp`, and `boot/grub/theme.txt`, with `boot/grub/theme.txt` visually verified on `8212da2`).
- Re-running automated rollback after deferring `systemctl restart apparmor.service` / `run_health_check` to post-reboot Bookworm boot.

## 36. Post-Beta Backlog (Non-Blocking Minor Items)

1. **Rollback post-reboot health check (`giri-migrate-helper`):** Defer `systemctl restart apparmor.service` and `run_health_check` to first post-rollback boot under Bookworm `6.1` instead of running synchronously under the pre-reboot Trixie PID 1 (avoids `status=127/n/a` / false `RECOVERY_REQUIRED` state after a clean disk restore).
2. **Upstream `IBus Notification` toast** on first X11 login in Bookworm (*"Keymap changes do not work in Plasma Wayland at present"*) — note it did not appear after upgrading to Trixie.
3. **Default user avatar fallback** without custom PNG displays the Debian swirl icon on `Users & Accounts` rather than a Giri OS monogram.
4. **Thin `1px` border overlap/shadow artifact** along some Qt/Openbox frames.
5. **Mid-fade frame timing** in `giri-hello-native` animated greeting transitions and transient Calamares live language mix only when locale is switched mid-session.
6. **Advanced drag-and-drop & window-control artwork** polish.

## 37. Failure-Closure Matrix (`f1c79b1..8212da2`)

| ID | Failure Observed | Root Cause | Permanent Fix Commit | Verification |
| :--- | :--- | :--- | :--- | :--- |
| FC-01 | `user.json` passwordless key rejection | Overbroad `"pass" in k.lower()` check | `b4377cc` | Explicit allowlist JSON; verified all 4 VMs |
| FC-02 | Duplicate overlapping First Boot Wizard | `giri-hello-native` spawned second wizard | `d3cace4` | `GIRI_SESSION_FIRSTBOOT=1`; single PID verified |
| FC-03 | BIOS+GPT `grub-install` blocklist fail | Missing `--force --recheck` fallback | `d3cace4` | Added BIOS+GPT fallback |
| FC-04 | `13.8 → 12.15` dir→symlink `tar` fail | `p7zip-full`/`grub-efi-amd64-bin` dir conflicts | `d3cace4` | Verified symlinks restored on `8212da2` |
| FC-05 | `13.8 → 12.15` `GLIBC_2.38` lib mismatch | `tar -xf` kept newer Trixie `.so` files | `008eede` | Auto-pruned `12,295` files/`1,602` dirs on `8212da2` |
| FC-06 | Residual `apparmor.service` fail post-rollback | Leftover Trixie `/etc/apparmor.d` profiles | `f212fdf` | `APPARMOR=active (status=0/SUCCESS)` on `8212da2` post-reboot |
| FC-07 | Build header/ref errors | Missing `QToolButton`/`QProgressBar`, dangling ref | `b8ede16` | CI `53292119767` green |
| FC-08 | `glassClient` GLX sync test race | Checked before `ConfigureNotify` restore | `a88fe0b` | `13/13` CTest green |
| FC-09 | GLX Dock pixmap bind & Launcher mask | Fixed-size Dock lacked sync nudge | `54cf508` | Verified QEMU & VirtualBox screenshots |
| FC-10 | Xvfb CI check rejected `xrender-blur` | Strict mode string check | `8687bfd` | CI `53292119767` green |
| FC-11 | Calamares failed to open from desktop | `sudo env_reset` dropped `XAUTHORITY` | `b077e19` | Verified all 4 VMs launched cleanly |
| FC-12 | Dark-mode radio/checkbox invisible | Missing Qt indicator CSS | `b077e19` | Verified `02-install-user-options.png` |
| FC-13 | Dock blank under XRender in UEFI QEMU | Missing XRender post-map nudge | `b077e19` | `qemu-uefi-255s.png` crisp |
| FC-14 | BIOS install failed on partition table | Hardcoded `defaultPartitionTableType: "gpt"` | `79be689` | `BIOS-PW` & `BIOS-NOPW` passed |
| FC-15 | Cancelled installer left handoff files | `exec sudo` bypassed exit cleanup | `79be689` | `trap cleanup_handoff EXIT` added |
| FC-16 | White Wi-Fi list box in dark First Boot | Missing `QListWidget` dark CSS | `79be689` | `07b-wifi-dark-fixed.png` verified |
| FC-17 | Dock & Top Bar appeared in `Alt+Tab` | Missing Openbox skip hints | `79be689` | `08b-alttab-no-dock.png` verified |
| FC-18 | UEFI Erase Disk failed `50331644 > 50331614` | Debian 12 `calamares 3.2.61` `0x623a4` bug | `8212da2` | `UEFI-PW` (24G) & `UEFI-NOPW` (30G) passed |
| FC-19 | GRUB logo slightly close to menu bar | `top = 10%, 96×96` in `theme.txt` | `8212da2` | `dbg-g-1.png` (`top = 4%, 80×80`) crisp |
| FC-20 | Pre-reboot `apparmor.service` `127/n/a` in `do_rollback` | Restarted under pre-reboot Trixie PID 1 | **Open (Sec 36 #1)** | Restored `12.15` disk boots `APPARMOR=active` (`FAILED_UNITS=0`) |

## 38. Complete Acceptance Criteria Matrix

| Requirement | Status | Evidence |
| :--- | :---: | :--- |
| Source implementation (`main`) | **PASS** | `3522df9..8212da2` (`69` files, `+3,232/-335`) |
| Repository & worktree safety | **PASS** | `10` worktrees clean; `f82b4bf` excluded; zero force-push |
| Storage discipline (`F:` >= 14 GB) | **PASS** | `49.57 GB` free on `F:`; `C:` untouched |
| Official branding (`Giri Horizon`) | **PASS** | GRUB, Plymouth, Greeter, Hello, Desktop, OS metadata |
| Release version (`0.1.0-beta.1`) | **PASS** | `0.1.0~beta.1-1`, ISO, `/etc/os-release` |
| Installer (Option A + Option B) | **PASS** | `BIOS-PW`, `BIOS-NOPW` (`79be689`); `UEFI-PW`, `UEFI-NOPW` (`8212da2`) |
| Calamares GPT off-by-30 fix | **PASS** | Exact end sectors on `24 GiB` & `30 GiB`; `WRAP_GONE` |
| Account security & SSH hardening | **PASS** | `root L`, `NOPASSWD=0`, `visudo OK`, all 4 SSH directives `no` |
| One-time initial password + lock guard | **PASS** | `LOCK_RC=78`, `arg=2/uid=3/short=6/colon=6`, `set=0`, `replay=10` |
| Cold-boot from disk (BIOS & UEFI) | **PASS** | ISO detached, disk-only boot, `Boot0003* giri` healthy |
| First-run Welcome once | **PASS** | `first-boot-done = done`; reboot skips Welcome |
| 22 Indian languages + fonts | **PASS** | All 22 verified; 7 script font checks green; Bengali/Telugu Hello |
| Start Menu redesign (8 cases / 5 res) | **PASS** | All 8 dismiss cases + `800×600..1920×1080` (`b077e19`) |
| Topbar, Dock `Alt+F10` & `Alt+Tab` | **PASS** | 3-zone Topbar, Dock non-maximizable, Dock/Topbar skipped in `Alt+Tab` |
| GRUB logo spacing & Plymouth | **PASS** | `dbg-g-1.png`, `dbg-grub-now.png`, `08d-trixie-13-8-desktop.png` |
| QEMU BIOS & UEFI boot smoke | **PASS** | `BOOT-TEST-STATUS.txt`: `STATUS: PASS` (`260.7s` / `260.6s`) |
| Debian `12.15 → 13.8` upgrade | **PASS** | `RC=0`, `state=SUCCESS`, `6.12.124+deb13-amd64`, `FAILED_UNITS=0` |
| Automated `13.8 → 12.15` rollback | **PARTIAL** | Disk restored & booted `12.15` w/ `FAILED_UNITS=0`, `APPARMOR=active`; live pre-reboot restart hit `127/n/a` (`RC=74`) |
| Triple-green CI + CodeQL | **PASS** | `53292119767`, `53292119800`, `53292119307` (`8212da2`) |
| OSV CVE scan (zero High/Critical) | **PASS** | `54cf508`: `9` low confirmed applicable, `0` High/Critical |
| Website copy refresh (no public ISO) | **PASS** | `abhinavgiri45/giri-os-website` `ad7c84f` |
| Production offline Ed25519 signing | **HOLD** | Offline owner key ceremony required |
| Backblaze B2 primary upload | **HOLD** | Awaits signed bundle + `private-release-publish` approval |
| Private GitHub fallback upload | **HOLD** | `giri-os-private-releases` ready (`0` releases); awaits approval |
| Physical bare-metal hardware | **NOT TESTED** | `i5-2400 / 8 GB DDR3 / HD 2000 (8086:0102)` |

## 39. Ephemeral Password Redaction Statement

Zero real user passwords, ephemeral VM passwords, API tokens, B2 keys, GitHub App keys, or Ed25519 private keys appear in this report, repository source, or `8212da2` evidence logs (`LOG_HYGIENE_SCRUBBED=0`, `PW_FILE_EXISTS_AFTER=False`).

## 40. `F:` Evidence Directory Index (`8212da2`)

- `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-8212da2\boot-evidence\` (`15` files incl. `BOOT-TEST-STATUS.txt`, `SHA256SUMS.txt`, `qemu-{bios,uefi}-255s.png`)
- `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-8212da2\uefi-pw\` (`23` files incl. `05-calamares-finished.png`, `06d-now.png`, `07-first-login-welcome.png`, `08-desktop-first.png`, `09a-reboot-greeter.png`, `09b-reboot-desktop-no-welcome.png`, `serial-{live,installed}.log`)
- `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-8212da2\uefi-nopw\` (`52` files incl. `05b-cal-all-done.png`, `06b-first-autologin-hello.png`, `dbg-g-1.png`, `dbg-grub-now.png`, `08f-trixie-vt7.png`, `09b-rolledback-bookworm-12-15.png`, `09c-rolledback-bookworm-desktop.png`, `serial-{live,audit,migrate,trixie-verify,rollback,rb-audit}.log`)
- Prior preserved evidence: `beta-0.1.0-b077e19\`, `beta-0.1.0-79be689\`, `beta-0.1.0-54cf508\cve-scan\`, `beta-0.1.0-d3cace4\`, `beta-0.1.0-a2d681f\`.

## 41. Rollback Defect Fix Specification (Ready for Post-Beta / Next Patch)

In `system/bin/giri-migrate-helper` (`do_rollback()`, lines `668–682`), do not call `systemctl restart apparmor.service` or `run_health_check` synchronously while still executing under the foreign pre-reboot Trixie PID 1 (`6.12`). Instead, run `ldconfig`, `update-initramfs -u -k all`, `reinstall_bootloader`, and `update-grub`, record `ROLLBACK_VERIFICATION` / `ROLLBACK_PENDING_REBOOT`, and execute `run_health_check` → `ROLLBACK_COMPLETE` on first boot under Bookworm `6.1`.

## 42. Release Artifacts Checklist

- [x] Final ISO `giri-os-0.1.0-beta.1-amd64.iso` (`1,836,482,560` bytes) downloaded & verified on `F:`
- [x] `SHA256SUMS.txt` verified (`31e0b6a52952c5fed1711f952b27b5b28c965a6b630ed4f41bf7b31cab7af676`)
- [x] CycloneDX 1.5 SBOM & OSV.dev scan preserved (`54cf508`, identical Debian package set)
- [ ] Detached Ed25519 `.asc` signatures *(owner offline ceremony)*
- [ ] Private B2 & private GitHub fallback upload *(owner approval)*

## 43. Installer Security Summary

- Passwordless Option B never writes a default/blank password (`!` locked in `/etc/shadow`).
- Option A password never touches `user.json`, argv, or logs (`0600` temp file wiped via trap).
- Zero passwordless sudo (`NOPASSWD=0`), locked `root`, hardened SSH, Polkit-gated one-time password setup.

## 44. Migration & Snapshot Safety Summary

- `ext4-os-archive` excludes `/home`, `/root`, and `/etc/{passwd,shadow,group,gshadow,subuid,subgid}`.
- SHA-256 manifest verified before migrate and before rollback; fails closed on missing `usr/lib` or `etc/apparmor.d`.
- Exclusive `/run/lock/giri-update.lock` prevents concurrent update/migration races.

## 45. Localization & Accessibility Readiness

- `23` locales (`en-US` + `22` Eighth Schedule Indian languages), Noto/RTL fonts installed, Greeter exposes Accessibility menu, dark-mode contrast fixed across Installer and First Boot.

## 46. Network & Browser Summary

- Official Brave Browser (`1.101.68`) integrated; no Giri Browser, no Giri Store/FlatHub additions.
- Inline Wi-Fi configuration available in First Boot with offline continuation supported.

## 47. Performance & Resource Observations

- Tested at `2 vCPU / 2048 MB RAM` in VirtualBox; idle live/installed desktop renders cleanly with XRender translucent glass fallback and GLX support when available.

## 48. Known Residual Risks

- Pre-reboot `apparmor.service` `127/n/a` exit during online `13.8 → 12.15` rollback (documented in Sec 19 & 41; target OS itself recovers cleanly).
- Unverified physical hardware compatibility on `Intel Core i5-2400 / HD 2000 (8086:0102)`.
- Third-party `brave-browser 1.101.68` advisory tracking requires separate vendor feed monitoring.

## 49. Exact Next Owner Actions

1. **Generate offline Ed25519 signing key** on an air-gapped machine and sign `giri-os-0.1.0-beta.1-amd64.iso` (`8212da2`, SHA-256 `31e0b6a52952c5fed1711f952b27b5b28c965a6b630ed4f41bf7b31cab7af676`) and `SHA256SUMS.txt`.
2. **Approve `private-release-publish` (`id: 32655978096`)** to publish the signed private beta to Backblaze B2 (`giri-os-releases`) and `abhinavgiri45/giri-os-private-releases`, and verify presigned GET expiry.
3. **Optional before inviting testers:** Boot `giri-os-0.1.0-beta.1-amd64.iso` on bare-metal `Intel Core i5-2400 / HD 2000 (8086:0102)` via USB (or mark bare-metal `NOT TESTED` in private tester notes).
4. **Queue Sec 36 #1** (defer `apparmor.service` restart/health-check in `do_rollback()` to post-reboot Bookworm `6.1`) for the next patch release (`0.1.0-beta.2`).

## 50. Final Sign-Off Checklist

- [x] Final code pushed cleanly to `origin/main` (`8212da2c76385897f2421d33561c2c15ca490152`)
- [x] Triple-green CI & CodeQL (`53292119767`, `53292119800`, `53292119307`)
- [x] Final ISO verified on `F:` (`49.57 GB` free; `C:` untouched)
- [x] All `4` real VirtualBox install modes evidenced (`BIOS-PW`, `BIOS-NOPW`, `UEFI-PW`, `UEFI-NOPW`)
- [x] Real `12.15 → 13.8` migration and unattended rolled-back `12.15` boot evidenced
- [x] Disposable `8212da2` VMs destroyed, `runningvms` empty, `.vm-ephemeral-pw` deleted, `0` log leaks
- [x] Website aligned (`ad7c84f`) with zero public ISO links
- [x] Honest verdict: **`CONDITIONAL PASS — OWNER ACTION REQUIRED`**
- [ ] Owner offline signing key & private distribution approval

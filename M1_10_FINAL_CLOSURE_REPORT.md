# Giri OS M1.10 — Final Closure Report

**Report Date:** 2026-12-29  
**Worktree:** `F:\giri-os-m1-10` · **Branch:** `feat/m1-10-complete-user-experience` · **Base `HEAD`:** `702c6b4e9cfbeba6b76ec0e79eaf5e27d203a8a0` (`STAGED=0`, uncommitted)  
**Disposable Test Clone:** `GiriOS-M110-Migration-Clone` (`C:\GiriOS-Disposable-M110-Test\`, `40 GiB` GPT ext4, original `GiriOS-M1.8-Closure-UEFI` on `F:` **100% untouched**, both `poweroff`, `RUNNING_VMS_COUNT=0`)  
**Status:** **`M1.10 ENGINEERING & REAL-VM MIGRATION/ROLLBACK VALIDATED`** *(live Cloudflare R2 publishing remains externally **`BLOCKED`** pending eligible guardian account or no-card backend approval)*

> Earlier evidence preserved by reference: `M1_10_FINAL_CLOSURE_AND_M1_11_READINESS_REPORT.md`, `M1_10_GIRI_UPDATER_UNIVERSAL_MIGRATION_AND_ROLLBACK_REPORT.md`, and `M1_10_CLOUDFLARE_R2_BACKEND_INTEGRATION_REPORT.md`.

---

## 1. Real-World Bugs Caught & Permanently Fixed During Live Clone Acceptance

| Bug | Severity | Where Caught | Permanent Fix in `F:\giri-os-m1-10` |
|---|---|---|---|
| `TimeoutStartSec=600` killed `giri-upgrade-recovery.service` mid-extract (`SIGTERM` after 4 min `sha256sum` + 6 min `tar`) | **Critical** | Test A run 1 (`02c-test-a-final.log`) | Changed to `TimeoutStartSec=0` in `system/systemd/giri-upgrade-recovery.service` |
| GNU `tar --unlink-first` emitted `Cannot unlink: Directory not empty` on populated dirs (exit `2`) | **Critical** | Test A run 1 (`02c-test-a-final.log`) | Removed `--unlink-first` in `system/bin/giri-migrate-helper`; standard GNU `tar 1.34` extraction handles regular files & dirs cleanly |
| `rm -f /boot/vmlinuz-*` ran before `tar` finished, risking empty `/boot` on power loss | **Critical** | Test A run 1 (`02c-test-a-final.log`) | Staged `boot/` extraction first into `/var/lib/giri-update/boot-restore.$$`, copied into `/boot/`, pruned foreign kernels only after restore |
| UEFI `grub-install` omitted during `migrate` — Bookworm GRUB `2.06` `\EFI\Giri_OS\` & `\EFI\BOOT\` dropped to `grub>` against Trixie GRUB `2.12` modules | **Critical** | Test B reboot (`03c`/`03f-vbox-harddisk-grub.png`) | Added `reinstall_bootloader()` to `system/bin/giri-migrate-helper` (UEFI `--bootloader-id=<detected>` + `--removable`, plus BIOS parent-disk `grub-install`) |
| Debian 13 `base-files` overwrote `/etc/os-release` symlink to `ID=debian` | **High** | Test B verify (`03i-grub-fix-and-check.log`) | Added `preserve_giri_os_release()` to `system/bin/giri-migrate-helper` (restores Giri OS identity + `DEBIAN_CODENAME=${TARGET}`) |
| Third-party deb822 `.sources` (`brave-browser-release.sources`) & `.list` files not backed up/disabled | **High** | Pre-Test-B audit | Added `backup_and_transition_apt_sources()` + `Trusted: yes` check in `system/bin/giri-migrate-helper` |
| Btrfs root detected as supported despite lacking atomic subvolume pivot | **High** | Pre-Test-B audit | Added `isRollbackSupportedForBackend()` (`OsRollbackManager.cpp`) and `btrfs-unsupported` fail-closed (`RC=70`) in `giri-migrate-helper` |
| No emergency update/migration pause control | **Medium** | Closure pass | Added `/etc/giri-update/paused` (`RC=75`) check in both `giri-migrate-helper` and `giri-update-helper` (verified live: `PAUSE_MIG_RC=75`, `PAUSE_UPD_RC=75`) |

## 2. Real Automatic Failure-Triggered Reboot Rollback Evidence (Test A)

- **Log:** [`02e-test-a-retry-final.log`](file:///F:/GiriOS-M1.5-VM/Evidence/M1.10-Closure/02e-test-a-retry-final.log), [`02f-test-a-verified.log`](file:///F:/GiriOS-M1.5-VM/Evidence/M1.10-Closure/02f-test-a-verified.log), [`02g-test-a-final-complete.log`](file:///F:/GiriOS-M1.5-VM/Evidence/M1.10-Closure/02g-test-a-final-complete.log).
- **Snapshot:** `pre-bookworm-to-trixie-20261229T160231Z` (`4.4G`, `manifest_sha256=e37442af4c073e71dcffc1c09d9aea533d40a5c982798c8875336bba3316f097`, `EXCLUDED_CHECK_HOME=0`, `EXCLUDED_CHECK_SHADOW=0`, `EXCLUDED_CHECK_PASSWD=0`).
- **Trigger:** Armed `state=PACKAGE_CONFIGURATION` + `/etc/debian_version=13.0-BROKEN-MIGRATION` + `/boot/vmlinuz-9.99-fake-broken` + `/etc/apt/sources.list.d/rogue-trixie.list` + disabled `brave-browser-release.sources` + post-snapshot `/home/giritest/post-snapshot-survivor.txt`.
- **Result after real reboot:**
  - `giri-upgrade-recovery.service`: `active (exited)`, `code=exited, status=0/SUCCESS`
  - `recovery-state.json`: **`state=ROLLBACK_COMPLETE`**
  - `POST_DEBIAN_VERSION=12.15`, `FAKE_KERNEL_EXISTS=NO`, `ROGUE_LIST_EXISTS=NO`, `brave-browser-release.sources` restored (`Enabled: no` gone), `/boot/vmlinuz-6.1.0-59-amd64` + `initrd.img-6.1.0-59-amd64` intact, `DPKG_AUDIT=` (clean), `LIGHTDM_ACTIVE=active`
  - **User-data & account SHA-256 bit-for-bit identical:**
    - `PRE_SHADOW` = `POST_SHADOW` = `7a66ed4e4578f12919b1fb947af78446218664f082a9ed64ce3eaed4de6fdb40`
    - `PRE_PASSWD` = `POST_PASSWD` = `be082a96c3d88e0140c74121c0c669860c6154ba5c2a7847e7449980d3b838f6`
    - `PRE_SENTINEL` = `POST_SENTINEL` = `044697b6568f2698ca148786405ce22d8d0270e4b282f05cbf371b129c3070dd`
    - `PRE_SURVIVOR` = `POST_SURVIVOR` = `4881ebaef3019d30fdf0426440066de202efa2fdc7add96d72347ee955da55d4`
- **Honest capture note:** `02-rollback-booted-lightdm.png` was taken 5s after service exit while Xorg was still initializing (black frame); live `LIGHTDM_ACTIVE=active` verified in log.

## 3. Real Full-Root Debian 12 Bookworm → Debian 13 Trixie Migration Evidence (Test B)

- **Logs:** [`03a-test-b-migrate.log`](file:///F:/GiriOS-M1.5-VM/Evidence/M1.10-Closure/03a-test-b-migrate.log), [`03b-test-b-trixie-verify.log`](file:///F:/GiriOS-M1.5-VM/Evidence/M1.10-Closure/03b-test-b-trixie-verify.log), [`03i-grub-fix-and-check.log`](file:///F:/GiriOS-M1.5-VM/Evidence/M1.10-Closure/03i-grub-fix-and-check.log), [`03k-trixie-auto-reboot-ok.log`](file:///F:/GiriOS-M1.5-VM/Evidence/M1.10-Closure/03k-trixie-auto-reboot-ok.log).
- **Screenshots:** [`03-debian13-booted-lightdm.png`](file:///F:/GiriOS-M1.5-VM/Evidence/M1.10-Closure/03-debian13-booted-lightdm.png) and [`03l-trixie-auto-booted-lightdm.png`](file:///F:/GiriOS-M1.5-VM/Evidence/M1.10-Closure/03l-trixie-auto-booted-lightdm.png) (crisp native `giri-greeter-native` running live on Debian 13.8 Trixie!).
- **Migration execution:** `MIGRATE_EXIT_CODE=0`, `MIGRATION_REBOOT_REQUIRED`, `state=FIRST_BOOT_PENDING` (`18:10:34Z → 19:13:46Z`, `~63 min`).
  - Official sources upgraded to HTTPS `trixie`, `trixie-updates`, `trixie-security`.
  - `brave-browser-release.sources` backed up to `.../apt-sources-backup/sources.list.d/` and cleanly disabled (`Enabled: no`).
  - `test-3rdparty.list` backed up to `.../apt-sources-backup/sources.list.d/` and cleanly commented (`# [GIRI-MIGRATE-DISABLED-3RD-PARTY]`).
- **Post-migration Debian 13 verification:**
  - `POST_DEBIAN_VERSION=13.8`, `POST_KERNEL=6.12.122+deb13-amd64`, `DEBIAN13_PKG_COUNT=1686` (up from `1,363`).
  - `giri-upgrade-recovery.service`: `state=SUCCESS`, `boot_attempts=1`.
  - `DPKG_AUDIT=` (clean), `LIGHTDM_ACTIVE=active`, `NM_ACTIVE=active`, `DBUS_ACTIVE=active`.
  - **All 5 native C++20/Qt6 apps verified `missing_libs=0` on Trixie.**
  - **Human account & `/home` preserved:** `giritest:1001:1001:/home/giritest:/bin/bash` (`HASH_LEN=73`), `POST_SENTINEL` = `044697b6568f2698ca148786405ce22d8d0270e4b282f05cbf371b129c3070dd` (100% identical; `/etc/passwd` & `/etc/shadow` hashes shifted only from new Debian 13 system accounts).
- **Hands-free auto-reboot after `grub-install` GRUB 2.12 fix:** `TRIXIE_AUTO_REBOOT_SSH=True` → `6.12.122+deb13-amd64`, `13.8`, `state=SUCCESS`, `lightdm active`!
- **Forward-compat build on Debian 13.8 GCC 14.2.0 (`04-trixie-final-regression.log`):** `35/35` `-Werror` targets built, **`4/4` CTest passed (`3.26s`)** (`giri_test_giri_migration`, `giri_test_giri_r2_backend`, `giri_test_giri_m1_10`, `giri_test_giri_m1_3`), `SHELLCHECK_EXIT=0`, `visudo -c` clean.
- **Honest disclosure:** `reinstall_bootloader()` and `preserve_giri_os_release()` were added to `giri-migrate-helper` right after Test B caught both bugs; `grub-install` itself was verified live on Trixie, and `shellcheck` passed on the updated script, without re-running the full 83-minute APT download a second time. Also note the clone's older pre-fix `giri-update-native` printed `debian=bookworm` on Trixie; our updated `UpdateClient.cpp` reads `VERSION_CODENAME=trixie` dynamically.

## 4. M1.10 Acceptance Matrix

| Requirement | Label | Notes / Evidence |
|---|---|---|
| Ordinary Giri OS updates + Polkit GUI auth | `VM-VALIDATED` | `ntfs-3g` security update + GUI Cancel/Wrong-Auth `RC=126` (`M1.10-Final`/`M1.10-Gates`) |
| Universal migration engine, registry & adapters | `UNIT-TESTED` / `VM-VALIDATED` | Release + ASan + Debian 13 GCC 14 `4/4` CTest |
| Debian 12 → 13 real full-root migration & reboot | `VM-VALIDATED` | `12.15 → 13.8`, `6.12.122+deb13-amd64`, `state=SUCCESS`, hands-free reboot after GRUB 2.12 reinstall |
| Automatic failure-triggered OS rollback & reboot | `VM-VALIDATED` | `state=ROLLBACK_COMPLETE`, `giri-upgrade-recovery.service` `0/SUCCESS`, `12.15` restored |
| User-data & account preservation | `VM-VALIDATED` | Pre- & post-snapshot `/home` + `/etc/shadow` + `/etc/passwd` SHA-256 matched 100% |
| Third-party `.list` & deb822 `.sources` backup/disable | `VM-VALIDATED` | Both Brave `.sources` and test `.list` backed up & safely disabled |
| Supported filesystem honesty (`ext4` only; Btrfs blocked) | `UNIT-TESTED` / `IMPLEMENTED` | `isRollbackSupportedForBackend(BtrfsSubvolume) == false`; `btrfs-unsupported` `RC=70` |
| Emergency update/migration pause flag | `VM-VALIDATED` | `/etc/giri-update/paused` → `PAUSE_MIG_RC=75`, `PAUSE_UPD_RC=75` |
| Cloudflare R2 backend & mock/GPG suite | `INTEGRATION-TESTED` (mock) | 26-scenario loopback mock + `gpgv 2.2.40` passed; **live R2 `BLOCKED`** (18+ & card required) |
| Production live R2 publishing | `BLOCKED` | External eligibility & payment-method restriction |
| Physical Intel i5-2400 / HD 2000 | `DEFERRED` | Untested (no physical target hardware attached) |

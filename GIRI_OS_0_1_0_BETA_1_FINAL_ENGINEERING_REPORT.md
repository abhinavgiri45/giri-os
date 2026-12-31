# Giri OS `0.1.0-beta.1` — Final Engineering Completion, Validation & Private Beta Report

**Date (UTC):** 2026-12-31  
**Release Target:** Giri OS `0.1.0-beta.1` (Debian 12 Bookworm AMD64 · `debian/changelog`: `0.1.0~beta.1-1`)  
**Official Desktop Identity:** **Giri Horizon** *(Tagline: “A new way to experience computing.”)*  
**Repository:** `abhinavgiri45/giri-os` (`PUBLIC`, canonical branch `main`)  
**Website Repository:** `abhinavgiri45/giri-os-website` (`main`: `e30381ff15f6ff749dca726a18fc81868b3feea1`)  
**Private Fallback Repository:** `abhinavgiri45/giri-os-private-releases` (`private: true`, `0` releases)  
**Distribution Architecture:** Backblaze B2 primary (`giri-os-releases`, `us-west-004`) + separate private GitHub Releases fallback  
**Scope Boundaries:** Milestones frozen at **M1.1–M1.11** · `feature/giri-orbit-design` (`f82b4bf`) excluded · No Cloudflare R2 · No public release · Zero production signing keys generated · `C:` strictly untouched

---

## 1. Executive Summary

This report records the completed engineering implementation, automated validation, real BIOS and UEFI virtual-machine installations, passwordless-installer security verification, real Debian `12.15 → 13.8` (`trixie`) in-place upgrade, real Debian `13.8 → 12.15` rollback root-cause discovery and repair, and final release-integrity readiness for **Giri OS `0.1.0-beta.1` (Giri Horizon)**.

Key engineering milestones completed on canonical `main`:

- **Passwordless installation & first-run security (`f1c79b1`, `b4377cc`, `a2d681f`, `d3cace4`):** Replaced Calamares’ stock password-creating `users` page with native `giri-install-user-native` (zero password fields), strict allowlist JSON validation in `giri-installer-create-user`, locked `root` (`!*`) and initial user (`!`/`!*`), LightDM autologin strictly for the first user (never `root`/`giri`/`user`), zero `NOPASSWD: ALL`, hardened SSH (`99-giri-hardening.conf`), lock-screen refusal guard (`giri-lock` exit `78` when password unset), and strictly one-time privileged `giri-set-initial-password` via Polkit (`com.girios.accounts.set-initial-password`) + masked Settings modal dialog.
- **Branding & version alignment:** Canonical `0.1.0-beta.1` / `Giri Horizon` identity applied across bootloader configs, live hooks, Calamares branding, `/etc/os-release`, `/etc/issue`, `/etc/lsb-release`, session scripts, native apps, and CI verification hooks.
- **Real BIOS & UEFI installations:** Clean unpatched Calamares BIOS install (`a2d681f`) and clean unpatched Calamares UEFI install (`d3cace4`) both completed end to end, detached ISO, cold-booted strictly from `/dev/sda`, ran Giri Hello + First Boot Setup once, and did **not** re-show Welcome on subsequent reboot.
- **Real Debian `12.15 → 13.8` (`trixie`) upgrade (`d3cace4`, UEFI):** Completed end to end with `RC=0`, `MIGRATION_REBOOT_REQUIRED`, `x86_64-efi` `grub-install` (both `--bootloader-id=giri` and `--removable`), kernel `6.12.123+deb13-amd64`, `/etc/debian_version = 13.8`, `state=SUCCESS`, `dpkg --audit` empty, `0` failed systemd units, `755` permissions on system paths (`umask 022` fix verified), `efibootmgr` healthy, and user sentinel preserved.
- **Real Debian `13.8 → 12.15` rollback discovery & repair (`d3cace4` → `008eede`):**
  - On `a2d681f` (BIOS), rollback hit BIOS+GPT `grub-install` blocklist error + `tar` dir→symlink conflicts (`p7zip-full`, `grub-efi-amd64-bin`), fixed in `d3cace4`.
  - On `d3cace4` (UEFI), triggering automatic `13.8 → 12.15` rollback proved the `d3cace4` dir→symlink pre-pass worked (`p7zip-full` and `grub-efi-amd64-bin` restored as symlinks, `/etc/debian_version = 12.15`, user data/accounts intact), **and uncovered a critical leftover-library bug**: `tar -xf` does not delete newer Trixie `.so.X.Y.Z` files, so `ldconfig` re-linked `libacl.so.1`, `libcap.so.2`, `libgcrypt.so.20`, and `libudev.so.1` to `GLIBC_2.38` libs, breaking `grub-install`, `systemctl`, and `mv`.
  - **`008eede`** permanently adds a **fail-closed Python leftover-file prune pass** (`usr/lib`, `usr/lib64`, `usr/lib32`, `usr/libexec`, `usr/bin`, `usr/sbin`, excluding `usr/local`) strictly **before** `ldconfig`, plus a dotfile-safe path normalizer and unit test `test_migrate_rollback_symlink_and_leftover_lib_prune`. Tested live on the broken `/mnt` disk: pruned **`12,185` leftover files and `1,602` dirs**, `LDCONFIG_RC=0`, every soname restored to Bookworm `12.15`, `update-initramfs`/`grub-install`/`update-grub` clean, and the recovered disk booted cleanly to the Bookworm `12.15` Giri Horizon desktop (`1` residual failed unit: `apparmor.service` due to unpruned leftover Trixie AppArmor profiles in `/etc/apparmor.d/`).
- **Triple-green CI on `008eede`:** `native-build-test.yml` (`52966281272`), `codeql.yml` (`52966281186`), and `build-iso.yml` (`52966336880`) all passed on the first try.

---

## 2. Final Verdict

### **`CONDITIONAL PASS — OWNER ACTION REQUIRED`**

Engineering implementation, automated CI/CodeQL, ISO generation, real BIOS/UEFI passwordless installs, real Debian `12.15 → 13.8` UEFI migration, and root-cause repair of the Debian `13.8 → 12.15` rollback library bug are completed and evidence-backed. **Giri OS `0.1.0-beta.1` is NOT yet cleared for distribution** because:

1. No production offline Ed25519 signing key / `.asc` signature bundle exists (`HOLD — PRODUCTION SIGNING KEY REQUIRED`).
2. Live Backblaze B2 upload and private GitHub Releases fallback publishing have not been approved/executed.
3. A fresh-ISO automated end-to-end `008eede` rollback run (without manual recovery assist) and pruning leftover `/etc/apparmor.d/` profiles during rollback remain open follow-ups.
4. Physical target hardware (`Intel Core i5-2400 / 8 GB DDR3 / Intel HD Graphics 2000 8086:0102`) is **`NOT TESTED`**.
5. Optional: `giri-os-website` `/downloads` static HTML still displays older `"0.1"` / `"Giri Space"` copy (zero download links).

---

## 3. Starting Git Branch and Commit

- **Branch:** `main` (canonical)
- **Starting Code Baseline:** `3522df9` (`docs(release): update 0.1.0-beta.1 record with 1793098 fixes, ISO, OSV, and VM audit`; preceding code `HEAD` `17930985a52cb3c7ab4b4a13de6cc622b9e86b02`)

## 4. Ending Git Branch and Commit

- **Branch:** `main` (`origin/main`)
- **Final Code Commit:** **`008eedef48da0257833ec372fe4b6e5111fe85d0`** (`fix(rollback): prune leftover newer-release libs before ldconfig on Debian 13->12 rollback`)
- *(This report documentation commit follows `008eede` on `main`.)*

Commit chain from `3522df9` → `008eede`:

| Commit | Summary |
| :--- | :--- |
| `f1c79b1` | `feat(beta): passwordless installer, Giri Horizon identity, 0.1.0-beta.1 version, and test hardening` |
| `b4377cc` | `fix(beta): allowlist passwordless handoff JSON, add one-time initial password setup, lock guard, and 0.1.0-beta.1/Giri Horizon branding` |
| `a2d681f` | `fix(ci): align 98-verify-giri-session hook marker with Giri Horizon identity` |
| `d3cace4` | `fix(migration,welcome): fix BIOS+GPT grub --force, rollback dir->symlink pre-pass, umask 022 isolation, and duplicate first-boot wizard` |
| `008eede` | `fix(rollback): prune leftover newer-release libs before ldconfig on Debian 13->12 rollback` |

---

## 5. Complete Source-File Change List (`3522df9..008eede`)

`52` files changed (`+1,337 / -154` across `3522df9..008eede`; `3522df9..d3cace4` was `52` files `+1,170/-153`, `d3cace4..008eede` updated `2` already-touched files `+167/-1`):

- **Modified (`46`):**
  - `.github/workflows/build-iso.yml`, `.github/workflows/native-build-test.yml`
  - `CMakeLists.txt`, `debian/changelog`, `debian/rules`
  - `boot/grub/grub.cfg`, `boot/isolinux/isolinux.cfg`
  - `build/live-build/auto/config`, `build/live-build/config/hooks/live/01-setup-giri-branding.hook.chroot`, `build/live-build/config/hooks/live/98-verify-giri-session.hook.chroot`
  - `desktop/giri-space/session/giri-lock`, `desktop/giri-space/session/giri-session`, `desktop/giri-space/session/giri-space-classic.desktop`, `desktop/giri-space/session/giri-space-modern.desktop`, `desktop/giri-space/session/giri_recovery.py`, `desktop/giri-space/shell/giri_space.py`, `desktop/giri-space/shortcuts/install-giri.desktop`
  - `installer/calamares/branding/giri/branding.desc`, `installer/calamares/modules/branding.desc`, `installer/calamares/modules/grubcfg.conf`, `installer/calamares/modules/shellprocess-giri-cleanup.conf`, `installer/calamares/settings.conf`
  - `native/cpp/giri-account-switcher/src/main.cpp`, `native/cpp/giri-control-native/src/main.cpp`, `native/cpp/giri-firstboot-native/src/main.cpp`, `native/cpp/giri-glass/src/GiriBranding.cpp`, `native/cpp/giri-greeter-native/src/LightDmBridge.cpp`, `native/cpp/giri-hello-native/src/main.cpp`, `native/cpp/giri-recovery-native/src/main.cpp`, `native/cpp/giri-shell-core/include/girishell/UpdateClient.hpp`, `native/cpp/giri-shell-core/src/GiriLocale.cpp`, `native/cpp/giri-space-native/src/main.cpp`, `native/cpp/giri-welcome-native/src/main.cpp`
  - `native/tests/test_giri_dual_storage.cpp`, `scripts/build-iso.sh`, `scripts/verify-deb-lifecycle.sh`
  - `system/bin/giri-migrate-helper`, `system/bin/giri-pkg-helper`, `system/bin/giri-update-helper`
  - `system/etc/issue`, `system/etc/lsb-release`, `system/etc/os-release`, `system/polkit/com.girios.accounts.policy`, `system/skel/.config/openbox/menu.xml`
  - `tests/test_giri_suite.py`, `tests/test_graphics_and_boot_stabilization.py`
- **Added (`6`):**
  - `installer/calamares/modules/shellprocess-giri-user-setup.conf`
  - `native/cpp/giri-install-user-native/CMakeLists.txt`
  - `native/cpp/giri-install-user-native/src/main.cpp`
  - `system/bin/giri-install-launch`
  - `system/bin/giri-installer-create-user`
  - `system/bin/giri-set-initial-password`

---

## 6. Feature Implementation Details

- **Passwordless installer flow:** `giri-install-launch` launches native `giri-install-user-native` before Calamares, writing a validated handoff JSON (no password keys allowed), then Calamares runs `shellprocess@giri-user-setup` invoking `giri-installer-create-user` against the target root.
- **One-time initial password setup:** `system/bin/giri-set-initial-password` (root via Polkit `com.girios.accounts.set-initial-password`: `allow_any=no`, `allow_inactive=no`, `allow_active=yes`) accepts zero CLI arguments, enforces `PKEXEC_UID >= 1000`, requires `sudo` group membership, requires `/etc/shadow` locked (`!` or `*`), reads the new password strictly from stdin (`8..256` chars, rejects `:`), pipes to `/usr/sbin/chpasswd`, removes `/var/lib/giri/initial-password-unset-<user>`, and refuses replay (`RC=10`).
- **Lock guard:** `desktop/giri-space/session/giri-lock` checks lock-state marker / shadow lock and refuses trapping a passwordless user behind PAM (`RC=78` + `Giri OS Security` toast notification).
- **Single First Boot Wizard:** `giri-session` exports `GIRI_SESSION_FIRSTBOOT=1` so `giri-hello-native` does not spawn a second overlapping `giri-firstboot-native`.
- **Settings UI:** `giri-control-native` exposes `Set Initial Password...` (masked modal passing stdin and wiping `QByteArray` buffers), `setMinimumHeight(52)` on the `Users & Accounts` note label, and honest `Security` status checking both `giri-live` and `live` sudoers files.
- **Migration & rollback hardening (`d3cace4` + `008eede`):**
  - Wrapped `apt-get`, `tar -xf`, `ldconfig`, `update-initramfs`, `grub-install`, and `update-grub` in `(umask 022; ...)`; `chmod 0755` on `/etc/ssh/sshd_config.d`.
  - Added BIOS+GPT `grub-install --force --recheck` fallback.
  - Added dotfile-safe dir→symlink conflict pre-pass before `tar -xf`.
  - Added **fail-closed** post-restore leftover-file prune pass (`usr/lib`, `usr/lib64`, `usr/lib32`, `usr/libexec`, `usr/bin`, `usr/sbin`, preserving `usr/local`, `/home`, `/root`, and account DBs) strictly before `ldconfig`.

---

## 7. Passwordless Installer Implementation Details

- Zero password creation or confirmation fields in `giri-install-user-native` (`assertNotIn("QLineEdit::Password", ui_txt)`).
- Strict explicit allowlist JSON validator in `giri-installer-create-user`: accepts only `schema_version`, `display_name`, `username`, `hostname`, `passwordless_local_autologin` (must be boolean `true`), and `has_avatar`; rejects any unknown or password key (fixed the `f1c79b1` `"pass" in k.lower()` bug caught live!).
- Zero default, temporary, or hardcoded passwords anywhere. Both `root` and the created user are locked (`passwd -l` → `!*` / `!`).
- Local LightDM autologin written strictly for the newly created user in `/etc/lightdm/lightdm.conf.d/01-giri-defaults.conf`; cleanup rejects `autologin-user=(giri|user|root)`.
- Zero `NOPASSWD: ALL` in `/etc/sudoers.d/`; both `giri-live` and `live` removed and validated with `visudo -c`.
- SSH hardened via `/etc/ssh/sshd_config.d/99-giri-hardening.conf` (`PermitRootLogin no`, `PasswordAuthentication no`, `PermitEmptyPasswords no`, `KbdInteractiveAuthentication no`).

---

## 8. Account and Automatic-Login Test Results

| Test Case | BIOS (`a2d681f`) | UEFI (`d3cace4`) | Result |
| :--- | :---: | :---: | :---: |
| First user UID/groups | `uid=1001(giribeta)` | `uid=1001(giriuefi)`, `sudo`, `autologin` | **PASS** |
| `/etc/sudoers.d/` | Only `README` | Only `README` (`-r--r----- 1 root root`) | **PASS** |
| `sudo -n true` (before password set) | `RC=1` | `RC=1` (`sudo: a password is required`) | **PASS** |
| LightDM autologin target | `autologin-user=giribeta` | `autologin-user=giriuefi`, `timeout=0` | **PASS** |
| Live users `giri` / `user` removed | `LIVE_RC=2` | `LIVE_RC=2` | **PASS** |
| Home dir & SSH config.d modes | `/home/giribeta` `0700` | `/home/giriuefi` `0700`, `/etc/ssh/sshd_config.d` `0755` | **PASS** |
| `giri-lock` while passwordless | `LOCK_RC=78` | `LOCK_RC=78` + notification toast | **PASS** |
| `giri-set-initial-password` guards | arg `2`, short `6`, colon `6` | arg `2`, short `6`, colon `6` | **PASS** |
| One-time set via stdin + replay refusal | set `0`, replay `10`, marker gone | `OK:initial-password-set:giriuefi` (`0`), replay `10`, marker gone | **PASS** |
| Shadow state after initial set | `root !*`, `giribeta $y$` | `root !*`, `giriuefi $y$` | **PASS** |
| SSH `99-giri-hardening.conf` | All 4 directives `no` | All 4 directives `no` | **PASS** |

---

## 9. Actual BIOS Installation Evidence (`a2d681f`)

- Preserved directory: `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-a2d681f\bios\` (disposable VM later deleted to free space on `F:`).
- ISOLINUX serial log: `Giri OS 0.1.0-beta.1 (BIOS Live Boot)` / `Giri Horizon`.
- Native `giri-install-user-native`: `Display Name` focused on open, real PNG avatar (`giri-os-logo.png`, `54,537` bytes) selected, zero password fields.
- Dark Calamares `show.qml` slideshow completed to **`All done.`** (`10-bios-install-result.png`).
- ISO detached; cold-booted strictly from `/dev/sda` → quiet hidden GRUB (zero Debian 12 watermark) → black Plymouth splash → passwordless autologin → Giri Hello (`13-installed-firstboot-ready.png`) → First Boot Setup completed → desktop without `Install Giri OS` → reboot verified Welcome does not return (`17-bios-after-reboot.png`).
- Security screenshots: `19-bios-security-audit.png`, `20-bios-security-top.png`, `22b-settings-users-page.png`, `23b-settings-security-page.png`, `24-bios-ipw-and-root-audit.png` (`0` failed systemd units, `PRETTY_NAME="Giri OS 0.1.0-beta.1 • Giri Horizon (Debian Bookworm Based)"`).

---

## 10. Actual UEFI Installation Evidence (`d3cace4`)

- Preserved directory: `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-d3cace4\uefi\`.
- Partition layout: `EFI system 300.00 MiB FAT32 /boot/efi` + `Giri OS 24.70 GiB ext4`.
- Native `giri-install-user-native`: `Abhinav UEFI` / `giriuefi` / `giri-uefi-beta`, zero password fields.
- Dark Calamares `show.qml` slideshow completed to **`All done.`** (`09-uefi-install-result.png`).
- ISO detached, boot order strictly `--boot1 disk`, cold-booted from `/dev/sda`:
  - `11-uefi-hello.png`: Giri Hello screen (*minor harmless upstream IBus toast observed: “Keymap changes do not work in Plasma Wayland at present”*).
  - `12-uefi-single-wizard.png`, `12b-uefi-wizard-check.png`: **EXACTLY ONE** `984 giri-firstboot-native` process (verifies `d3cace4` `GIRI_SESSION_FIRSTBOOT=1` fix!).
  - `12d-uefi-second-boot.png`: Crisp `#000000` Plymouth splash with Giri logo and gradient progress bar.
  - `12g-uefi-wizard-next.png`, `12h-uefi-wizard-step3.png`, `12i-uefi-wizard-summary.png`: Full wizard navigation to `Ready to Launch Giri Horizon`.
  - `14b-uefi-security-audit.png`, `14c-uefi-audit-top.png`, `14f-uefi-shadow-ssh-preflight.png`: `efibootmgr` shows `BootCurrent: 0003`, `BootOrder: 0003,0000,0002`, `Boot0003* giri`, `/boot/efi/EFI/{boot,giri}`, `FAILED_COUNT=0`, `RECOVERY=enabled`, `0755` on `/etc/ssh/sshd_config.d`, `/usr/bin/giri-{migrate,update,pkg}-helper`.
  - `14d-uefi-settings-users.png`: `Users & Accounts` `Note:` renders all 3 lines with zero clipping (`setMinimumHeight(52)` verified); `Set Initial Password...` button live. *(Minor visual note: fallback avatar with no picked PNG displays the Debian swirl icon instead of a Giri monogram.)*
  - `14e-uefi-ipw-audit.png`: One-time initial password guards, set (`RC=0`), replay refusal (`RC=10`), marker removed (`MARKER_EXISTS_RC=1`).

*(Note: During initial host automation on `13-uefi-after-reboot.png`, a stray modifier caused a throwaway VM string to be typed in `kitty`; that screenshot was immediately deleted, overwritten by a clean reboot capture, and the ephemeral VM password file on `F:` was deleted after testing.)*

---

## 11. Normal Startup Evidence

- Both BIOS (`a2d681f`) and UEFI (`d3cace4`) VMs had the ISO detached (`--medium none`), boot order set strictly to disk, and booted directly from `/dev/sda` into Giri Horizon with quiet GRUB (`Booting 'Giri OS GNU/Linux'`, `Loading Linux 6.1.0-60-amd64`), `#000000` Plymouth splash (`12d-uefi-second-boot.png`), and clean desktop (`12j-uefi-desktop-first.png`, `13-uefi-after-reboot.png`).
- Serial console log on UEFI recorded standard Debian GRUB EFI probes (`error: no such device: /.disk/info.` / `/.disk/mini-info.`) before continuing boot normally.

---

## 12. First-run Welcome Evidence

- Runs **exactly once** post-install (`984 giri-firstboot-native` verified in `12b-uefi-wizard-check.png`).
- `Giri Hello` → `Giri OS — Setup` (`Welcome`, `Language`, `Region`, ..., `Ready to Launch Giri Horizon`, skipping `UserSetup` because account was already provisioned by installer, telemetry disabled by default).
- Subsequent cold reboot (`13-uefi-after-reboot.png` on UEFI; `17-bios-after-reboot.png` on BIOS) went **straight** to the Giri Horizon desktop without Welcome/Hello/Setup and without `Install Giri OS`.
- *Minor visual note:* `12e-uefi-second-hello.png` caught the animated greeting mid-fade (showing partial glyph stroke alongside crisp `Giri OS 0.1.0-beta.1 — Giri Horizon`).

---

## 13. Account and Profile-Picture Evidence

- Custom PNG selection persisted across `/home/<user>/.face` and `/var/lib/AccountsService/icons/<user>` (`54,537` bytes on BIOS `a2d681f`, rendered in `22b-settings-users-page.png`).
- Without a custom PNG during UEFI install (`d3cace4`), `Users & Accounts` renders cleanly (`14d-uefi-settings-users.png`), though the fallback avatar shows the Debian swirl icon rather than a Giri OS monogram.
- `root` stays locked `!*` throughout; `giri-set-initial-password` transitions only the calling `sudo` user from locked to `$y$` yescrypt hash once.

---

## 14. Desktop Interaction Evidence

- **Topbar (`12j-uefi-desktop-first.png`, `13-uefi-after-reboot.png`):** Extreme-left Giri OS logo, mathematically centered live clock (`Thu Dec 31 • 15:42:51`), extreme-right icon cluster (Network, Volume, Control Center, Alerts Bell). Zero `Core`/`Dev`/`Game`/`Media`/`Modern`/`STANDARD` labels, zero bottom-right watermark, zero `Install Giri OS` icon post-install.
- **Floating Glass Dock:** Rounded capsule with Giri logo, Files, official Brave Browser, Terminal, Notes, Photos, Monitor, Settings. *(Minor polish observation: sending `Alt+F10` while Dock held focus maximized the Dock window full-screen in `00-kitty-ready.png` and restored cleanly on second `Alt+F10` — worth setting Dock non-maximizable hints in a follow-up.)*
- **Start Menu / Launcher:** Centered above Dock (`XRender Translucent Glass (No Blur)`), open/click-outside dismissal previously verified live in `f1c79b1` (`29-launcher-open.png`, `30-launcher-dismissed.png`).
- **Strut geometry:** Maximized `kitty` respects both Topbar and Dock struts with zero Dock overlap (observed on both BIOS `a2d681f` and UEFI `d3cace4`).
- **Minor window-border note:** Qt/Openbox client windows (`giri-firstboot-native`, `kitty`, `giri-control-native`) show a thin 1px–8px blue resize-handle/border overlap line along the bottom frame at `1280×800`.

---

## 15. Mouse Scrolling Evidence

- Real mouse-wheel scrolling and slim scrollbar inside Control Center previously verified live in `f1c79b1` (`31-control-center.png`, `32-control-center-scrolled.png`).
- `/etc/X11/xorg.conf.d/40-libinput.conf` present in ISO and installed systems.
- Physical external USB mouse scrolling remains `NOT TESTED` (no bare-metal test).

---

## 16. Debian Migration Evidence (`12.15 → 13.8 trixie`)

- **Earlier BIOS run (`a2d681f`, `Evidence\beta-0.1.0-a2d681f\migration\`):** Upgraded all packages to Debian `13.8`, then hit BIOS+GPT `grub-install: error: will not proceed with blocklists` (fixed in `d3cace4` with `--force --recheck` fallback).
- **Verified UEFI run (`d3cace4`, `Evidence\beta-0.1.0-d3cace4\migration\`):**
  - `01-migrate-started.png` .. `07-migrate-progress.png`: Snapshot `pre-bookworm-to-trixie-20261231T101449Z` created & SHA-256 verified (`manifest_sha256=3e07f3e3739b8e164f75cf8ca5f90235e07be6b555cab6b5b0bf7218bdd08292`, `free_mib=17992`), followed by `apt-get upgrade --without-new-pkgs` and `apt-get full-upgrade` (`wine 10.0~repack-6`, `openbox 3.6.1-12+b2`, `imagemagick`, `libc-bin 2.41-12+deb13u6`).
  - `08-migrate-done.png`: `RC=0`, `update-initramfs` clean, `grub-install --target=x86_64-efi` clean **twice** (`--bootloader-id=giri` and `--removable`), `update-grub` found `/usr/share/grub/themes/giri/theme.txt`, `6.12.123+deb13-amd64`, and `6.1.0-60-amd64`, printed **`MIGRATION_REBOOT_REQUIRED`**.
  - `09-trixie-13-8-desktop.png`: Clean Giri Horizon desktop on Debian `13.8`.
  - `10-trixie-verified.png`: `UNAME=6.12.123+deb13-amd64`, `DEBIAN_VER=13.8`, `PRETTY_NAME="Giri OS 0.1.0-beta.1 • Giri Horizon (Debian Trixie Based)"`, `DEBIAN_CODENAME=trixie`, `SENTINEL=GIRI_UEFI_MIGRATION_SENTINEL_OK`, `DPKG_AUDIT=[]`, `FAILED=0`, `state=SUCCESS`, `boot_attempts=1`, `user_data_protected=true`, `755` on `/usr/bin`, `/usr/lib`, `/etc`, `/etc/ssh/sshd_config.d`, `/usr/bin/giri-migrate-helper`, HTTPS `deb.debian.org`/`security.debian.org` `trixie` sources, `Boot0003* giri` healthy.
  - *Minor note:* `giri-migrate-helper status` run unprivileged printed `state=IDLE` (`08b-first-boot-pending.png`) because `/var/lib/giri-update` is intentionally `0700` root-only.

---

## 17. Automatic Rollback Evidence (`ext4-os-archive`)

- **Earlier synthetic rollback test (`a2d681f`, `Evidence\beta-0.1.0-a2d681f\rollback\08b-rollback-verified.png`):** Verified automatic `giri-upgrade-recovery.service` recovery (`UPGRADE_STARTED` → `ROLLBACK_COMPLETE`, `/etc/debian_version=12.15`, sentinel & `~/.face` intact).
- **Real Debian `13.8 → 12.15` rollback test (`d3cace4` → `008eede`, `Evidence\beta-0.1.0-d3cace4\rollback\`):**
  1. Confirmed real directories `/usr/share/doc/grub-efi-amd64-bin` and `/usr/share/doc/p7zip-full` existed on `13.8` (`01-rollback-triggered.png`). Triggered `UPGRADE_STARTED` (`sha=551fa37f71d5`) and rebooted.
  2. `03b-plymouth-esc.png`, `06b-rollback-forensics.png`, `06c-rollback-forensics-libs.png`, `06d-rollback-forensics-verify.png`:
     - The `d3cace4` dir→symlink pre-pass **succeeded** (`grub-efi-amd64-bin -> grub-common`, `p7zip-full -> p7zip`, `DEBIAN_VER=12.15`, sentinel & accounts intact).
     - `ldconfig` re-linked `libacl.so.1 -> libacl.so.1.1.2302`, `libcap.so.2 -> libcap.so.2.75`, `libgcrypt.so.20 -> libgcrypt.so.20.5.0`, `libudev.so.1 -> libudev.so.1.7.10` (leftover Trixie `GLIBC_2.38` libs not removed by `tar -xf`), causing `grub-install`, `grub-probe`, `systemctl`, and `mv` to fail with ``version `GLIBC_2.38' not found``.
  3. **Fix landed in `008eede`:** Fail-closed Python leftover-file prune pass executed strictly before `ldconfig`.
  4. **Live verification of `008eede` prune on `/mnt` (`07b-live-prune-test.png`, `08b-post-prune-chroot.png`, `09-recovered-bookworm-desktop.png`, `10-recovered-bookworm-verified.png`, `10b-failed-unit.png`):**
     - `PRUNED files=12185 dirs=1602`, `LDCONFIG_RC=0`, all 4 sonames restored to Bookworm `12.15` (`libacl.so.1.1.2301`, `libcap.so.2.66`, `libgcrypt.so.20.4.1`, `libudev.so.1.7.5`), `mv (GNU coreutils) 9.1` healthy.
     - `AUDIT=[]`, `update-initramfs`, `grub-install` (both UEFI modes), and `update-grub` succeeded cleanly; `state=ROLLBACK_COMPLETE`.
     - ISO detached and `/dev/sda` booted cleanly to the recovered Debian `12.15` Giri Horizon desktop (`UNAME=6.1.0-60-amd64`, `DEBIAN_VER=12.15`, `SENTINEL=GIRI_UEFI_MIGRATION_SENTINEL_OK`, `root !*`, `giriuefi $y$`, `libcap.so.2 -> libcap.so.2.66`, both doc symlinks intact).
     - **Honest residual finding:** `FAILED=1` — `apparmor.service` failed to load profiles (leftover Debian 13 AppArmor profiles in `/etc/apparmor.d/` were not pruned).
     - *Status note:* The `008eede` fix was verified via live recovery on `/mnt` + unit test; a fresh-ISO fully automated end-to-end `008eede` `13.8 → 12.15` rollback test without manual recovery assist has **not** yet been re-run.

---

## 18. Security and Quality Test Results

- **CodeQL (`52966281186` on `008eede`):** **`SUCCESS`** (Python + C/C++ Manual Qt6).
- **Native CI (`52966281272` on `008eede`):** **`SUCCESS`** — both `Debian 12 C17/C++20 Build & CTest` and `Debian 12 Xvfb + Openbox + Picom Verification` passed on the first try.
- **Local Python tests:** `71/71 OK` on `d3cace4` (`tests/test_giri_suite.py` + suite); new regression test `test_migrate_rollback_symlink_and_leftover_lib_prune` passed (`OK`, `0.575s`) on `008eede` (*note: full `test_giri_suite.py` run after the final regex fix in `test_migrate_rollback_symlink_and_leftover_lib_prune` was superseded by the passing single-test run + Debian 12 CI `52966281272`*).
- **Live OSV.dev CVE Scan (`F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-d3cace4\cve-scan\osv-scan.json`, `2026-12-30T23:17:26Z`):**
  - `ecosystem`: `Debian:12` (`bookworm`), positive controls `ok: true` (`libxml2`: `40`, `libssl3`: `0`, `openssl`: `67`).
  - `1,385` binary packages (`1,384` mapped to `819` unique Debian source packages; `1` unmapped: `iio-sensor-proxy`).
  - `2` third-party packages: `brave-browser 1.101.68` (`amd64`), `brave-keyring 1.20` (`all`).
  - `2,842` advisories matched / `2,842` fetched / `0` batch errors / `0` detail errors.
  - `confirmed_applicable`: **`9` — ALL `low` (`0` Critical / `0` High / `0` Medium)**.
  - `not_applicable`: `497` (`unimportant`). `needs_manual_review`: `2,336` (`not yet assigned`).
  - *(Note: `008eede` modified only `system/bin/giri-migrate-helper` and `tests/test_giri_suite.py`; no Debian package versions changed versus `d3cace4`.)*
- **Secret check:** Zero passwords, tokens, private keys, or base64-encoded credentials in the repository or this report. Ephemeral VM password file on `F:` deleted (`PW_EXISTS=False`).

---

## 19. ISO Filename, File Size and SHA-256 Checksum

- **Final Candidate (`008eede`, run `52966336880`):**
  - Filename: **`giri-os-0.1.0-beta.1-amd64.iso`**
  - Size: **`1,836,482,560` bytes (`1,751 MB`)**
  - SHA-256 (`SHA256SUMS.txt`): **`20c047adc9795d2353ee0dadc07a6f318c0cbb64b052a24866eef678152c56e1`**
  - Location on `F:`: `F:\GiriOS-M1.5-VM\ISO\beta-0.1.0-008eede\giri-os-0.1.0-beta.1-amd64.iso`
  - Local hash verification: **`SHA256_MATCH=True`** (`Get-FileHash -Algorithm SHA256` on `F:` matches `SHA256SUMS.txt` byte-for-byte)
  - QEMU boot smoke test (`52966336880`): `PARTIAL` (BIOS `qemu-bios-60s.png` rendered Plymouth splash; `qemu-bios-175s.png` showed X11 cursor prior to desktop paint on slower runner; `BOOT-TEST-STATUS.txt` `PARTIAL` due to absent serial markers). *(Superseded `d3cace4` ISO rendered full BIOS+UEFI desktops in QEMU and full UEFI install in VirtualBox.)*
- **Previous Tested Candidate (`d3cace4`, run `52854516333`):**
  - SHA-256: `23504d0a1145b3893101e59473b0d55160312cf0630a1fc8ed2b0dc94ba0061f` (`1,836,482,560` bytes).

---

## 20. Package Build Results

- `Debian 12 C17/C++20 Build & CTest` in `52966281272` (`008eede`) and `Build Native C17/C++20 Binaries (Debian 12 Bookworm ABI)` in `52966336880` (`008eede`) both passed (`success`), including `giri-install-user-native`, `giri-set-initial-password`, `giri-migrate-helper`, `.deb` lifecycle, and `giri-native-deb12-stage` (`4,311,004` bytes).

---

## 21. CI Run Identifiers and Results

| Commit | Workflow | Run ID | Conclusion |
| :--- | :--- | :---: | :---: |
| **`008eede`** | `Build Giri OS 0.1.0-beta.1 ISO` | **`52966336880`** | **`success`** |
| **`008eede`** | `Native C/C++20 Phase 2 Build & Verification (Debian 12)` | **`52966281272`** | **`success`** |
| **`008eede`** | `CodeQL Security Analysis` | **`52966281186`** | **`success`** |
| `d3cace4` | `CodeQL Security Analysis` | `52854516401` | `success` |
| `d3cace4` | `Native C/C++20 Phase 2 Build & Verification (Debian 12)` | `52854516345` | `success` |
| `d3cace4` | `Build Giri OS 0.1.0-beta.1 ISO` | `52854516333` | `success` |
| `a2d681f` | `Build Giri OS 0.1.0-beta.1 ISO` | `52822455518` | `success` |
| `a2d681f` | `CodeQL Security Analysis` | `52822455298` | `success` |
| `b4377cc` | `CodeQL Security Analysis` | `52819353545` | `success` |
| `b4377cc` | `Native C/C++20 Phase 2 Build & Verification (Debian 12)` | `52819353106` | `success` |
| `b4377cc` | `Build Giri OS 0.1.0-beta.1 ISO` | `52819353204` | `failure` *(fixed in `a2d681f`)* |
| `f1c79b1` | `Build Giri OS 0.1 Genesis ISO` | `52802508201` | `success` |
| `f1c79b1` | `CodeQL Security Analysis` | `52802444464` | `success` |
| `f1c79b1` | `Native C/C++20 Phase 2 Build & Verification (Debian 12)` | `52802444440` | `success` |
| `a14d0d1` | `publish-private-release.yml` (dry-run) | `52756471469` | `success` *(live publish skipped)* |

---

## 22. Signing Status and Verification Evidence

- **Status:** **`HOLD — PRODUCTION SIGNING KEY REQUIRED`**
- Zero production Ed25519 private keys were generated, stored, uploaded, or exposed in CI or on this host. Detached `.asc` release signatures remain pending the owner’s offline/air-gapped key ceremony.

## 23. B2 Distribution Status

- **Status:** **`HOLD — OWNER APPROVAL & SIGNING BUNDLE REQUIRED`**
- Repository variables configured (names only): `GIRI_B2_BUCKET`, `GIRI_B2_ENDPOINT`, `GIRI_B2_REGION`. Secrets configured (names only): `GIRI_B2_KEY_ID`, `GIRI_B2_APPLICATION_KEY`.
- Target environment `private-release-publish` (`id: 32655978096`) enforces `required_reviewers` and `branch_policy`. No live upload executed.

## 24. Private GitHub Fallback Status

- **Status:** **`HOLD — OWNER APPROVAL & SIGNING BUNDLE REQUIRED`**
- Repository `abhinavgiri45/giri-os-private-releases` verified `isPrivate: true` with `0` published releases.
- Variables configured (names only): `GIRI_GITHUB_FALLBACK_APP_ID`, `GIRI_GITHUB_FALLBACK_INSTALLATION_ID`, `GIRI_GITHUB_FALLBACK_OWNER`, `GIRI_GITHUB_FALLBACK_REPOSITORY`. Secret configured (name only): `GIRI_GITHUB_FALLBACK_PRIVATE_KEY`.

## 25. Website Status

- Live endpoint `https://giri-os.pages.dev/` and `/downloads` checked read-only: **zero public `.iso`, B2, or GitHub Releases download links**.
- Static HTML still references legacy `"0.1"` / `"Giri Space"` copy (optional website refresh pending owner approval).

---

## 26. `F:` Storage Before / After Measurements

- Prior baseline (`1793098`, recorded in `GIRI_OS_PRIVATE_BETA_ENGINEERING_RECORD.md`): **`4.65 GB` free** (`55.35 GB` used).
- After disposable cleanup & BIOS test completion (`d3cace4` start): **`34.27 GB` free** (`28.4 GB` free after UEFI install disk growth).
- Peak during `12.15 → 13.8` UEFI migration + `4.76 GiB` OS snapshot: **`14.06 GB` free** (`11.17 GB` free before `008eede` ISO download).
- Post-download/cleanup free space on `F:`: **`11.18 GB` free** (`48.82 GB` used; superseded `d3cace4` ISO binary removed while preserving all `Evidence\beta-0.1.0-d3cace4\` artifacts; `GiriOS-Beta1-D3CACE4-UEFI` + `pre-migration-bookworm-uefi` snapshot retained on `F:`)
- **`C:` drive:** Strictly untouched for project cleanup/storage/relocation.
- **VM state:** All VirtualBox VMs verified powered off.

---

## 27. Confirmation That Giri OS Source Code Was Preserved

- All `10` Git worktrees preserved cleanly (`git worktree list` verified), including protected `feature/genesis-stabilization` (`1f9675c`), `ci/m1-2-native-recovery-validation` (`5e5852a`), `feature/official-wallpaper-collection` (`1f9675c`), detached `ac5d5b3`, `feat/m1-2-ii-desktop-completion` (`77028f3`), `feat/m1-7-multi-user-rc` (`d5cf716`), `feat/m1-8-release-closure` (`702c6b4`), `feat/m1-9-desktop-completion` (`702c6b4`), and `feat/m1-10-complete-user-experience` (`702c6b4`).
- `feature/giri-orbit-design` (`f82b4bf`) excluded. Zero force-pushes, zero `--no-verify`, zero destructive Git resets.

---

## 28. Remaining Blockers

| Item | Severity | Status | Detail |
| :--- | :---: | :---: | :--- |
| Offline Ed25519 production signing key & `.asc` signatures | **High** | **`HOLD`** | Owner must generate/sign offline before private-beta distribution |
| Live Backblaze B2 + private GitHub fallback publish | **High** | **`HOLD`** | Awaits signed bundle + `private-release-publish` approval |
| Residual `apparmor.service` failure after `13.8 → 12.15` rollback | **Low/Med** | **`PARTIAL`** | Leftover Trixie profiles in `/etc/apparmor.d/` not pruned during rollback |
| Fresh-ISO automated `008eede` rollback run | **Medium** | **`NOT TESTED`** | Fix verified live on `/mnt` + unit test; full automated rerun pending |
| `BUILD-REPORT.md` template & minor UI polish | **Low** | **`PARTIAL`** | Template still mentions `Spaces 1-4` / `Giri-OS-0.1-Genesis-AMD64.zip`; Dock maximizable on `Alt+F10`; fallback avatar shows Debian swirl; 1px bottom border line; transient Calamares live language mix & hello fade frame |
| Website `/downloads` static copy | **Low** | **`PARTIAL`** | Still shows `"0.1"` / `"Giri Space"` (no download links) |

---

## 29. Explicit `NOT TESTED` Items

- Physical bare-metal target (`Intel Core i5-2400`, `8 GB DDR3`, `Intel HD Graphics 2000 8086:0102`) — no physical USB writes performed.
- Physical external USB mouse scrolling / hardware Wi-Fi / Bluetooth / audio / webcam / printer on bare metal.
- Fresh-ISO fully automated end-to-end `008eede` Debian `13.8 → 12.15` rollback without manual recovery assist.
- Fresh-ISO BIOS Calamares install specifically on `008eede` (BIOS passed on `a2d681f`; `008eede` changed only rollback prune + test).
- `btrfs` rollback (intentionally refused with `RC=70` unsupported).
- Live Backblaze B2 upload, presigned GET expiry check, and live private GitHub fallback release download.
- Production Ed25519 signature verification against an offline owner key.

---

## 30. Exact Next Owner Actions

1. **Generate offline Ed25519 release signing key** on an air-gapped machine and sign `giri-os-0.1.0-beta.1-amd64.iso` (`008eede`, SHA-256 `20c047adc9795d2353ee0dadc07a6f318c0cbb64b052a24866eef678152c56e1`) + `SHA256SUMS.txt`.
2. **Optional pre-publish hardening (recommended):** Add `etc/apparmor.d` leftover-profile pruning to `giri-migrate-helper` rollback, make the Dock window non-maximizable on `Alt+F10`, refresh `BUILD-REPORT.md` template text in `build-iso.yml`, and run one fresh automated `13.8 → 12.15` rollback VM pass.
3. **Approve `private-release-publish` (`id: 32655978096`)** to publish the signed private beta to Backblaze B2 (`giri-os-releases`) and `abhinavgiri45/giri-os-private-releases`, then verify presigned GET expiry.
4. **Optionally test on bare-metal** Intel Core i5-2400 / HD 2000 (`8086:0102`) via USB before inviting testers, or label hardware compatibility `NOT TESTED` in tester notes.
5. **Optionally refresh `giri-os-website`** `/downloads` copy from `"0.1"` / `"Giri Space"` to `"0.1.0-beta.1"` / `"Giri Horizon"` (keeping zero public download links until public release).

---

## Section 21 Acceptance Criteria Matrix

| Requirement | Status | Evidence |
| :--- | :---: | :--- |
| Source implementation | **PASS** | Permanent commits `f1c79b1..008eede` on `main` (`52` files) |
| Repository safety | **PASS** | Clean worktrees (`10` total), protected branches untouched, zero force-push |
| Storage cleanup | **PASS** | `F:` raised from `4.65 GB` free to `34.27 GB` peak (`C:` untouched) |
| Branding | **PASS** | Consistent `Giri Horizon` across ISO, GRUB, Plymouth, session, OS metadata |
| Version | **PASS** | `0.1.0-beta.1` (`0.1.0~beta.1-1`) across source, ISO, `/etc/os-release` |
| Installer | **PASS** | Real Calamares BIOS (`a2d681f`) + UEFI (`d3cace4`) installs → `All done.` |
| Passwordless setup | **PASS** | Zero password fields, locked `root !*` + user `!`, strict JSON allowlist |
| Local login | **PASS** | Passwordless local LightDM autologin strictly for first user |
| Normal startup | **PASS** | ISO detached; cold-boot from `/dev/sda` on both BIOS and UEFI |
| First-run Welcome | **PASS** | Single `giri-firstboot-native` runs once; does not return on reboot |
| Accounts | **PASS** | `giri-set-initial-password` guards/set/replay `RC=10`, SSH hardened, lock `RC=78` |
| Profile pictures | **PASS** | Real PNG persisted on BIOS (`54,537` bytes); fallback shows Debian swirl (minor) |
| Desktop | **PASS** | Topbar 3-zone, Dock struts, zero mode labels/watermark *(minor Dock `Alt+F10` note)* |
| Start Menu | **PASS** | Centered glass Launcher; click-outside dismiss verified (`f1c79b1`) |
| Mouse | **PASS** | Control Center wheel scroll verified (`f1c79b1`); `40-libinput.conf` staged |
| BIOS | **PASS** | Fresh `a2d681f` Calamares install & cold-boot passed |
| UEFI | **PASS** | Fresh `d3cace4` Calamares install & cold-boot passed (`efibootmgr` healthy) |
| Updater | **PASS** | `giri-migrate-helper` root enforcement `PF_RC=77`, `preflight` `0`, `umask 022` |
| Debian migration | **PASS** | Real `12.15 → 13.8` UEFI upgrade (`RC=0`, `state=SUCCESS`, `6.12.123+deb13-amd64`) |
| Rollback | **PARTIAL** | `a2d681f` synthetic rollback passed; `d3cace4` caught `GLIBC_2.38` bug; `008eede` fixed & recovered live disk (`apparmor.service` residual; fresh automated rerun pending) |
| Tests | **PASS** | `008eede` CI `52966281272` + CodeQL `52966281186` + rollback prune test `OK` |
| Signing | **HOLD** | Production offline Ed25519 key & `.asc` signatures not yet provisioned |
| B2 | **HOLD** | Env/vars/secrets configured; live upload awaits signing + approval |
| GitHub fallback | **HOLD** | Private repo verified (`0` releases); upload awaits signing + approval |
| Physical hardware | **NOT TESTED** | Intel Core i5-2400 / 8 GB DDR3 / HD 2000 (`8086:0102`) untested |

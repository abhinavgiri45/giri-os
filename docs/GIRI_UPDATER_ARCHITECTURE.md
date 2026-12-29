# Giri Updater — Universal Debian Release Migration & Automatic OS Rollback Architecture

**Status Legend:** `Implemented` · `Compiled` · `Unit-tested` · `Integration-tested` · `VM-validated` · `Hardware-validated` · `Planned` · `Unsupported` · `Blocked`

## 1. Architecture Overview
- **Unprivileged UI:** `native/cpp/giri-update-native/src/main.cpp` (Qt6 / C++20)
- **Core libraries (`giri_shell_core`, C++20):**
  - `UpdateClient.{hpp,cpp}` — OS release check, APT source audit, keyrings, disk space, channel config, `areAptArgsSafe()`, `UpdateOperationLock`.
  - `R2UpdateBackend.{hpp,cpp}` — Replaceable `IUpdateStorageBackend` (`HttpSignedRepoBackend`, `LocalDirectoryRepoBackend`), FIPS 180-4 SHA-256, RFC 4231 HMAC-SHA256, `gpgv` detached signatures, HTTP `Range` `206` resume, `0600` non-symlink `.env` loader.
  - `ReleaseMigrationEngine.{hpp,cpp}` — Release-independent migration engine, `ReleaseRegistry`, `IReleaseMigrationAdapter`, `BookwormToTrixieAdapter`, lifecycle state machine (`DETECTED` → `COMPLETE` + failure/recovery states), multi-hop BFS upgrade pathing.
  - `OsRollbackManager.{hpp,cpp}` — Filesystem backend probe (`btrfs-subvolume` / `ext4-os-archive`), SHA-256 integrity-protected `recovery-state.json`, OS-only snapshot creation/verification/restore excluding `/home` & account DBs, boot-attempt counter, failure detector (ignores optional app failures).
- **Privileged narrow helpers (Polkit `auth_admin`, `allow_gui=false`):**
  - `system/bin/giri-update-helper` (`giri-update-refresh`, `giri-update-apply`) — ordinary updates (`refresh | simulate | apply-safe`).
  - `system/bin/giri-migrate-helper` (`giri-update-migrate`, `giri-update-rollback`) — major release migration, OS snapshot, verification, rollback, boot-time recovery (`status | preflight | snapshot | verify-snapshot | migrate | snapshot-and-migrate | health-check | rollback | recover`).
- **Boot-time Recovery Controller:** `system/systemd/giri-upgrade-recovery.service` runs `giri-migrate-helper recover` early on boot whenever `/var/lib/giri-update/recovery-state.json` exists.
- **Boundary with Giri Store:** Giri Updater manages OS core, security, kernel, desktop, drivers, and Debian migrations; Giri Store manages third-party apps (Flatpak/Flathub + APT). Both share `StoreModel::sharedUserLockPath()` and `/run/lock/giri-update.lock`.

## 2. Debian Release Support Policy & Registry
- Pre-populated verified entries only:
  - `debian-12` (`bookworm`, `12`) — `CurrentStable` (`validated-base-os`).
  - `debian-13` (`trixie`, `13`) — `TestingPendingValidation` (`adapter-implemented-awaiting-full-vm-reboot-validation`).
- **Unreleased versions (e.g., Debian 14 / `forky`):** Zero fabricated URLs or compatibility promises. `ReleaseRegistry::evaluateFutureRelease()` enforces 7 mandatory gates before exposing any future release.

## 3. Migration Adapter Contract (`IReleaseMigrationAdapter`)
Each adapter declares source/target codenames, minimum free MiB, estimated download MiB, preflight checks, repository source transition (upgrades official HTTP→HTTPS, disables third-party repos safely, rejects `trusted=yes`), deprecated/t64 package list, required post-checks, rollback requirements, limitations, and release notes.

## 4. Debian 12 → 13 Migration Procedure
1. `preflight`: verify `bookworm`, `amd64`, `>= 12288 MiB` free, clean `dpkg --audit`, clear locks, signing keyrings, healthy `/boot`, no insecure APT options.
2. `snapshot`: capture OS-only archive (`etc`, `usr`, `boot`, `var/lib/dpkg`, `var/lib/apt` excluding `/etc/{passwd,shadow,group,gshadow,subuid,subgid}`, `/home`, `/root`) + SHA-256 manifest; persist `SNAPSHOT_VERIFIED`.
3. `migrate`: transition official Debian sources to HTTPS `trixie`, run `apt-get update`, `upgrade --without-new-pkgs`, `full-upgrade` (`--force-confdef --force-confold`), `update-initramfs -u -k all`, `update-grub`; persist `FIRST_BOOT_PENDING`. On any failure, automatically invoke `rollback`.
4. First boot: `giri-upgrade-recovery.service` runs `recover`; checks `dpkg --audit`, kernel/initramfs, `grub.cfg`, core services (ignoring optional apps). Passes → `SUCCESS`; fails or `boot_attempts >= 3` → automatic `rollback`.

## 5. Future Debian Release Onboarding (10-Step Gate)
1. Discover official Debian release metadata → 2. Verify cryptographic authenticity → 3. Evaluate Giri OS policy → 4. Check compatibility → 5. Define intermediate hops → 6. Implement dedicated `IReleaseMigrationAdapter` (zero central engine edits) → 7. Validate Giri packages/repos → 8. Validate desktop/installer/hardware/boot → 9. Validate rollback/recovery → 10. Expose in `ReleaseRegistry` only after passing all gates.

## 6. User-Data Protection, Signing & Storage Policy
- **User data excluded from rollback:** `/home`, `/root`, `/etc/passwd`, `/etc/shadow`, `/etc/group`, `/etc/gshadow`, `/etc/subuid`, `/etc/subgid`.
- **Note on config consistency:** OS config files in `/etc` outside the account DBs roll back with the OS snapshot; personal files created after the snapshot remain untouched.
- **Trust:** Signed metadata & APT GPG required; `trusted=yes` / `allow-unauthenticated` / `check-valid-until=false` rejected. Private signing keys never enter Git, ISOs, or installed OS.
- **Storage backend:** `IUpdateStorageBackend` remains provider-independent. **Cloudflare R2** is `BLOCKED` (payment method + 18+ + uncapped metered). No-card **GitHub Releases (+ Pages metadata)** is proposed pending owner decision.

## 7. Administrator Recovery Procedure
- Read status: `giri-migrate-helper status`
- Manual rollback: `sudo giri-migrate-helper rollback` (no network needed)
- If `RECOVERY_REQUIRED` (corrupt metadata/snapshot): boot rescue/live media, mount root, run `sudo dpkg --configure -a` and verify `/boot/vmlinuz-*`, `/boot/initrd.img-*`, and `/boot/grub/grub.cfg` without overwriting `/home`.

## 8. Remaining Legacy Python Components
- `updater/giri-update/client.py` is imported only by legacy Tkinter `desktop/giri-space/control-center/control_center.py`. All native Qt6 runtime apps (`giri-update-native`, `giri-control-native`, `giri-store-native`) use zero Python.

## 9. Tested vs Untested Matrix
- **Implemented / Compiled / Unit-tested / ASan-tested / VM-E2E (isolated temp root):** Release registry, `BookwormToTrixieAdapter`, `OsRollbackManager` snapshot/verify/restore/user-data-exclusion/corruption detection, `giri-migrate-helper` syntax/privilege/lock checks, `giri-update-native` UI.
- **Blocked (awaiting disposable VM storage >= 12 GiB free):** Real full-root Debian 12 → 13 VM reboot upgrade and full-root power-loss rollback test.
- **Untested (physical hardware):** Intel HD 2000 (`8086:0102`), Btrfs root subvolume switching, physical Wi-Fi/BT/audio/webcam/printer/NVIDIA/Secure Boot.

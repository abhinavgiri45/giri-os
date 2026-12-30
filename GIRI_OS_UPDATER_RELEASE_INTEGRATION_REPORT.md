# Giri OS — Updater Release Integration Report

**Date:** 2026-12-30  
**Branch / Base:** `main` (`318496047bedf049954ae2383d77b582b75463e6` + **uncommitted** local integration edits)  
**Scope:** Operating-system updates, mandatory M1.10 Debian 12 → 13 migration, mandatory automatic `ext4` OS rollback, release-signing verification, and dual-backend hosting integration.

---

## 1. Preserved M1.10 Mandatory Capabilities (Unchanged & Intact)

- **Debian 12.15 → Debian 13.8 Trixie major in-place migration** (`ReleaseMigrationEngine.{hpp,cpp}`, `system/bin/giri-migrate-helper`, `system/bin/giri-update-migrate`):
  - Historical VM evidence (`M1.10-Closure`): `MIGRATE_EXIT_CODE=0`, `state=SUCCESS`, kernel `6.12.122+deb13-amd64`, `1,686` packages, third-party `.list` & deb822 `.sources` backed up & disabled, `missing_libs=0` on 5 native Qt6 apps, GRUB 2.12 auto-reboot verified.
  - Preserved qualification: `reinstall_bootloader()` and `preserve_giri_os_release()` were added after Test B caught stale GRUB 2.06 and `base-files` overwriting `/etc/os-release`; full 83-minute APT download was not repeated from scratch after those final edits.
- **Automatic failure-triggered reboot rollback (`ext4` only)** (`OsRollbackManager.{hpp,cpp}`, `system/systemd/giri-upgrade-recovery.service`, `system/bin/giri-update-rollback`):
  - Historical VM evidence (`M1.10-Closure`): `giri-upgrade-recovery.service` exited `0/SUCCESS`, `ROLLBACK_COMPLETE`, Debian `12.15` restored, 4/4 SHA-256 user-data sentinels (`shadow`, `passwd`, `/home` file, post-snapshot survivor) matched 100%. *(Caveat: `02-rollback-booted-lightdm.png` captured black during Xorg startup.)*
- **Btrfs root rollback:** **Explicitly unsupported**; fails closed (`btrfs-unsupported`, `RC=70`).
- **Emergency update pause:** `/etc/giri-update/paused` (`RC=75`).
- **Privilege separation:** Unprivileged Qt6 UI calling Polkit `auth_admin` (`allow_gui=false`) wrappers; `areAptArgsSafe()` rejects `--allow-unauthenticated` / signature bypass.
- **User-data preservation:** `/home`, `/root`, `/etc/{passwd,shadow,group,gshadow}`, modified `/etc` conffiles (`--force-confold`), and installed apps (where compatibility permits) are protected.
- **Honest UI state:** Major upgrades live in their own planner section (never presented as ordinary updates); UI never reports success before process exit code `0` and verification complete.

## 2. Release-Engineering Integration Updates in `giri-update-native`

File updated: `native/cpp/giri-update-native/src/main.cpp`

- Integrated `#include "girishell/DualStorageBackend.hpp"` and `#include "girishell/ReleaseSecurity.hpp"`.
- Updated Diagnostics / Audit text (`showAudit()` and `runRecoveryDiagnostics()`) to accurately state:
  - Primary remote backend: **`Backblaze B2`** (private bucket `giri-os-releases`, `us-west-004`, unconfigured locally; zero embedded client keys).
  - Secondary emergency fallback: **`Private GitHub`** (`abhinavgiri45/giri-os-private-releases`, `< 2 GiB/asset`, zero embedded App keys/tokens).
  - Legacy adapter: **`Cloudflare R2`** (inactive; zero client write secrets).
  - Giri Store Flatpak/Flathub remains strictly separated.
- Expanded `--verify` self-check to validate:
  - `BackblazeB2StorageBackend` disabled safely when unconfigured (zero embedded keys).
  - Default `UpdateStorageSelector::parseBackendKind("")` selects `BackblazeB2` and fails closed (`B2_NOT_CONFIGURED`) when B2 is absent.
  - Explicit secondary emergency `GitHubReleases` selects `abhinavgiri45/giri-os-private-releases` for `< 2 GiB`.
  - `GitHubAppAuth::validatePrivateFallbackRepo("abhinavgiri45/giri-os", ...)` refuses the public source repository.
  - `ReleaseSecurity::normalizeChannel("nightly")` maps cleanly to `"preview"`.
  - Outputs `default_storage=backblaze-b2 secondary_fallback=github-releases` alongside existing `id`, `debian`, `adapters`, `reboot_required`.

## 3. Channel & Signing Matrix

| Feature | Status | Evidence Level |
| :--- | :--- | :--- |
| Security / bug-fix / desktop / driver APT updates | Implemented & VM-validated (`ntfs-3g` update, GUI Polkit Cancel/Wrong-Auth `RC=126`) | Historical VirtualBox UEFI VM |
| Release channels (`stable`, `beta`, `preview`; legacy `nightly` alias) | Implemented in `ReleaseSecurity` & `GitHubReleasesStorageBackend` (`UpdateChannel` preserved) | Static source inspection (CI pending) |
| Signed metadata + 40-hex pinned key + expiry + downgrade check | Implemented in `ReleaseSecurity.{hpp,cpp}` | Static source inspection (CI pending) |
| B2-primary + private GitHub emergency fallback | Implemented in `DualStorageBackend.{hpp,cpp}` & `tools/giri-dual-publish.py` | Local Python mock `5/5 OK`; Debian 12 C++20 CI pending |
| Universal Debian migration beyond `12 → 13` | **Unsupported** (only registered `bookworm → trixie` adapter; unsupported paths fail closed) | Verified (`findAdapter("bookworm","forky") == nullptr`) |
| Automatic OS rollback (`ext4`) | Mandatory, preserved | Historical VirtualBox UEFI VM |
| Automatic OS rollback (`btrfs`) | **Unsupported** (`RC=70`) | Historical VM / script audit |
| Live remote signed update fetch from published Giri repo | **Not yet tested** | Blocked on production offline GPG key & first published release |

## 4. Remaining Verification Pending Owner Approval

- Commit & push local source changes so Debian 12 CI compiles `giri-update-native`, `ReleaseSecurity.cpp`, and `DualStorageBackend.cpp` under `-Werror`, runs all **13 CTest suites** (including disposable Ed25519 signing/tamper tests), and executes `giri-update-native --verify`.
- Optionally re-run a clean `12 → 13` smoke test in a disposable VM after the fresh `main` ISO is built (to validate `reinstall_bootloader()` and `preserve_giri_os_release()` end-to-end inside a single uninterrupted upgrade).

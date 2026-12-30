# Giri OS `0.1.0-beta.1` — Private Beta Engineering Record

**Updated:** 2026-12-30  
**Verdict:** **`HOLD` — NOT `0.1.0-beta.1` RELEASED**  
**Repository:** `abhinavgiri45/giri-os` (`PUBLIC`, `main`)  
**Code `HEAD`:** `6070893a31ddc3bbb7510be4888f68240cf9f14c` *(this record commit follows on `main`)*  
**Website:** `abhinavgiri45/giri-os-website` (`main`: `e30381ff15f6ff749dca726a18fc81868b3feea1`) · `https://giri-os.pages.dev` (`0.1.0-beta.1` / `HOLD`, no download links)  
**Fallback Repo:** `abhinavgiri45/giri-os-private-releases` (`private: true`, `0` releases)  
**Scope Boundaries:** Milestones frozen at **M1.1–M1.11** · `feature/giri-orbit-design` (`f82b4bf`) excluded · M1.10 Debian 12→13 migration & automatic `ext4` OS rollback preserved (`btrfs` stays `RC=70` unsupported) · Backblaze B2 primary (`giri-os-releases`, `us-west-004`) + private GitHub fallback + short-lived B2 presigned GET delivery · Zero production private keys generated · `C:` untouched for cleanup/storage/relocation.

---

## 1. Commits Pushed to Canonical `main`

| Commit | Summary | Key Files |
| :--- | :--- | :--- |
| `fd46e04`..`55b9497` | Prior release-engineering baseline (`ReleaseSecurity`, `DualStorageBackend`, dual publishers, SBOM/CVE scanner, offline signing helper, CI/ISO fixes, `GIRI_OS_PUBLIC_RELEASE_FINAL_REPORT.md`) | See `git log` |
| `a14d0d1` | `feat(release): add short-lived Backblaze B2 presigned GET URL tool and tests` | `tools/giri-b2-presign.py` (`100755`), `tests/test_b2_presign.py`, `.github/workflows/native-build-test.yml` |
| `b70ce1e` | `fix(sbom): avoid 'code' prefix colliding with Debian source package codec2` | `tools/giri-sbom-cve-scan.py`, `tests/test_sbom_cve_scan.py` |
| **`6070893`** | `fix(iso): stage and audit migration/rollback helpers and recovery systemd service` *(fixed critical blocker caught by BIOS VM install of `a9ca840`)* | `scripts/build-iso.sh`, `build/live-build/config/hooks/live/01-setup-giri-branding.hook.chroot`, `.github/workflows/build-iso.yml` |

---

## 2. GitHub Environment Protection (`H-01` Resolved) & Variables

- Environment **`private-release-publish`** (`id: 32655978096`) on `abhinavgiri45/giri-os`:
  - `can_admins_bypass`: `false`
  - `required_reviewers`: `abhinavgiri45`
  - Custom branch policy (`id: 73326929`): **`main`** only (`protected_branches: false`)
- Secrets present (names only, currently repository-scoped): `GIRI_B2_APPLICATION_KEY`, `GIRI_B2_KEY_ID`, `GIRI_GITHUB_FALLBACK_PRIVATE_KEY`
- Variables verified (`6/6` canonical + `1` unused extra): `GIRI_B2_BUCKET=giri-os-releases`, `GIRI_B2_ENDPOINT=https://s3.us-west-004.backblazeb2.com`, `GIRI_B2_REGION=us-west-004`, `GIRI_GITHUB_FALLBACK_APP_ID=6464687`, `GIRI_GITHUB_FALLBACK_INSTALLATION_ID=199390019`, `GIRI_GITHUB_FALLBACK_REPOSITORY=abhinavgiri45/giri-os-private-releases`, unused `GIRI_GITHUB_FALLBACK_OWNER=abhinavgiri45`.

---

## 3. CI, Security & Fresh ISO Verification

| Workflow | Run ID | Commit | Result | Verified Evidence |
| :--- | :---: | :---: | :---: | :--- |
| `native-build-test.yml` | `52768027375` | `6070893` | **`PASS`** | CTest `13/13`, ASan/UBSan `3× 12/12`, `GIRI_DEB_LIFECYCLE_OK pkg=giri-os-native_0.1.0-1_amd64.deb upgrade=0.0.9-1->0.1.0-1 purge_preserved=true`, `GIRI_LOCK_UI_NATIVE_OK`, `GIRI_ACCOUNT_SWITCHER_NATIVE_OK`, `GIRI_SPACE_NATIVE_OK`, `GIRI_FILES_NATIVE_OK`, Python `18/18` (`4.064s`) |
| `codeql.yml` | `52768027387` | `6070893` | **`PASS`** | C/C++ Manual Qt6 + Python; **`0` open alerts** |
| `build-iso.yml` | `52768051765` | `6070893` | **`PASS`** | `giri-os-0.1-genesis-v6-amd64.iso` (`1,762,754,560` bytes / `1,681 MB`), SHA-256 **`c6445b0fc6ebb6f8de1dfcfb8eef0a6ad6c6e089cda04a3b6df65d47b6fe2b14`** (`OK` verified locally on `F:`) |
| `publish-private-release.yml` (dry-run) | `52756471469` | `a14d0d1` | **`PASS`** | Validator job succeeded; live publish job `skipped` |

Key ISO contents verified in `build.log` & on disk (`F:\GiriOS-M1.5-VM\ISO\beta-0.1.0-6070893\`):
- `linux-image-6.1.0-59-amd64` (`6.1.195-1`), `imagemagick-6-common` (`8:6.9.11.60+dfsg-1.6+deb12u17` — **`DLA-5015-1` fixed**), `brave-browser` (`1.101.68`), `libcodec2-1.0` (`1.0.5-1`).
- CycloneDX 1.5 SBOM (`giri-os-cyclonedx-1.5.json`, `1,470,965` bytes) + `giri-os-sbom.tsv` (`83,608` bytes).
- QEMU headless smoke test (`BOOT-TEST-STATUS.txt`): **`PARTIAL`** (reached ISOLINUX/BdsDxe in `180.3s`/`180.2s`; no serial markers; `qemu-*-175s.png` were `3,541` bytes under runner software timing — real VirtualBox UEFI boot below proved the desktop renders cleanly).

### Live OSV.dev CVE Scan (`F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-6070893\cve-scan\osv-scan.json`)
- Scanned `2026-12-30T15:03:01Z` against `https://api.osv.dev/v1` (`Debian:12` / `bookworm`).
- `1,356` binary packages → `813` Debian source packages queried (`1,355` mapped, `1` unmapped: `iio-sensor-proxy`), `2` third-party (`brave-browser 1.101.68`, `brave-keyring 1.20` — outside Debian OSV).
- `2,831` matched / `2,831` fetched / `0` batch errors / `0` detail errors. Positive controls `ok: True` (`libxml2` `40`, `libssl3` `0`, `openssl` `67`); `codec2` returned `0` advisories.
- **`confirmed_applicable`: `9` — ALL `low` (`0` Critical / `0` High / `0` Medium):** `policykit-1 122-3` (`DEBIAN-CVE-2016-2568`), `coreutils 9.1-1` (`DEBIAN-CVE-2016-2781`), `cairo 1.16.0-7` (`DEBIAN-CVE-2017-7475`, `DEBIAN-CVE-2019-6461`, `DEBIAN-CVE-2019-6462`), `linux 6.1.195-1` (`DEBIAN-CVE-2018-12928`), `openjpeg2 2.5.0-2+deb12u3` (`DEBIAN-CVE-2019-6988`), `poppler 22.12.0-2+deb12u3` (`DEBIAN-CVE-2019-9543`, `DEBIAN-CVE-2019-9545`).
- `not_applicable`: `497` (`unimportant`).
- `needs_manual_review`: `2,325` (`not yet assigned`; top: `linux` 938, `ffmpeg` 298, `openssh` 70, `libsoup2.4` 59, `sqlite3` 56, `pillow` 53, `vim` 49, `openexr` 39, `busybox` 36, `curl` 36, `krb5` 27, `grub2` 25, `glibc` 24, `qt6-base` 22, `xorg-server` 22).

---

## 4. Real VirtualBox Validation & Honest Visual Notes

1. **Superseded `a9ca840` Full BIOS Calamares Install (`GiriOS-Beta1-BIOS-Test`, `5.73 GB`, `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-a9ca840\bios\`, `56` files):**
   - Full Calamares `Erase disk` `ext4` MBR install on `/dev/sda`, ISO detached, cold-booted from disk.
   - `bios-16-installed-security-audit.png`: `/etc/sudoers.d/` contains only `10-installer` and `README` (`OK_PASSWD_REQ`), live user absent (`OK_NO_LIVE_USER`), `/dev/sda1` `ext4` (`5.2G / 25G`), `enp0s3 UP 10.0.2.15/24`, `brave-browser 1.101.68`, `imagemagick-6-common 8:6.9.11.60+dfsg-1.6+deb12u17` — **caught missing `/usr/bin/giri-update-migrate` and `/usr/bin/giri-update-rollback` (fixed in `6070893`)**.
   - `bios-20-post-reboot-persistence.png`: cold-reboot persistence marker `BETA_PERSIST_OK_20261230` survived, `382 MiB / 1966 MiB` RAM used at console post-boot, **`0` failed systemd units**.
2. **Rebuilt `6070893` UEFI Live Boot & Helper Audit (`GiriOS-Beta1-6070893-UEFI-Live`, diskless UEFI, `F:\GiriOS-M1.5-VM\Evidence\beta-0.1.0-6070893\uefi-live\`):**
   - `uefi-01-live-120s.png` (`1,056,976` bytes): crisp Giri Space desktop rendered in `<=120s` (glass ribbon wallpaper, `G` menu, centered `Wed Dec 30 • 15:02:44`, Network/Volume/Control Center/Bell, floating glass Dock incl. Brave, Trash, `Install Giri OS 0.1 Genesis`).
   - `uefi-02-helpers-audit.png`: **7/7 `OK` helpers** (`giri-update-helper`, `giri-update-refresh`, `giri-update-apply`, `giri-migrate-helper`, `giri-update-migrate`, `giri-update-rollback`, `giri-pkg-helper`), `/lib/systemd/system/giri-upgrade-recovery.service` (`450` bytes) **`enabled`**, `com.girios.store.policy` (`893` bytes) & `com.girios.updater.policy` (`2603` bytes), **`16` `giri-*-native` binaries**.
   - VM powered off cleanly (`VMState="poweroff"`).
3. **Minor Non-Blocking Visual Polish Notes:**
   - Calamares slideshow displays a small orange icon on a white background (`bios-10-inst-192031.png`).
   - Installed GRUB background shows a faint `debian 12` watermark bottom-left (`bios-13-installed-plymouth.png`).
   - Initial software-rendered live boot X11 paint takes ~90–120s in VirtualBox.

---

## 5. Authorized `F:` Drive State

- Current disk usage: **`F:` `53.59 GB` used / `6.41 GB` free** · `C:` `122.95 GB` used / `282.23 GB` free (untouched).
- Earlier authorized cleanup removed 6 superseded pre-`main` `.iso` files, 1 SHA-256-matched duplicate WinGet VirtualBox installer (`8.74 GB` recovered), and superseded `beta-0.1.0-a9ca840` `.iso` (`1.68 GB` recovered), keeping all logs/reports/screenshots/VMs.
- Largest VM directories on `F:\GiriOS-M1.5-VM\VMs\`: `GiriOS-M1.6-BIOS-RC` (`9.13 GB`), `GiriOS-M1.8-Closure-UEFI` (`9.03 GB`), `GiriOS-Beta1-BIOS-Test` (`5.73 GB`, superseded `a9ca840`), `GiriOS-M1.6-UEFI-RC` (`5.03 GB`), `GiriOS-M1.8-UEFI-RC` (`4.95 GB`), `GiriOS-M1.8-Closure-BIOS` (`4.94 GB`), `GiriOS-M1.8-BIOS-RC` (`4.93 GB`).

---

## 6. 14-Gate Private Beta Acceptance Matrix (`0.1.0-beta.1`)

| # | Gate | Status | Evidence / Blocker |
| :---: | :--- | :---: | :--- |
| 1 | Canonical `main` source integration | **`PASS`** | Normal commits through `6070893` |
| 2 | GCC 12 Release/Debug `-Werror`, CTest `13/13`, ASan/UBSan `3× 12/12` | **`PASS`** | Run `52768027375` |
| 3 | `.deb` install/upgrade/purge lifecycle & `Xvfb` native smoke | **`PASS`** | `GIRI_DEB_LIFECYCLE_OK` + native markers (`52768027375`) |
| 4 | `shellcheck`, `cppcheck`, Python `18/18` & publisher dry-run | **`PASS`** | `52768027375` + `52756471469` |
| 5 | CodeQL C/C++ Manual Qt6 + Python | **`PASS`** | `52768027387` (`0` open alerts) |
| 6 | GitHub Environment Protection (`H-01`) | **`PASS`** | `private-release-publish` (`id: 32655978096`, `can_admins_bypass: false`, reviewer `abhinavgiri45`, `main` only) |
| 7 | Fresh `6070893` ISO build + SquashFS/helper/service audit | **`PASS`** | `52768051765`, SHA-256 `c6445b0f…2b14` |
| 8 | Live OSV.dev CycloneDX 1.5 CVE scan | **`PARTIAL`** | `0` Crit/High/Med, `9` `low`, `2,325` `needs_manual_review`, `1` unmapped (`iio-sensor-proxy`), `2` third-party (`brave-*`), `DLA-5015-1` fixed |
| 9 | VirtualBox BIOS Calamares install, security & persistence | **`PARTIAL`** | `a9ca840` passed & exposed missing helpers (fixed in `6070893`); fresh `6070893` BIOS install pending `F:` space |
| 10 | VirtualBox UEFI live boot & `7/7` helper / service audit | **`PASS`** | `6070893` `uefi-01-live-120s.png` & `uefi-02-helpers-audit.png` (QEMU script status `PARTIAL`) |
| 11 | Fresh `6070893` UEFI install + Debian 12→13 migration & `ext4` rollback (`btrfs RC=70`) | **`NOT TESTED`** | Blocked on `F:` free space (`6.41 GB`) pending owner approval to delete VM disks |
| 12 | Offline Ed25519 production signing key, public keyring & `.asc` signatures | **`HOLD`** | Awaiting owner air-gapped key & offline-signed manifest |
| 13 | Live Backblaze B2 upload + private GitHub fallback + presigned GET check | **`HOLD`** | Awaits Gate 12 + owner approval for live `publish-private-release.yml` dispatch |
| 14 | Physical hardware (i5-2400 / 8 GB DDR3 / Intel HD Graphics 2000 `8086:0102`) | **`NOT TESTED`** | Bare-metal USB test required |

---

## 7. Exact 3 Owner Actions Required to Close `0.1.0-beta.1`

1. **Free `>= 12 GB` on `F:`:** Authorize deleting `GiriOS-Beta1-BIOS-Test` (`5.73 GB`, superseded `a9ca840` — all `56` screenshots/logs preserved) and/or specific legacy M1.6/M1.8 VM folders listed in Section 5 so fresh `6070893` UEFI + BIOS Calamares installs, Debian 12→13 migration, and automatic `ext4` rollback (`btrfs RC=70`) can run.
2. **Offline Ed25519 Signing & Live Publish Approval:** Generate the air-gapped production Ed25519 signing key, sign the `6070893` release bundle with `tools/giri-sign-release.sh`, supply the public keyring/fingerprint + `.asc` signatures, optionally scope the 3 publisher secrets to `private-release-publish`, and approve live dispatch of `publish-private-release.yml` to verify live Backblaze B2 upload, private GitHub fallback, and `tools/giri-b2-presign.py` presigned GET / expired-link rejection.
3. **Physical Hardware Test (or Explicit Notice):** Validate `6070893` via USB on Intel Core i5-2400 / 8 GB DDR3 / Intel HD Graphics 2000 (`8086:0102`) — or confirm launching private beta with an explicit `NOT TESTED` HD 2000 notice on `https://giri-os.pages.dev`.

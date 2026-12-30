# Giri OS — Private Beta Readiness & Release Package (`0.1.0-beta.1`)

**Report Date:** 2026-12-30  
**Target Private Beta Date:** 2027-01-01 (limited, invited testers only — NOT public beta / NOT public GA)  
**Repository:** `https://github.com/abhinavgiri45/giri-os` (**`PUBLIC`** — `isPrivate: false`)  
**Canonical Branch:** `main`  
**Committed Baseline SHA:** `318496047bedf049954ae2383d77b582b75463e6` (last green code CI at `3d58c106475828a4d22b391c51aeba4a7d78c96c`)  
**Official Tagline:** *A new way to experience computing.*  
**Milestone Structure:** Frozen at M1.1–M1.11 (no M1.12; Giri Orbit `f82b4bf` permanently excluded)

---

## A. Executive Dashboard & Final Verdict

### Verdict: **`HOLD — BLOCKING ISSUES REMAIN`**

| Gate | Result | Evidence | Remaining Blocker |
| :--- | :---: | :--- | :--- |
| **Source review (23 files)** | `PASS (with fixes)` | All 7 modified + 16 new files reviewed in `F:\giri-os-main-integration`; 8 defects fixed (redirect allowlist + cross-origin auth strip, same-FS `.hop` resumable download preventing 302/503 `.part` corruption + `Content-Range` check, `lstat`/`O_NOFOLLOW` symlink guards, SSE-B2 `AES256`, depth-1 JSON parser + duplicate/`size==0` checks, `giri-b2-publish.sh` & `giri-sign-release.sh` hardening, `build-iso.yml` 16-binary SquashFS check) + regression tests added; `local_audit.py` clean (`YAML_OK=6`, `UNPINNED=0`, `PY_COMPILE=33/33`, `CPP_ERR=0`, `SH_ERR=0`, `SECRET_HITS=0`, `DOT_ENV=False`, `DOT_ENV_EXAMPLE=False`); `test_sbom_cve_scan.py` `7/7 OK` | Changes uncommitted/unpushed; owner approval needed to push to review branch/PR |
| **C++ build (Debian 12 GCC 12)** | `PENDING CI` | Baseline `3d58c10` green (`52604474190`); current 23-file tree has zero local `g++`/`cmake`/`ninja` on Windows (no configured WSL distro) | Push to isolated review branch/PR to run Release+Debug `-Werror` + `codeql.yml` manual Qt6 build |
| **CTest (13 suites + ASan/UBSan)** | `PENDING CI` | Baseline `3d58c10`: 12/12 CTest + 3/3 ASan/UBSan green; 13th suite `giri_test_giri_dual_storage` authored with redirect/symlink/JSON/mock tests | Execute in Debian 12 CI (includes `gpg`/`gpgv` disposable Ed25519 test, `shellcheck`, `cppcheck`) |
| **Security & CVE scan** | `CONDITIONAL HOLD` | Live OSV.dev source-package scans complete (`Debian:12` & `Debian:13`); `SECRET_HITS=0`; `codeql.yml` upgraded to `build-mode: manual` | Open `DLA-5015-1` (`imagemagick`), `DSA-6738-1` (`exim4`), 2026 `needs_manual_review` CVEs, 11 Deb12 fetch timeouts, third-party Brave Browser, unexecuted manual CodeQL |
| **Release signing** | `HOLD (NOT PROVISIONED)` | `ReleaseSecurity.{hpp,cpp}` + `tools/giri-sign-release.sh` ready & hardened; baseline `gpgv` verification test written | Offline air-gapped Ed25519 master + `[S]` subkey not yet generated; `0.1.0-beta.1` cannot be cryptographically signed yet |
| **Storage (local host)** | `HOLD (F: LOW)` | Refreshed 2026-12-30: `F:` **`5.08 GB` free** (`54.92 GB` used); `C:` **`280.55 GB` free** (`124.62 GB` used) | Need ~`12–16 GB` free for ISO + temp + VM + snapshots + evidence + margin; owner must approve a disposable folder on `C:` (do not touch `F:` VMs/worktrees) |
| **ISO build (`main`)** | `NOT BUILT` | `build-iso.yml` ready (16 native binaries + 6-col TSV + CycloneDX 1.5); historical M1.8 ISO was `1,362,296,832` bytes (`1.27 GiB`) | Owner approval required to dispatch `build-iso.yml` after CI turns green |
| **BIOS boot (`main`)** | `NOT TESTED` | Historical M1.8 evidence does not certify `main` | Boot fresh `main` ISO in disposable BIOS VM |
| **UEFI boot (`main`)** | `NOT TESTED` | Historical M1.8 evidence does not certify `main` | Boot fresh `main` ISO in disposable UEFI (OVMF) VM |
| **Installation (Calamares)** | `NOT TESTED` | `shellprocess-giri-cleanup.conf` audited in `build-iso.yml` | Complete fresh BIOS + UEFI Calamares install, cold reboot, login, lock, updater, rollback checks on fresh `main` ISO |
| **Private distribution** | `HOLD (INFRA + BROKER)` | Owner selected **B2 PRIMARY (`giri-os-releases`, `us-west-004`) + separate private GitHub SECONDARY (`abhinavgiri45/giri-os-private-releases`)** via `Giri OS Private Release Publisher` App; code & workflow ready, exact 3 secrets + 6 vars aligned (zero aliases) | Owner must create private fallback repo, GitHub App, B2 restricted key/env secrets & vars, and approve download-auth broker design (manual presigned URLs / collaborator invite for initial ISO only) |

*(Note: No commits, pushes, merges, branch deletions, `build-iso.yml` dispatches, signing key generation, billing activation, or public releases have been performed.)*

---

## B. Beta-Blocking Security Table

| Finding | Severity | Confirmed? | Fix Required Before Beta? | Evidence |
| :--- | :---: | :---: | :---: | :--- |
| **`abhinavgiri45/giri-os` is `PUBLIC`** — GitHub Releases assets cannot enforce private-beta access control | High (Distribution) | **Yes** (`isPrivate: false`) | **Yes** (use private B2 presigned URLs or private GitHub repo) | Live GitHub repo metadata check (`PUBLIC`) |
| **No offline production Ed25519 release signing key** (no signed `manifest.json.asc` / `SHA256SUMS.asc`) | High (Supply chain) | **Yes** | **Recommended** for invited private beta; **Mandatory** before public beta/GA | `tools/giri-sign-release.sh` ready; no key generated |
| **`DLA-5015-1` (`imagemagick`, Debian 12)** | Moderate/High (distro advisory) | **Yes** (Deb 12 scan) | **Yes** — rebuild fresh ISO with current Bookworm security updates & re-scan 6-col SBOM | `F:\GiriOS-M1.5-VM\Evidence\M1.11-CVE-Scan\debian12-source-osv-scan.json` |
| **`DSA-6738-1` (`exim4`, Debian 13)** | Moderate/High (distro advisory) | **Yes** (Deb 13 scan) | **Yes** for Deb 13 upgrade path (`apt` security repo pulls patch during migration; verify post-upgrade) | `debian13-source-osv-scan.json` |
| **New C++20/shell/CI changes uncompiled on Debian 12 GCC 12 & manual CodeQL unexecuted** | Medium (Verification) | **Yes** | **Yes** — run CI 13/13 + ASan/UBSan + `shellcheck`/`cppcheck` + CodeQL before building ISO | Windows lacks GCC/CMake/gpgv/shellcheck/WSL distro |
| **`libtdb1` / `samba` (201 total / 21 raw `confirmed_applicable` in Deb 13 scan)** | Low / Noise | **No (False Positive)** | **No** — resolved by 6-col `${source:Version}` TSV captured in `build-iso.yml` | `libtdb1` `2:1.4.13+samba4.22.11+dfsg-0+deb13u3` vs Samba 3.x |
| **2026 `needs_manual_review` CVEs (`1,933` Deb12 + `11` transient fetch timeouts; `2,195` Deb13)** | Unknown (Unassigned) | Pending upstream | **Monitor** — re-run `giri-sbom-cve-scan.py` on fresh 6-col ISO SBOM before inviting testers | `GIRI_OS_SECURITY_AND_SOURCE_PACKAGE_CVE_REPORT.md` |
| **Third-party `brave-browser` / `brave-keyring` (outside Debian OSV)** | Medium (Tracking) | Unscanned upstream | **Yes (version check)** — confirm current Brave version bundled by live ISO build | Excluded cleanly by `giri-sbom-cve-scan.py` |
| **Real `low` advisories (`9` Deb 12, `6` Deb 13)** | Low | **Yes** | **No** for private beta (track for post-beta refresh) | `debian12` / `debian13` source OSV scans |
| **8 sprint-fixed code defects (`curl -L`, `.part` 302/503 corruption, symlinks, SSE-B2, JSON depth-1, shell checks)** | High/Medium (Fixed in tree) | **Fixed in working tree** | Verify via Debian 12 CI | `DualStorageBackend.{hpp,cpp}`, `ReleaseSecurity.cpp`, `giri-b2-publish.sh`, `giri-sign-release.sh`, `test_giri_dual_storage.cpp` |

---

## C. Storage Plan (Refreshed 2026-12-30)

- **`F:` Drive:** `54.92 GB` used / **`5.08 GB` free** — **INSUFFICIENT** for downloading a fresh ISO + VirtualBox test VM + snapshots + evidence without risking `ENOSPC`. Do **not** move, resize, or delete existing VMs/worktrees/ISOs on `F:`.
- **`C:` Drive:** `124.62 GB` used / **`280.55 GB` free** — ample headroom.
- **Estimated fresh validation budget:**
  - Downloaded fresh ISO + SBOM + checksums: `~1.6 GB` (historical M1.8 ISO was `1.27 GiB`)
  - Disposable BIOS VM disk + runtime + 1 snapshot: `~4–6 GB`
  - Disposable UEFI VM disk + runtime + 1 snapshot: `~4–6 GB`
  - Evidence logs & screenshots: `~0.5 GB`
  - Safety margin: `~2 GB`
  - **Total needed:** **`~12–16 GB`**
- **Recommended Owner Approval:** Approve creating a single disposable validation folder `C:\GiriOS-PrivateBeta-Validation\` (storing ONLY the fresh test ISO, two disposable test VMs, and fresh evidence), keeping all 10 existing worktrees and 9 existing powered-off VMs on `F:` untouched.

---

## D. Exact Approval Requests (NO Action Taken Yet)

### 1. Commit / Review-Branch / PR Approval (triggers Debian 12 CI + CodeQL)
- **Proposed branch:** `release/private-beta-prep` (branched from `main` at `318496047bedf049954ae2383d77b582b75463e6`), then Pull Request → `main` (do **not** commit straight to `main` once CI is reviewed).
- **Exact files (7 modified + 16 new = 23 total):**
  - Modified: `.github/workflows/build-iso.yml`, `.github/workflows/codeql.yml`, `.github/workflows/native-build-test.yml`, `debian/rules`, `native/cpp/giri-shell-core/CMakeLists.txt`, `native/cpp/giri-update-native/src/main.cpp`, `native/tests/CMakeLists.txt`
  - New code/tests: `native/cpp/giri-shell-core/include/girishell/{DualStorageBackend,ReleaseSecurity}.hpp`, `native/cpp/giri-shell-core/src/{DualStorageBackend,ReleaseSecurity}.cpp`, `native/tests/test_giri_dual_storage.cpp`, `tests/test_sbom_cve_scan.py`, `tools/{giri-b2-publish.sh,giri-sbom-cve-scan.py,giri-sign-release.sh}`
  - New reports (7): `GIRI_OS_{FRESH_ISO_VALIDATION,GITHUB_RELEASES_BACKBLAZE_B2_ARCHITECTURE,PRIVATE_BETA_READINESS,RELEASE_ENGINEERING_STATUS,RELEASE_SIGNING_IMPLEMENTATION,SECURITY_AND_SOURCE_PACKAGE_CVE,UPDATER_RELEASE_INTEGRATION}_REPORT.md` / `STATUS.md`
- **Important mode bit when committing:** Run `git update-index --chmod=+x tools/giri-sbom-cve-scan.py tools/giri-sign-release.sh tools/giri-b2-publish.sh` (all three verified `LF`, matching `tools/giri-r2-publish.sh` `100755`).
- **Expected CI checks:** `native-build-test.yml` (GCC 12 Release+Debug `-Werror`, 13/13 CTest, 3/3 ASan/UBSan, `gpgv` Ed25519 test, `test_sbom_cve_scan.py`, `shellcheck`, `cppcheck`, `.deb` lifecycle, Xvfb/Openbox/Picom/Dunst/GiriGlassKit) + `codeql.yml` (manual Qt6 build + `compile_commands.json` + Python analysis).

### 2. Exact `build-iso.yml` Dispatch Approval Request *(do NOT dispatch until CI #1 is green)*
- **Workflow:** `.github/workflows/build-iso.yml` (`workflow_dispatch`)
- **Ref / Commit:** Reviewed `release/private-beta-prep` SHA (or merged `main` SHA after PR approval)
- **Inputs:** `run_boot_test: true` (default)
- **Expected output:** `giri-os-*-amd64.iso` (`~1.3–1.6 GiB` estimated from historical `1,362,296,832`-byte M1.8 ISO), `SHA256SUMS.txt`, `giri-os-sbom.tsv` (6-col), `giri-os-cyclonedx-1.5.json`, `build.log`, QEMU boot screenshots
- **Expected duration & runner disk:** `~25–45 min`, `12+ GB` on GitHub Actions runner
- **Artifact destination:** Private GitHub Actions workflow artifact (**30-day retention, requires repo/authenticated download — NOT a public GitHub Release!**)

### 3. Private Distribution Setup Status *(Owner-Approved Architecture: B2 Primary + Private GitHub Secondary)*
Owner has selected **both** private layers — **NO** public `abhinavgiri45/giri-os` Releases may be used for private beta:
- **PRIMARY:** Backblaze B2 private bucket `giri-os-releases` (`us-west-004`, `https://s3.us-west-004.backblazeb2.com`, SSE-B2 `AES256`, Object Lock disabled, bucket-restricted key).
- **SECONDARY (emergency fallback):** Separate private GitHub repository `abhinavgiri45/giri-os-private-releases` via dedicated GitHub App `Giri OS Private Release Publisher` (short-lived installation tokens only).
- **Missing automated client-download broker:** Flagged as a release blocker for automated in-OS private beta updates (use manual short-lived B2 presigned GET URLs or private-repo collaborator invite for the initial `0.1.0-beta.1` ISO). See [`GIRI_OS_DUAL_PRIVATE_DISTRIBUTION_IMPLEMENTATION_REPORT.md`](GIRI_OS_DUAL_PRIVATE_DISTRIBUTION_IMPLEMENTATION_REPORT.md).

---

## E. Private-Beta Release Package (`0.1.0-beta.1` — Draft, NOT Published)

1. **Version & Channel:** `0.1.0-beta.1` · Channel: `beta` · Architecture: `amd64` (x86_64)
2. **ISO Status:** **`NOT YET BUILT`** (awaiting CI green + `build-iso.yml` approval)
3. **SHA-256 Checksum:** **`[PENDING FRESH BUILD — NEVER FABRICATED]`** *(placeholder only; replace with exact `sha256sum` output after `build-iso.yml` completes)*
4. **Signature & Verification Instructions:**
   - **Current status:** Offline production Ed25519 signing key **not yet provisioned**; until signed offline with `tools/giri-sign-release.sh`, verify download integrity with `SHA256SUMS.txt`:
     ```sh
     sha256sum -c SHA256SUMS.txt
     ```
   - **Once offline signing key is provisioned:**
     ```sh
     gpgv --keyring ./giri-release-keyring.gpg manifest.json.asc manifest.json
     gpgv --keyring ./giri-release-keyring.gpg SHA256SUMS.asc SHA256SUMS
     sha256sum -c SHA256SUMS
     ```
     Compare the signer fingerprint against the full **40-hex** OpenPGP fingerprint published out-of-band by the project owner (short key IDs are never accepted).
5. **Release Notes (Draft):**
   - Consolidated canonical `main` desktop experience (*A new way to experience computing.*) built on Debian 12 Bookworm AMD64 with native C17/C++20 + Qt6/GiriGlassKit shell (`giri-space-native`, `giri-control-native`, `giri-files-native`, `giri-store-native`, `giri-update-native`, `giri-greeter-native`, `giri-lock-ui-native`, `giri-osk-native`, `giri-hw-native`).
   - Preserves M1.10 **Debian 12 → 13 in-place migration** engine and **automatic `ext4` OS rollback**.
   - Adds source-package CycloneDX 1.5 SBOM generation, offline release-signature verification (`ReleaseSecurity`), and dual-backend updater storage (`GitHub Releases` default + optional `Backblaze B2`, legacy R2 inactive).
   - Security hardening fixes in resumable downloads (no blind redirects, cross-origin auth stripping, `.hop` temp downloads, `lstat`/`O_NOFOLLOW` symlink refusal), depth-1 JSON parsing, and SSE-B2 encryption.
6. **Install Guide (Summary):**
   - Verify SHA-256 (and `.asc` signature once provisioned) before booting.
   - Test in a **disposable VM** (VirtualBox / QEMU, 2+ vCPUs, 4+ GiB RAM, 25+ GiB disk) OR live USB on non-production hardware first.
   - Boot live image (BIOS or UEFI), launch Calamares installer, select **ext4** root filesystem (required for automatic OS rollback), create user account, finish installation, remove ISO/USB, reboot cleanly, and confirm login/lock/logout/desktop/network/audio.
7. **Known Limitations:**
   - **Private beta only** — not suitable for primary/production machines or sensitive personal data.
   - **Automatic OS rollback supports `ext4` only**; **`btrfs` rollback is unsupported (`RC=70`)**.
   - Production GPG signing key not yet provisioned.
   - Open Debian 12/13 advisories (`DLA-5015-1` `imagemagick`, `DSA-6738-1` `exim4`) require a fresh rebuild/update pass before tester rollout.
   - Third-party Brave Browser upstream updates are tracked separately from Debian OSV scans.
8. **Recovery & Rollback Guide:**
   - **Failed/interrupted OS upgrade (`ext4`):** Boot via GRUB recovery/previous snapshot menu entry or run `giri-recovery-native` to invoke the M1.10 automatic `ext4` rollback path.
   - **Btrfs root:** Automatic rollback refuses cleanly (`RC=70`); back up data manually before upgrades.
   - **Boot failure:** Select the previous kernel or recovery entry in GRUB; capture `journalctl -b -1` and `/var/log/giri-update*.log` (redacting usernames/SSIDs/IPs if sensitive).
9. **Minimum Hardware:**
   - 64-bit x86_64 CPU (2 cores), **4 GiB RAM**, **25 GiB free disk**, basic VESA/modesetting graphics, BIOS or UEFI firmware.
10. **Supported vs Unsupported Hardware:**
    - **Target reference (untested physically):** Intel Core i5-2400, 8 GB DDR3, **Intel HD Graphics 2000 (`8086:0102`)** — XRender/fallback compositor mode intended, **physical hardware `NOT TESTED`**.
    - **Virtualization:** QEMU/KVM & VirtualBox BIOS/UEFI (pending fresh `main` ISO walkthroughs).
    - **Unsupported:** 32-bit x86 / ARM; Secure Boot without custom enrollment; `btrfs` automatic OS rollback (`RC=70`); unverified proprietary GPU drivers.
11. **Feedback & Bug Reporting:**
    - Invited testers report privately via the designated owner channel (or private beta repo issues if Option B is chosen) with: ISO filename & verified SHA-256, BIOS vs UEFI, VM vs physical hardware specs (`giri-hw-native --json`), exact reproduction steps, and redacted logs/screenshots.
    - **Security vulnerabilities:** Report privately to the project owner — do **not** post live exploits or credentials in public issues on `abhinavgiri45/giri-os`.
12. **Privacy & Security Notes:**
    - No telemetry, no analytics, no hardcoded cloud credentials, no `.env` files shipped.
    - Updater connects only to allowlisted HTTPS release hosts (GitHub Releases by default; optional Backblaze B2 only when configured) and fails closed on missing/invalid/expired/untrusted signatures or hash mismatches.
    - Do **not** store production secrets, passwords, or private signing keys on test machines or in bug reports.

---

## F. Recommended `main` Branch Protection (Owner Action — NOT Modified)

Current read-only audit: `secret_scanning: enabled`, `secret_scanning_push_protection: enabled`, `default_workflow_permissions: read`, `main` protection **`HTTP 404`**, `dependabot_security_updates: disabled`, `sha_pinning_required: false`.

Recommended settings before public release:
- Require Pull Request before merging (`>= 1` approval, dismiss stale approvals).
- Require status checks: `Debian 12 C17/C++20 Build & CTest`, `Debian 12 Xvfb + Openbox + Picom Verification`, `Analyze C and C++ (Manual Qt6 Build + Compilation DB)`, `Analyze Python`, `Review dependency changes`.
- Block force-pushes and branch deletions; enable Dependabot security updates, Private Vulnerability Reporting, and required full-SHA Actions pinning.

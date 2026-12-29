# Giri OS — Canonical `main` Branch, Release Engineering & Beta Readiness Report

**Report Date:** 2026-12-30  
**Repository:** `https://github.com/abhinavgiri45/giri-os` (`PUBLIC`)  
**Website:** `https://giri-os.pages.dev`  
**Canonical Branch:** **`main`** (now GitHub default branch)  
**Latest Verified Code Commit on `main`:** `3d58c106475828a4d22b391c51aeba4a7d78c96c`  
**Target:** Private beta readiness, January 1, 2027 (Base OS: Debian 12 Bookworm AMD64, with VM-validated Debian 13.8 upgrade path)  
**Integration Worktree:** `F:\giri-os-main-integration` (isolated; all 9 pre-existing worktrees preserved untouched)

> No public release, GitHub Release, ISO publication, billing activation, production GPG private key generation, or fresh ISO build was executed. Calendar proximity to January 1, 2027 does **not** override open release gates.

---

## A. Git History

| Field | Value |
| :--- | :--- |
| **Original remote default branch** | `feature/genesis-stabilization` (`589be6adfc51e79b65172831730c618e25b39f86`) |
| **New remote default branch** | **`main`** (verified via `gh repo view abhinavgiri45/giri-os --json defaultBranchRef`) |
| **Integration base** | `702c6b4e9cfbeba6b76ec0e79eaf5e27d203a8a0` (`feat/m1-8-release-closure`) + `git merge --no-ff 589be6a` |
| **Verified code HEAD (`CI green`)** | `3d58c106475828a4d22b391c51aeba4a7d78c96c` |
| **Remote tags** | None |
| **Branch protection (`feature/genesis-stabilization`)** | None (`HTTP 404: Branch not protected`); `main` branch protection recommended for owner setup |

### Commit Graph Added on `main`

```text
* 3d58c10 fix(ci): align Xvfb giri-lock checks with GIRI-SEC-001 and add 15m job timeouts
* b587e19 fix(ci): raise ASan/UBSan CTest timeout from 5s to 30s for loopback R2 mock suite
* b1abf51 docs(release): add offline signing design, hosting/ISO build plan, and update README
* e6f73cc fix(ci,packaging): install curl for R2 backend CTest, expand shellcheck, and recommend curl
* 9de024a docs(m1.9,m1.10,m1.11): preserve architecture, threat model, SBOM reference, and milestone reports
* e440fae feat(m1.9,m1.10,m1.11): integrate verified desktop, store, updater, R2 backend, migration/rollback, and security changes
* d81a583 security: selectively integrate hardening policies and SHA-pinned workflows from 128ae90
*   438b76b merge: preserve published default branch README tagline (589be6a)
|\
| * 589be6a Update README.md
* | 702c6b4 fix(m1.8): fix GRUB terminal-box pattern and Files dialog contrast
```

*(Followed by this report commit on `main`, which is docs-only and does not re-trigger `native-build-test.yml`'s `paths:` filter.)*

### Ancestry & Reachability Verification (against `origin/main`)

- **Included & reachable (`merge-base --is-ancestor` = `True`):**
  - `a4ac300` — Giri OS 0.1 Genesis foundation
  - `e139d62` — Official wallpapers & theme switching (local `master`)
  - `ac5d5b3` — Native Phase 2 system foundations
  - `589be6a` — Published default branch `README.md` tagline
  - `5e5852a` — M1.2 native recovery validation
  - `77028f3` — M1.2-II desktop completion
  - `7ce6ed9` — M1.2-II desktop polish
  - `d5cf716` — M1.7 multi-user RC
  - `702c6b4` — M1.8 release closure
  - `438b76b`, `d81a583`, `e440fae`, `9de024a`, `e6f73cc`, `b1abf51`, `b587e19`, `3d58c10`
- **Selectively integrated (raw branch NOT merged):**
  - `origin/security/open-source-hardening` (`128ae90`, `ancestor=False`): integrated `.github/dependabot.yml`, `.github/workflows/codeql.yml` (SHA-pinned to `v4.39.7` `536ab0cf...`, `build-mode: none`, triggered on `main`), `.github/workflows/dependency-review.yml` (SHA-pinned to `v4.9.0` `2031cfc0...`, triggered on `main`), `SECURITY.md` (honest replacement eliminating unverified signing/isolation claims and mojibake), `docs/SECURITY_BASELINE.md` (updated with verified GitHub secret-scanning status), and hardened `.gitignore` **without** `!.env.example` / `!.env.template` exceptions. Did **not** overwrite newer SHA-pinned `build-iso.yml` or `native-build-test.yml`.
- **Permanently excluded (`ancestor=False`, untouched):**
  - `feature/giri-orbit-design` (`f82b4bf`): **zero** commits, code, UI, assets, branding, or documentation imported (`ORBIT_MENTIONS_IN_STAGED=0`).
  - Local duplicate `feature/genesis-stabilization` (`1f9675c`): superseded 1-line `SECURITY.md` duplicate of `ac5d5b3` (`security@girios.org` + 48h SLA).
- **Push & default-branch verification:**
  - Normal non-force pushes only (`9de024a`, `b1abf51`, `b587e19`, `3d58c10`).
  - `git ls-remote origin refs/heads/main` matched local `HEAD` at each step.
  - `gh repo edit abhinavgiri45/giri-os --default-branch main` succeeded (`EDIT_EXIT=0`); verified `{"defaultBranchRef":{"name":"main"},"nameWithOwner":"abhinavgiri45/giri-os","visibility":"PUBLIC"}`.

---

## B. Changed Files

| Commit | Files / Scope | New / Modified | Purpose | Test Status & Evidence |
| :--- | :--- | :--- | :--- | :--- |
| `438b76b` | `README.md` (via merge `589be6a`) | Modified | Preserve published default branch tagline (`A new way to experience computing.`) | Verified clean merge |
| `d81a583` | `.github/dependabot.yml`, `.github/workflows/codeql.yml`, `.github/workflows/dependency-review.yml`, `docs/SECURITY_BASELINE.md`, `SECURITY.md`, `.gitignore` | 4 new, 2 modified | Selective security hardening from `128ae90` with full 40-hex SHA pins (`19/19` `uses:` pinned across all 5 workflows), honest `SECURITY.md`, strict `.env`/`.env.*`/key/VM ignores | YAML OK; **CodeQL run `52604474176` PASS (0 alerts)** |
| `e440fae` | **156 entries** (`21,470+ / 1,761-`): `native/cpp/giri-{shell-core,glass,space-native,control-native,files-native,store-native,update-native,osk-native,greeter-native,account-switcher,firstboot-native,hello-native,welcome-native,nightlight-native,recovery-native,search-native}`, `native/c/girisys`, `native/tests/test_giri_{m1_10,migration,r2_backend}.cpp`, `system/bin/giri-{migrate-helper,pkg-helper,update-helper,update-refresh,update-apply,update-migrate,update-rollback}`, `system/polkit/`, `system/systemd/giri-upgrade-recovery.service`, `system/etc/os-release`, `tools/giri-r2-publish.sh`, `installer/calamares/`, `boot/`, `build/live-build/`, `debian/rules`, `.github/workflows/{build-iso,native-build-test,publish-r2-updates}.yml`, `hardware/giri-hw/detector.py`, `desktop/giri-space/control-center/control_center.py` | 41 new, 115 modified (incl. mode updates on `giri-update-{apply,refresh}`) | Verified M1.9 + M1.10 + Cloudflare R2 backend + Debian 12→13 migration/rollback + M1.11 security fixes; **all 20 executable scripts set to `100755`** with clean LF blobs | **Newly CI-validated on `3d58c10` (`52604474190`)**: Release/Debug `-Werror`, 12/12 CTest, 3x ASan/UBSan, `.deb` lifecycle, `shellcheck`, `cppcheck`, Xvfb/Openbox/Picom/GiriGlassKit. Prior VM evidence preserved for live 12→13 migration, rollback, Store Flatpak, and Polkit |
| `9de024a` | `docs/GIRI_OS_SBOM_AND_THREAT_MODEL.md`, `docs/GIRI_UPDATER_ARCHITECTURE.md`, and 10 milestone reports (`M1_9_*`, `M1_10_*`, `M1_11_*`, `GIRI_OS_ALL_MILESTONE_*`, `GIRI_OS_BETA_READINESS_REPORT.md`) | 12 new | Preserve architecture, threat model, SBOM references, and milestone closure evidence | Secret scan `DOC_SECRET_HITS=0` |
| `e6f73cc` | `.github/workflows/native-build-test.yml`, `.github/workflows/build-iso.yml`, `debian/control` | 3 modified | Fix CI failure caught on `9de024a`: install `curl` for `giri_test_giri_r2_backend`, expand `shellcheck` to 5 added scripts, add `curl` to `debian/control` `Recommends:` | Verified in `52602565825` & `52604474190` (**12/12 CTest + `shellcheck` PASS**) |
| `b1abf51` | `README.md`, `docs/GIRI_OS_RELEASE_SIGNING_AND_WORKFLOW.md`, `docs/GIRI_OS_HOSTING_AND_ISO_BUILD_PLAN.md` | 2 new, 1 modified | Evidence-based `README.md`, offline GPG signing architecture, zero-cost hosting comparison, and fresh ISO validation plan | YAML/docs reviewed; zero fabricated claims |
| `b587e19` | `.github/workflows/native-build-test.yml` | 1 modified | Fix ASan/UBSan timeout (`--timeout 5` → `--timeout 30`) so loopback R2 mock suite completes (`7.78s` under ASan/UBSan) | Verified in `52604474190` (**3/3 iterations PASS**) |
| `3d58c10` | `.github/workflows/native-build-test.yml` | 1 modified | Fix Xvfb hang caught on `9de024a`: replace stale `GIRI_LOCKER_BIN` test (which invoked real `/usr/bin/i3lock` after `GIRI-SEC-001`!) with direct override-rejection, unset-`DISPLAY` (`RC=2`), symlink lock-file refusal (`RC=3`), and `flock` duplicate-guard checks; add `timeout-minutes: 15` to both jobs | Verified in `52604474190` (**Xvfb job PASS in 1m05s!**) |

---

## C. Safety Verification

- **Worktrees preserved (all 9 pre-existing worktrees verified unchanged in HEAD, branch, and dirty count):**
  - `C:\Users\abhin\Desktop\giri-os` (`feature/genesis-stabilization`, `1f9675c`, `dirty=196`)
  - `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation` (`ci/m1-2-native-recovery-validation`, `5e5852a`, `dirty=209`)
  - `C:\Users\abhin\AppData\Local\Temp\giri-os-p2-rec-1796793860` (detached, `ac5d5b3`, `dirty=203`)
  - `C:\Users\abhin\AppData\Local\Temp\giri-os-wallpapers` (`feature/official-wallpaper-collection`, `1f9675c`, `dirty=203`)
  - `F:\giri-os-m1-2-ii` (`feat/m1-2-ii-desktop-completion`, `77028f3`, `dirty=1`)
  - `F:\giri-os-m1-2-ii-polish` (`feat/m1-7-multi-user-rc`, `d5cf716`, `dirty=1`)
  - `F:\giri-os-m1-8` (`feat/m1-8-release-closure`, `702c6b4`, `dirty=0`)
  - `F:\giri-os-m1-9` (`feat/m1-9-desktop-completion`, `702c6b4`, `dirty=81`)
  - `F:\giri-os-m1-10` (`feat/m1-10-complete-user-experience`, `702c6b4`, `dirty=163`)
  - New integration worktree: `F:\giri-os-main-integration` (`main`, `dirty=0` after commit)
- **Branches & tags:** Zero branches deleted, renamed, rebased, or force-pushed. `feature/giri-orbit-design` (`f82b4bf`) untouched.
- **Secrets & exclusions:** `DOT_ENV=False`, `DOT_ENV_EXAMPLE=False`, `SECRET_HITS=0` (staged source diff), `DOC_SECRET_HITS=0` (12 docs/reports), `TOTAL_USES=19 UNPINNED=0`. `.gitignore` and `.git/info/exclude` exclude `.env`, `.env.*`, `*.pem`, `*.key`, `*.p12`, `*.pfx`, `*.gpg`, `id_rsa`, `id_ed25519`, `vmkey*`, `*.vdi`, `*.vmdk`, `*.vbox*`, `*.iso`, `secrets/`, `private/`, `credentials/`.
- **Executable modes & line endings:** All 20 executable files verified `100755` in Git index; `EXEC_BLOB_CRLF_BAD=0`.
- **VMs & ISOs:** Zero VMs or ISOs deleted, moved, booted, or modified (`VBoxManage` not on PATH in this Windows shell; prior session verified `RUNNING_VMS_COUNT=0`).
- **Disk usage:**
  - `C:` before `124.62 GB` used / `280.56 GB` free → after `124.58 GB` used / `280.60 GB` free.
  - `F:` before `54.84 GB` used / `5.16 GB` free → after `54.89 GB` used / `5.11 GB` free (`+0.05 GB` for clean integration checkout).
- **GitHub security settings (read-only audit via `gh api`):** `secret_scanning: enabled`, `secret_scanning_push_protection: enabled`, `dependabot_security_updates: disabled` (owner action recommended).

---

## D. Testing & Vulnerability Scan Evidence

### Newly Executed During This Task

| Check | Exact Environment / Command | Result |
| :--- | :--- | :--- |
| Workflow YAML validation | Python 3.15 `yaml.safe_load` across all 6 `.github/**/*.yml` | **`YAML_OK` (6/6)** |
| Python syntax check | Python 3.15 `py_compile` across 31 `.py` files | **`PY_COMPILE=31 FAIL=0`** |
| Action SHA-pin audit | Regex check on all `uses:` in 5 workflows | **`TOTAL_USES=19 UNPINNED=0`** |
| Executable blob LF check | `git cat-file blob` on all 20 `100755` entries | **`EXEC_BLOB_CRLF_BAD=0`** |
| Secret scans | PowerShell regex across staged diff + 12 `.md` reports | **`SECRET_HITS=0`, `DOC_SECRET_HITS=0`** |
| `main` CI run `52601260807` (`9de024a`) | GitHub Actions `debian:bookworm` | Caught missing `curl` in `giri_test_giri_r2_backend` (`HTTP 0`) and stale `GIRI_LOCKER_BIN` hang in Xvfb job; cancelled after diagnosing |
| `main` CI run `52602565825` (`b1abf51`) | GitHub Actions `debian:bookworm` | **Release CTest `12/12 PASS`**; caught ASan/UBSan `--timeout 5` killing `giri_test_giri_r2_backend`; cancelled after fixing |
| `main` CI run `52604474190` (`3d58c10`) | GitHub Actions `debian:bookworm` ([run link](https://github.com/abhinavgiri45/giri-os/actions/runs/52604474190)) | **`completed / success`**: Release + Debug `-Wall -Wextra -Werror`, **`12/12` CTest**, **ASan/UBSan `3/3` iterations (`11/11`, `7.78s` R2 test)**, `giri-hw-native --json`, **`GIRI_DEB_LIFECYCLE_OK upgrade=0.0.9-1->0.1.0-1 purge_preserved=true`**, **`shellcheck` (13 scripts)** + `cppcheck`, **Xvfb + Openbox + Picom + Dunst + GiriGlassKit (`1m05s`)** |
| `main` CodeQL run `52604474176` (`3d58c10`) | GitHub Actions `ubuntu-latest` ([run link](https://github.com/abhinavgiri45/giri-os/actions/runs/52604474176)) | **`completed / success`** (Analyze C/C++ with `build-mode: none` + Analyze Python); **`code-scanning/alerts = 0`** *(partial C/C++ coverage until Qt6 compile DB is enabled)* |
| **CVE Scan (OSV.dev API)** | Python 3.15 → `https://api.osv.dev/v1/querybatch` + `v1/vulns` (free read-only HTTPS API; queried 2026-12-30 because no offline `trivy`/`grype`/`osv-scanner`/`debsecan` binary exists locally and `security-tracker.debian.org` HEAD timed out) | Saved to `F:\GiriOS-M1.5-VM\Evidence\M1.11-CVE-Scan\`: **Positive control** `libxml2 2.9.14+dfsg-1.3~deb12u1` (`Debian:12`) = `40` vulns. **Debian 12 (`1,363` pkgs, `0` batch errors):** `511` unique IDs (`510 DEBIAN`, `1 DLA-5015-1` on `imagemagick`); first 120 sampled = `88 unimportant`, `2 low`, `4 low,unimportant`, `2 not yet assigned,unimportant`, `24 not yet assigned`; recent 2025/2026 sample (41 IDs) = `16 unimportant`, `1 unspecified` (`DLA-5015-1`), `24 not yet assigned` (incl. `busybox`, `curl`, `gvfs`, `dpkg`, `libnet-ssleay-perl`). **Debian 13 (`1,686` pkgs, `0` batch errors):** `510` unique IDs (`510 DEBIAN`); first 120 sampled = `86 unimportant`, `1 low`, `4 low,unimportant`, `2 not yet assigned,unimportant`, `27 not yet assigned`; recent 2025/2026 sample (40 IDs) = `15 unimportant`, `25 not yet assigned`. **CRITICAL COVERAGE LIMITATION:** `libssl3 3.0.11-1~deb12u2` returned **`0`** while source package `openssl` returned **`63`**. Because existing VM SBOM TSVs store binary `Package` names rather than `source:Package`, libraries whose binary name differs from source name (`libc6`, `libqt6core6`, `linux-image-*`) and third-party `brave-browser` (`1.101.68`) are **NOT fully covered** — **cannot claim zero vulnerabilities!** |

### Historical Evidence Preserved (NOT Re-run in This Task)

- **Debian 12.15 → 13.8 Trixie real VM migration (`M1.10-Closure`):** `MIGRATE_EXIT_CODE=0`, `state=SUCCESS`, kernel `6.12.122+deb13-amd64`, `1,686` packages, `missing_libs=0` on 5 native Qt6 apps, `lightdm`/`NetworkManager`/`dbus` active, GRUB 2.12 auto-reboot verified. *Qualification:* `reinstall_bootloader()` and `preserve_giri_os_release()` were added to the repository after Test B exposed stale GRUB 2.06 and `/etc/os-release` overwrite; GRUB 2.12 reinstall ran live on Debian 13 and syntax checks passed, but the full 83-minute APT download was not repeated from scratch.
- **Automatic failure-triggered reboot rollback (`M1.10-Closure`, `ext4` only):** `giri-upgrade-recovery.service` `0/SUCCESS`, `ROLLBACK_COMPLETE`, `12.15` restored, 4/4 SHA-256 sentinels matched (`shadow`, `passwd`, `/home` sentinel, post-snapshot survivor). *(Screenshot `02-rollback-booted-lightdm.png` was captured black during Xorg startup.)*
- **Debian 13.8 GCC 14.2.0 strict build & CTest:** `35/35` targets, `4/4` CTest (`3.26s`), `visudo -c` clean.
- **Cloudflare R2 backend (`M1.10-R2`):** **Mock-tested** (26-scenario loopback server) + disposable Ed25519 **`gpgv 2.2.40`** (`GOOD=0`, `TAMPERED=1`). **NOT** live-credential-tested, **NOT** live-upload-tested, **NOT** live-download-tested.
- **M1.8 historical ISO BIOS & UEFI installs:** Validated on `702c6b4` ISO only — **NOT** proof for post-M1.9/M1.10/M1.11 `main`.
- **Tests not run in this task:** Fresh ISO build (`build-iso.yml`), fresh BIOS/UEFI Calamares GUI install walkthrough, full 83-min repeat of 12→13 migration after GRUB/`os-release` edits, source-package-keyed offline `trivy`/`grype`/`debsecan` scan, `dependency-review.yml` (PR-only), physical hardware tests.

---

## E. Release Blockers

| Blocker | Why It Matters | What Is Missing | Agent-Resolvable? | Required Owner / External Action |
| :--- | :--- | :--- | :--- | :--- |
| **1. Production offline GPG release signing key** | Users and APT/Giri Updater cannot cryptographically verify authenticity of public releases/updates | Air-gapped Ed25519 master + `[S]` signing subkey, revocation cert, `giri-archive-keyring.asc`, live sign+verify test | **No** (never generate prod private key in repo/CI/VM/chat) | Owner/guardian generates offline key per `docs/GIRI_OS_RELEASE_SIGNING_AND_WORKFLOW.md` and shares **public key + 40-hex fingerprint only** |
| **2. Source-package CVE scan & triage** | OSV scan of binary names misses binary→source splits (`libssl3`/`openssl`, `libc6`/`glibc`, `linux-image-*`) and `brave-browser`; 511/510 Debian IDs include `DLA-5015-1` and `not yet assigned` 2026 CVEs | Re-capture SBOMs with `${source:Package}\t${source:Version}`, run full `trivy`/`osv-scanner`/`debsecan` on Debian 12/13 + fresh ISO manifest, triage every High/Critical/DLA finding | Partially (can script CI scan once authorized) | Run against fresh ISO `filesystem.manifest` & update base packages before public release |
| **3. Fresh ISO build & BIOS/UEFI Calamares validation** | Historical M1.8 ISO does not test M1.9/M1.10/M1.11 code | Dispatch `build-iso.yml` on `main`, verify SHA-256, run full BIOS + UEFI live boot, Calamares UI install, first boot, greeter, desktop, apps, updater | **No** (gated by authorization; `F:` has only `5.11 GB` free) | Authorize GitHub Actions `build-iso.yml` dispatch on `main` (and approve `C:` storage if downloading ISO locally) |
| **4. Artifact hosting decision / live R2** | No live HTTPS distribution endpoint exists yet; R2 requires 18+ age & payment method | Activation of either no-card **GitHub Releases + Pages metadata** or guardian-managed R2 | **No** (external account/policy decision) | Owner/guardian approves hosting option (zero-card GitHub Releases + Pages recommended) |
| **5. Physical target hardware & Secure Boot** | VM VMSVGA (`llvmpipe`) cannot validate Intel HD 2000 (`8086:0102`), Wi-Fi, BT, audio, webcam, printer, NVIDIA, or UEFI Secure Boot | Boot & test fresh Beta ISO on i5-2400 / 8 GB / HD 2000 hardware | **No** | Owner physical-machine test before claiming hardware compatibility |
| **6. GitHub branch protection & Dependabot settings** | `main` currently has no branch protection rules or Dependabot security updates enabled | Enable PR/check protection on `main`, Dependabot alerts/updates, and Private Vulnerability Reporting | **No** (owner repo admin action) | Enable in GitHub Settings → Branches / Security |
| **7. Inherent / deferred technical limits** | X11 lacks app screen/input capture isolation; Btrfs rollback unsupported (`RC=70`); `emptyTrash()` full `fdopendir`/`unlinkat` refactor deferred; 22 translations `community-unreviewed` | Wayland migration (post-0.1), Btrfs snapshot backend (future), native-speaker translation review | Deferred | Disclose honestly in release notes |

---

## F. Final Verdicts

No unsupported overall completion percentage is used.

| # | Area | Verdict | Basis |
| :--- | :--- | :--- | :--- |
| 1 | **Canonical GitHub `main`** | **`PASS`** | Created cleanly from `702c6b4` + `589be6a`, pushed normally (non-force), set as GitHub default branch, all 13 milestone/integration commits reachable, Orbit excluded |
| 2 | **Source integration** | **`PASS`** | Verified M1.9/M1.10/R2/migration/rollback/M1.11 sources + selective `128ae90` hardening integrated; `19/19` SHA pins; `20` `100755` LF exec scripts; `0` secrets; 9 prior worktrees untouched |
| 3 | **CI/build** | **`PASS`** | `52604474190` green on `3d58c10` (Release/Debug `-Werror`, `12/12` CTest, `3x` ASan/UBSan, `.deb` lifecycle, `shellcheck`, `cppcheck`, Xvfb/Openbox/Picom/GiriGlassKit) + CodeQL `52604474176` green (`0` alerts) |
| 4 | **Security** | **`CONDITIONAL PASS`** | Hardening, Polkit, `giri-lock`, `detector.py`, secret scans, SHA pins, CodeQL green; open gaps: source-package CVE triage (`DLA-5015-1` / `not yet assigned` 2026 CVEs / binary→source blind spot), X11 non-isolation, `emptyTrash()` refactor, partial CodeQL C++ `build-mode: none`, branch protection |
| 5 | **Release signing** | **`BLOCKED`** | Architecture doc & disposable `gpgv` test ready; **production offline GPG key NOT provisioned** |
| 6 | **Artifact hosting** | **`BLOCKED`** | `CloudflareR2StorageBackend` mock-tested only; live R2 blocked by 18+ age & payment method; no-card GitHub Releases + Pages recommended pending approval |
| 7 | **Fresh ISO** | **`NOT TESTED`** | Post-M1.10/M1.11 ISO from canonical `main` not yet built (pending owner approval; `build-iso.yml` ready with `curl` fix) |
| 8 | **BIOS installation** | **`CONDITIONAL PASS`** | Historical M1.8 ISO passed BIOS; fresh `main` ISO BIOS install **NOT TESTED** |
| 9 | **UEFI installation** | **`CONDITIONAL PASS`** | Historical M1.8 ISO passed UEFI; fresh `main` ISO UEFI install **NOT TESTED** |
| 10 | **Debian 12→13 migration** | **`CONDITIONAL PASS`** | Real VM `12.15 → 13.8` passed; `reinstall_bootloader()` & `preserve_giri_os_release()` added after Test B exposed issues (GRUB 2.12 ran live, full 83-min APT upgrade not repeated) |
| 11 | **Automatic rollback** | **`PASS` (`ext4` only) / `DEFERRED` (Btrfs)** | Real VM reboot rollback passed (`ROLLBACK_COMPLETE`, 4/4 SHA-256 sentinels intact); Btrfs fails closed (`RC=70`, unsupported) |
| 12 | **Physical hardware** | **`NOT TESTED`** | Intel Core i5-2400 / 8 GB / HD 2000 (`8086:0102`), Wi-Fi, BT, audio, webcam, printer, NVIDIA, and Secure Boot untested |
| 13 | **Private beta readiness** | **`CONDITIONAL PASS` (After Fresh ISO + Source CVE Check)** | Canonical `main` & CI are ready to dispatch a **private tester RC ISO** once owner approves `build-iso.yml`, validates fresh BIOS+UEFI Calamares install, and reviews source-package CVEs |
| 14 | **Public release readiness** | **`BLOCKED`** | **NO-GO for public GA** until offline GPG signing key, full source-package CVE remediation/triage, approved artifact hosting, fresh `main` ISO BIOS/UEFI Calamares validation, GitHub branch protection, and physical hardware testing pass |

---

### Summary Roll-Up
- **Canonical Git Integration:** **`PASS`**
- **Engineering Closure (`main` CI & Code Quality):** **`PASS` (with documented non-blocking limits)**
- **Private Beta Tester RC:** **`NOT YET GO` → `CONDITIONAL PASS` pending authorized fresh ISO build, BIOS/UEFI install walkthrough, and source-package CVE scan**
- **Public Release / GA:** **`BLOCKED`**

# Giri OS — Release Engineering Status & Phase A Audit

**Date:** 2026-12-30  
**Repository:** `https://github.com/abhinavgiri45/giri-os`  
**Canonical Branch:** `main` (`318496047bedf049954ae2383d77b582b75463e6` — verified matching `origin/main`; prior green code baseline `3d58c106475828a4d22b391c51aeba4a7d78c96c`)  
**Milestone Policy:** Frozen at **M1.1–M1.11** (no M1.12 created; M1.10/M1.11 preserved, not restarted)  
**Uncommitted Local Changes:** Present in `F:\giri-os-main-integration` — **no commit or push executed** (awaiting owner approval).

---

## 1. Phase A — Initial Read-Only Repository & Environment Audit

| Area | Existing Implementation | Evidence | Missing Work | Risk | Status |
| :--- | :--- | :--- | :--- | :---: | :---: |
| Canonical `main` & ancestry | `main` is GitHub default branch; `a4ac300`..`702c6b4` + `589be6a` reachable; Orbit `f82b4bf` excluded | `git ls-remote`, `gh repo view`, `git worktree list` (10 worktrees) | None (do not modify `f82b4bf`) | Low | **PASS** |
| Native C17/C++20 / Qt6 build & CTest | 12 suites green on `3d58c10` (`-Werror`, 3× ASan/UBSan, `.deb` lifecycle, `shellcheck`, `cppcheck`, Xvfb) | GitHub Actions `52604474190` (`success`) | Re-run CI after new Phase C/D/E/F edits (now 13 suites) | Low | **PASS** *(baseline)* / **NOT TESTED** *(new edits)* |
| M1.10 Debian 12→13 migration & `ext4` rollback | `ReleaseMigrationEngine`, `OsRollbackManager`, `giri-migrate-helper`, `giri-upgrade-recovery.service` | Historical VM `M1.10-Closure` (`SUCCESS` + `ROLLBACK_COMPLETE`, 4/4 SHA-256) | Repeat full 83-min upgrade post-GRUB/`os-release` fix when practical; Btrfs stays `RC=70` | Med | **PARTIAL** *(post-fix full rerun pending)* |
| Source-package SBOM & CVE scan | Legacy binary-only OSV scan missed `libssl3→openssl` (`0` vs `67`) | Now fixed via `tools/giri-sbom-cve-scan.py` + `tests/test_sbom_cve_scan.py` `7/7 OK` + live CycloneDX 1.5 scans (`debian12` `2,837`, `debian13` `2,642`) | Capture 6-col `${source:Version}` TSV on fresh ISO; apply `DLA-5015-1`/`DSA-6738-1`; monitor 2026 `not yet assigned` CVEs | Med-High | **PARTIAL** *(pipeline complete; triage/updates ongoing)* |
| Release signing architecture | `docs/GIRI_OS_RELEASE_SIGNING_AND_WORKFLOW.md` + `gpgv` in `R2UpdateBackend.cpp` | Now extended with `ReleaseSecurity.{hpp,cpp}`, `tools/giri-sign-release.sh`, `test_giri_dual_storage.cpp` | **Production offline GPG key NOT provisioned**; run CI disposable-key test | High | **BLOCKED** *(prod key)* |
| Dual-backend artifact hosting | Only `CloudflareR2StorageBackend` existed (inactive, card/18+ blocked) | Now implemented `GitHubReleasesStorageBackend` (default), optional `BackblazeB2StorageBackend`, `UpdateStorageSelector`, `tools/giri-b2-publish.sh` | Run Debian 12 CI mock tests; owner decision on live B2 account/region (optional) | Med | **PARTIAL** *(code complete; CI & live B2 pending)* |
| Updater integration (`giri-update-native`) | Unprivileged Qt6 UI + Polkit `auth_admin` (`allow_gui=false`) | Updated `main.cpp` Diagnostics + `--verify` for dual backend & `ReleaseSecurity` | Run Debian 12 CI `-Werror` + live `--verify` | Low-Med | **PARTIAL** *(CI pending)* |
| GitHub Actions & CodeQL | `19/19` SHA-pinned `uses:`, read-only default perms; CodeQL used `build-mode: none` | Updated `codeql.yml` (`build-mode: manual` Qt6 DB), `native-build-test.yml` (`gpgv`/`gnupg`, Python tests, `shellcheck`), `build-iso.yml` (SBOM capture) | Push & observe real CodeQL Qt6 manual build & `native-build-test.yml` | Med | **PARTIAL** *(CI pending)* |
| GitHub repository protections | `secret_scanning` & `push_protection` **enabled**; `default_workflow_permissions: read` | `gh api` read-only audit: `main` protection `HTTP 404`, `dependabot_security_updates: disabled`, `sha_pinning_required: false` | Owner enables branch protection, Dependabot updates, private vulnerability reporting | Med | **HOLD** *(owner repo admin)* |
| Fresh `main` ISO & BIOS/UEFI Calamares install | `build-iso.yml` ready (`curl`, `gpgv`, SBOM capture) | Local `F:` has `5.11 GB` free; **no ISO dispatched** | Owner authorization to dispatch `build-iso.yml` & select download disk | High | **NOT TESTED** |
| Physical hardware (`i5-2400` / HD 2000 `8086:0102`) | Safe live-USB test plan documented | VirtualBox VMSVGA only (9 powered-off VMs) | Owner physical USB boot test | High | **NOT TESTED** |

## 2. Environment Summary

- **Worktrees:** All 10 intact (`9` original worktrees untouched + `F:\giri-os-main-integration` holding uncommitted Phase B–I changes).
- **Local tools on Windows host:** Python 3.15, `curl.exe`, `gh`, `git`, `VBoxManage` (`C:\Program Files\Oracle\VirtualBox\VBoxManage.exe`). **Missing locally:** `g++`, `gcc`, `cmake`, `ninja`, `gpg`, `gpgv`, `shellcheck`, `cppcheck`, `trivy`, `osv-scanner`, `grype`, `docker`, configured WSL distro.
- **Disk usage:** `F:` `54.92 GB` used / **`5.08 GB` free** (added ~26 MB Debian `Packages.gz` indices + ~8 MB CycloneDX/OSV JSON evidence); `C:` `124.57 GB` used / **`280.60 GB` free**.
- **Safety:** `DOT_ENV=False`, `DOT_ENV_EXAMPLE=False`, `SECRET_HITS=0`, `YAML_OK=6`, `TOTAL_USES=19 UNPINNED=0`, `PY_COMPILE=33 FAIL=0`, `CPP_ERR=0`, `SH_ERR=0`.

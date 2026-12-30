# Giri OS — Master Private Beta Release Report (`0.1.0-beta.1` Preparation)

**Report Date:** 2026-12-30  
**Target Private Beta Date:** 2027-01-01 *(NOT RELEASED — see honest separated verdicts below)*  
**Primary OS Repository:** `https://github.com/abhinavgiri45/giri-os` (`PUBLIC`, `default_branch: main`)  
**Website Repository:** `https://github.com/abhinavgiri45/giri-os-website` (`PUBLIC`, `https://giri-os.pages.dev`)  
**Official Tagline:** *A new way to experience computing.*  
**Milestones:** Frozen at **M1.1–M1.11** (Giri Orbit `f82b4bf` permanently excluded; M1.10 Debian 12→13 migration & `ext4` rollback preserved; `btrfs` rollback `RC=70` unsupported)

---

## 1. Separated Release Acceptance Verdicts

| Gate / Area | Verdict | Evidence Summary |
| :--- | :---: | :--- |
| **SOURCE IMPLEMENTATION** | **`CONDITIONAL PASS`** | All offline defects fixed (`L-01`, `L-02`, `L-03`, `I-02`, `I-03`) on `release/private-beta-prep` (`3184960` + `28` uncommitted files; `main` untouched; zero staging/commit) |
| **AUTOMATED CI (Debian 12)** | **`HOLD (NOT RUN)`** | Baseline `3d58c10` green (`52604474190`, `52604474176`); current release branch NOT yet committed/pushed (requires explicit owner authorization for `git add`/`commit`/`push`/PR) |
| **SECURITY & SUPPLY CHAIN** | **`HOLD`** | Local `SECRET_HITS=0`, `YAML_OK=7` (`21/21` SHA pins), `brave-browser 1.101.68` current (Dec 22, 2026), `--security true` verified in `live-build/auto/config`; **`H-01`** (`private-release-publish` env missing on `abhinavgiri45/giri-os`), **`DLA-5015-1`** (`imagemagick deb12u17`), **`DSA-6738-1`** (`exim4 deb13u8`), and 2026 `needs_manual_review` CVEs remain open |
| **PRODUCTION SIGNING** | **`BLOCKED`** | Verification-only `gpgv` + `tools/giri-sign-release.sh` ready; air-gapped Ed25519 production key **NOT provisioned** (cannot claim signed release without owner key) |
| **ISO BUILD (`main`)** | **`HOLD (NOT BUILT)`** | `build-iso.yml` ready (16 native binaries, 6-col TSV, CycloneDX 1.5); **`F:` has `5.08 GB` free** (`C:` has `280.55 GB` free) — requires explicit owner approval for `C:\GiriOS-PrivateBeta-Validation\` (`~12–16 GB`) and `build-iso.yml` dispatch |
| **BIOS INSTALLATION** | **`NOT TESTED`** | Pending fresh `main` ISO build & disposable VM test |
| **UEFI INSTALLATION** | **`NOT TESTED`** | Pending fresh `main` ISO build & disposable VM test |
| **MIGRATION & ROLLBACK** | **`PARTIAL` (Historical)** | Historical M1.10 VM passed (`12 → 13` + `ext4` `ROLLBACK_COMPLETE` 4/4 SHA-256); not yet re-run on fresh `main` ISO; `btrfs` remains `RC=70` unsupported |
| **PRIVATE DISTRIBUTION** | **`HOLD`** | B2-primary (`giri-os-releases`, `us-west-004`) + private GitHub fallback (`abhinavgiri45/giri-os-private-releases`, verified `private: true`) implemented & mock/end-to-end tested; `H-01` env missing on public repo; no live upload executed; **no automated download-auth broker deployed** |
| **WEBSITE DEPLOYMENT** | **`CONDITIONAL PASS` (Local Build Ready, NOT Deployed)** | Clean isolated branch `release/private-beta-website` prepared from `origin/main` (`846cbfd`) in scratch clone; **`npm run build` (`19` pre-rendered routes) & `npm run test:all` PASSED (`exit 0`)**, `WEB_DIST_SECRET_CHECK=0`; NOT pushed/deployed yet (live `https://giri-os.pages.dev` still serves `846cbfd`) |
| **PHYSICAL HARDWARE** | **`NOT TESTED`** | Intel Core i5-2400 / 8 GB DDR3 / Intel HD Graphics 2000 (`8086:0102`) untested on bare metal |
| **PRIVATE BETA READINESS** | **`HOLD`** | **NOT declared released.** Cannot release until CI, `H-01`, signing, fresh ISO, BIOS/UEFI/Calamares installs, advisory refreshes, and private download authorization complete |

---

## 2. Starting & Ending Repository States

### A. Primary OS Repository (`F:\giri-os-main-integration`)
- **Starting / Ending `main`:** `318496047bedf049954ae2383d77b582b75463e6` (matches `origin/main`; **untouched**)
- **Active local review branch:** `release/private-beta-prep` (at `3184960`, `staged_count=0`, `index.lock=False`)
- **Working-tree entries:** `28` prior (`7` modified tracked + `21` untracked) + **`1`** this report = **`29`** entries
- **Modified tracked (7):** `.github/workflows/build-iso.yml`, `.github/workflows/codeql.yml`, `.github/workflows/native-build-test.yml`, `debian/rules`, `native/cpp/giri-shell-core/CMakeLists.txt`, `native/cpp/giri-update-native/src/main.cpp`, `native/tests/CMakeLists.txt`
- **Untracked code/tests/workflow (12):** `.github/workflows/publish-private-release.yml`, `DualStorageBackend.{hpp,cpp}`, `ReleaseSecurity.{hpp,cpp}`, `test_giri_dual_storage.cpp`, `tests/{test_dual_private_publish,test_sbom_cve_scan}.py`, `tools/{giri-b2-publish.sh,giri-dual-publish.py,giri-sbom-cve-scan.py,giri-sign-release.sh}`
- **Untracked reports (10):** this report + 9 companion `GIRI_OS_*.md` reports
- **Disk space:** `F:` **`5.08 GB` free** (`54.92 GB` used) · `C:` **`280.55 GB` free** (`124.62 GB` used)
- **Safety:** `.env` = `False`, `.env.example` = `False`, zero commits/pushes/PRs/dispatches/uploads/key-gens/deletions/Orbit leaks.

### B. Official Website (`abhinavgiri45/giri-os-website`)
- **Local `F:\giri-os-website`:** **Untouched** (`88789b0`, stale with pre-existing owner edits).
- **Clean scratch clone:** `C:\Users\abhin\.gemini\antigravity\brain\2c3a2295-0cc9-4bb2-8436-e996fc3279f4\scratch\giri-os-website-prep`
- **Base commit:** `846cbfde22bf778b45b11a536062c6080f7f54e2` (`origin/main`, `2026-12-25`)
- **Branch:** `release/private-beta-website` (**6 modified files, `+439 / -62`, uncommitted, unpushed**)
  - `src/pages/DownloadsPage.tsx` (Public vs Private Beta `0.1.0-beta.1` vs Public Release tiers; zero fake download buttons/public ISO links; SHA-256 + Ed25519 `gpgv` instructions; BIOS/UEFI/Calamares + `ext4` rollback / `btrfs` `RC=70`; honest HD 2000 untested notice)
  - `src/pages/StatusPage.tsx` (updated to Dec 30, 2026 canonical `main` `3184960` / green baseline `3d58c10` / open gates)
  - `src/pages/SecurityPage.tsx` (zero client creds, offline Ed25519 status, CycloneDX 1.5 SBOM/CVE monitoring, Brave `1.101.68`, private disclosure)
  - `src/data/downloads.ts` (`main`, `0.1.0-beta.1`, `4 GB`/`25 GB ext4`, honest blockers)
  - `src/data/changelog.ts` (added Dec 30, 2026 entry)
  - `src/utils/seo.ts` (removed stale `"Genesis to Orbit"` → `"Genesis 0.1"`)
- **Live site check (`https://giri-os.pages.dev`):** `HTTP/1.1 200 OK` (currently serves prior `846cbfd`, NOT yet deployed).

---

## 3. Defects Fixed & Verified (Cumulative Across Sprint)

- **Redirect / download safety (`DualStorageBackend.{hpp,cpp}`):** Removed blind `curl -L`; explicit max-3-hop allowlist validation + cross-origin `Authorization` strip; same-filesystem `.hop` file + explicit `Range` + `Content-Range` check preventing `302`/`503`/`403` `.part` corruption; `lstat`/`O_NOFOLLOW` symlink guards; SSE-B2 `AES256`; `x-amz-meta-sha256` `HEAD` verification; `stripUrlQueryForLog()`; canonical `GIRI_B2_BUCKET` (no aliases); B2-primary + private GitHub fallback; `GitHubAppAuth` rejecting `abhinavgiri45/giri-os`.
- **JSON parser (`ReleaseSecurity.cpp`):** Depth-1 balanced array/object scan, duplicate `relative_path` rejection, zero-size `deb`/`iso` rejection.
- **L-01 (`tools/giri-dual-publish.py`):** Deterministic orphaned-draft retry, published/duplicate draft refusal, repo `full_name` & `html_url` check, manifest SHA-256 conflict refusal, extra-asset refusal, atomic per-`(repo,tag)` lock, pre-publish re-verification, `PARTIAL` (`exit 75`).
- **L-02 (`tools/giri-b2-publish.sh`):** Shared `upload_immutable_verified()` covering artifacts, `manifest.json.asc`, and `manifest.json` (manifest-last); distinguishes genuine `404` from non-`404` errors (`exit 74`), skips identical verified objects, refuses conflicting/unverifiable objects (`exit 73`).
- **L-03 & I-03 (`.github/workflows/native-build-test.yml`):** Explicit `python3` & `openssl`, expanded `push`/`pull_request` `paths` (`tools/**`, `tests/**`, `debian/**`, `.github/workflows/**`, `scripts/verify-deb-lifecycle.sh`), 12-target `build-san` PIE verification loop.
- **I-02 (`native/tests/CMakeLists.txt`):** Updated stale `# 2k.` comment.
- **ISO audit (`build-iso.yml`):** Expanded SquashFS check to `16` native binaries (incl. `giri-osk-native`, `giri-store-native`) + 6-col TSV + CycloneDX 1.5 SBOM. Confirmed `build/live-build/auto/config` already sets `--security true` (pulls `bookworm-security` on fresh build).
- **Website (`release/private-beta-website`):** Removed stale `"Genesis to Orbit"` title and outdated M1.5/Dec 25 text; prepared honest `0.1.0-beta.1` private-beta pages.

---

## 4. Test Results Executed

| Suite / Check | Result | Duration / Exit | Scope |
| :--- | :---: | :---: | :--- |
| `tests/test_dual_private_publish.py` | **`OK` (`8` pass, `1` skip)** | `44.274s` / `0` | Real `tools/giri-b2-publish.sh` end-to-end (`6` scenarios) + L-01 (`11` cases) + CI contract + mock GitHub App; `openssl` RS256 skipped on Windows (runs in Deb 12 CI) |
| `tests/test_sbom_cve_scan.py` | **`OK` (`7/7`)** | `0.053s` / `0` | Source mapping, 6-col TSV, CycloneDX 1.5, triage |
| `sh.exe -n` (`giri-b2-publish.sh`, `giri-sign-release.sh`) | **`PASS`** | `0` | POSIX syntax |
| `local_audit.py` | **`PASS`** | `0` | `YAML_OK=7`, `TOTAL_USES=21 UNPINNED=0`, `PY_COMPILE=35 FAIL=0`, `CPP_ERR=0`, `SH_ERR=0`, `SECRET_HITS=0`, `DOT_ENV=False`, `DOT_ENV_EXAMPLE=False` |
| Website `npm ci && npm run build && npm run test:all` | **`PASS`** | `2m20s` / `0` | `tsc`, `vite build` (`2548` modules, `435.9 KB` JS / `45.5 KB` CSS), `19` pre-rendered HTML routes, responsive, prod dist & SEO tests |
| Website `dist/assets/*.js` secret/alias scan | **`PASS` (`0` hits)** | `0` | Zero creds, zero private repo names, zero `Genesis to Orbit`, zero stale hash |
| Debian 12 CI (`13/13` CTest, GCC 12 `-Werror`, ASan/UBSan `3×`, `shellcheck`, `cppcheck`, Ed25519 `gpgv`, OpenSSL RS256, manual Qt6 CodeQL) | **`NOT RUN`** | — | Prior baseline `3d58c10` green (`52604474190`, `52604474176`) |
| Fresh `main` ISO, BIOS/UEFI Calamares, migration/rollback rerun, live B2/GitHub publish, website deploy, physical HD 2000 | **`NOT RUN`** | — | Blocked on owner approvals & infra |

---

## 5. Security, CVE & Signing Status

- **`DLA-5015-1` (`imagemagick`, Deb 12):** Installed snapshot `deb12u16` → fixed **`8:6.9.11.60+dfsg-1.6+deb12u17`** (`2026-12-28`). Fresh ISO build with `--security true` pulls fix; verify in fresh `giri-os-sbom.tsv`. *(Deb 13 snapshot also retained legacy Bookworm `imagemagick-6` `deb12u16` alongside `imagemagick 7` `deb13u15`.)*
- **`DSA-6738-1` (`exim4`, Deb 13):** Not installed on Deb 12 snapshot; Deb 13 snapshot `deb13u7` → fixed **`4.98.2-1+deb13u8`** (`2026-12-29`). Verify post-upgrade.
- **`brave-browser` / `brave-keyring`:** `1.101.68` / `1.20` — matches latest stable Brave Linux release (**`v1.101.68`**, Dec 22, 2026). Re-verify on fresh ISO.
- **2026 `needs_manual_review` CVEs:** `1,933` Deb 12 (+ `11` fetch timeouts), `2,195` Deb 13 — kept visible; re-scan fresh 6-col TSV after ISO build.
- **GitHub config (read-only API):** `3/3` secret names present, `6/6` canonical variables verified (`App ID 6464687 != Installation ID 199390019`), `abhinavgiri45/giri-os-private-releases` **`private: true`**. **`H-01` STILL OPEN:** `private-release-publish` environment is missing in `abhinavgiri45/giri-os` (exists on private repo with `protection_rules: []`). Unused extra variable `GIRI_GITHUB_FALLBACK_OWNER` noted.
- **ISO / Signatures / Screenshots:** ISO **`NOT YET BUILT`** · SHA-256 **`[PENDING FRESH BUILD]`** · Production Ed25519 signature **`NOT PROVISIONED`** · Fresh `main` X11/Calamares screenshots **`NOT YET CAPTURED`**.

---

## 6. Exact Owner Authorizations Required to Complete Launch

1. **OS Review PR (`abhinavgiri45/giri-os`):** Authorize staging the reviewed files (plus `git update-index --chmod=+x` on the 4 new `tools/` scripts), committing on `release/private-beta-prep`, pushing, and opening a PR to `main` to run real Debian 12 CI + manual Qt6 CodeQL. *(Specify whether to include all 29 entries or code+tests+workflows only.)*
2. **Fix `H-01`:** Create **`private-release-publish`** environment in `https://github.com/abhinavgiri45/giri-os/settings/environments` with required reviewer (`abhinavgiri45`), admin bypass OFF, deployment branch `main`, and consider moving the 3 publishing secrets into that environment.
3. **Storage & Fresh ISO:** Approve disposable validation directory **`C:\GiriOS-PrivateBeta-Validation\`** (`~12–16 GB` from `280.55 GB` free on `C:`), leaving `F:` (`5.08 GB` free) untouched; after CI is green, authorize dispatching `.github/workflows/build-iso.yml`.
4. **Offline Production Signing Key:** Provision air-gapped Ed25519 master + `[S]` subkey outside Git/CI/VM (or explicitly approve temporary checksum-only private testing).
5. **Private Download Delivery:** Choose manual short-lived B2 presigned GET URLs / private-repo collaborator invite for `0.1.0-beta.1` ISO, or approve building a separate authenticated HTTPS download-auth broker for automated in-OS updates.
6. **Website Push & Deploy (`abhinavgiri45/giri-os-website`):** Authorize committing/pushing `release/private-beta-website` (and PR/merge to `main` for Cloudflare Pages deploy to `https://giri-os.pages.dev`).
7. **Live Hardware:** Confirm whether physical Intel Core i5-2400 / 8 GB / Intel HD Graphics 2000 (`8086:0102`) USB testing is available.

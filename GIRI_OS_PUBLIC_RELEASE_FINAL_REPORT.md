# Giri OS — Final Public Release Master Execution Report

**Report Date:** 2026-12-30  
**Official Verdict:** **`HOLD` — NOT `PUBLIC RELEASED`**  
**Primary OS Repository:** `https://github.com/abhinavgiri45/giri-os` (`PUBLIC`, `default_branch: main`)  
**Canonical `main` Code HEAD:** `a9ca8405ad9daed93707d43f112db13ca707783f` *(this report commit follows on `main`)*  
**Official Website Repository:** `https://github.com/abhinavgiri45/giri-os-website` (`PUBLIC`, `main`: `e30381ff15f6ff749dca726a18fc81868b3feea1`)  
**Live Website:** `https://giri-os.pages.dev` *(accurately shows `0.1.0-beta.1` / `HOLD` — zero fake download links)*  
**Official Tagline:** *A new way to experience computing.*  
**Scope Boundaries Preserved:** Milestones frozen at **M1.1–M1.11** · Giri Orbit (`f82b4bf`) permanently excluded · M1.10 Debian 12→13 migration & automatic `ext4` OS rollback preserved (`btrfs` remains `RC=70` unsupported) · Private repo `abhinavgiri45/giri-os-private-releases` remains `private: true` · Zero production keys generated · Zero unsigned releases published · `F:` (`5.08 GB` free) & all pre-existing VMs/worktrees untouched.

---

## 1. Canonical `main` Commit History (Direct Authorized Integration)

| Commit SHA | Summary |
| :--- | :--- |
| `318496047bedf049954ae2383d77b582b75463e6` | Prior canonical `main` documentation baseline (`3d58c10` green code baseline) |
| `fd46e04a7ce46972699b8755d3d7d497a3263e22` | `feat(release): add ReleaseSecurity, B2-primary DualStorageBackend, and updater integration` |
| `b67cf3ad90d6d1ad39b8a5ee4c9786c569584620` | `feat(ci): add dual private publishers, SBOM scanner, offline signing helper, and CI hardening` (all 4 `tools/` scripts `100755`) |
| `50d22dd86f9d81361da0370e49c1b373c3a43e3f` | `docs(release): add dual distribution, signing, SBOM/CVE, and beta readiness reports` |
| `aa08c84cc9f4bc9229e5f78e1041b476890024f7` | `fix(ci): initialize DualMockObj.sha256Meta and use liblightdm-gobject-1-dev on Ubuntu 24.04` |
| `711919c8782dc12f527ea4548ea49ab02cf0aa65` | `test(ci): filter ListObjectsV2 mock responses by decoded prefix` |
| `d48d5cf31cafbe23742fdf91cee33d148bab4ce2` | `test(ci): chmod +x and enforce LF on mock publisher shims` |
| `8c78609eec1d46d154c0a79c379ece0dc2cc34e8` | `test(iso): align pre-flight assertions with M1.9-M1.11 Topbar, Settings, and Polkit hardening` |
| `a9ca8405ad9daed93707d43f112db13ca707783f` | `fix(iso): avoid live-build 3.x bookworm/updates 404 and include ca-certificates in debootstrap` |

**Website (`abhinavgiri45/giri-os-website` `main`):** `846cbfd` → **`e30381ff15f6ff749dca726a18fc81868b3feea1`** (`6` files, `+439/-62`, stale `"Genesis to Orbit"` → `"Genesis 0.1"`).

---

## 2. Verified Defects Caught & Permanently Fixed During Execution

1. **GCC 12 `-Werror=missing-field-initializers` & Ubuntu 24.04 CodeQL apt dep (`aa08c84`):** Initialized `DualMockObj.sha256Meta` in `test_giri_dual_storage.cpp`; switched CodeQL Ubuntu 24.04 job to `liblightdm-gobject-1-dev`.
2. **Mock S3 `ListObjectsV2` prefix filter (`711919c`):** Added URL-decoding (`%2F`) and prefix filtering in `DualMockServer` plus explicit `listRes.keys[0] == "iso/big.bin"` verification.
3. **Linux POSIX shim permissions (`d48d5cf`):** Enforced LF line endings and `chmod(0o755)` on temporary mock shims (`gpgv`, `sha256sum`, `jq`, `aws`) in `tests/test_dual_private_publish.py`.
4. **Stale ISO pre-flight assertions (`8c78609`):** Aligned `tests/test_giri_suite.py` (`test_40`, `test_41`) with deliberate M1.9–M1.11 changes from `e440faeb`: recording telemetry (`giri_sys_query_recording_state`) + separated sharing indicator (`giri-sharing.state`), `giri-control-native` `kTotalSections = 17`, and strengthened Polkit `auth_admin` (rejecting `auth_admin_keep`, verifying `migrate`/`rollback` and no `allow_gui=true`).
5. **ISO build `bookworm/updates` 404 + HTTPS bootstrap TLS failure (`a9ca840`):** `e440faeb` had flipped `--security false` → `true` (causing Ubuntu 24.04 `live-build 3.0~a57` to emit obsolete `http://security.debian.org bookworm/updates` → HTTP 404) and switched `bookworm-security.list.chroot` to `https://` without `ca-certificates` in `debootstrap`. Set `--security false` in `build/live-build/auto/config` (keeping official HTTPS `bookworm-security` via `config/archives/bookworm-security.list.chroot` and `01-setup-giri-branding.hook.chroot`) and added `--include=ca-certificates` to `DEBOOTSTRAP_OPTIONS` in both `build/live-build/auto/config` and `scripts/build-iso.sh`. Verified live in run `52749988213` pulling patched packages over HTTPS.

---

## 3. Live GitHub Actions Verification Evidence

| Workflow | Run ID | Commit SHA | Result | Key Evidence |
| :--- | :---: | :---: | :---: | :--- |
| **`native-build-test.yml`** | `52748490243` | `8c78609` *(native/test/tool code identical to `a9ca840`)* | **`PASS`** | Xvfb + Openbox + Picom + Dunst + GiriGlassKit (`3m24s`, `GIRI_SPACE_NATIVE_OK`); Release/Debug `-Werror` (`6m31s`); **CTest `13/13` (`100%`)**; **ASan/UBSan `3×` (`12/12` each)**; `giri-hw-native --json`; **`GIRI_DEB_LIFECYCLE_OK pkg=giri-os-native_0.1.0-1_amd64.deb upgrade=0.0.9-1->0.1.0-1 purge_preserved=true`**; `shellcheck -S warning`; `cppcheck`; Python suites **`16/16` (`3.393s`, `0` skipped, incl. live `openssl` RS256 + `tools/giri-b2-publish.sh` e2e)** |
| **`codeql.yml`** | `52749987106` | `a9ca840` | **`PASS`** | `Analyze Python` (`1m9s`); `Analyze C and C++ (Manual Qt6 Build + Compilation DB)` (`5m53s`); **`0` open code-scanning alerts** |
| **`build-iso.yml`** | `52749988213` | `a9ca840` | **`PASS`** | Native Deb 12 stage (`2m25s`); `41/41` pre-flight suite; ISO compile (`10m47s`, total job `20m27s`); SquashFS audit (`16/16` native binaries, 7 wallpapers, Plymouth, Calamares cleanup, Brave pin, CycloneDX 1.5 SBOM); `sha256sum -c` **`OK`**; QEMU BIOS + UEFI desktop screenshots captured |

*Non-blocking runner annotation:* `Node.js 20 is deprecated` warning on pinned `actions/checkout` / `actions/upload-artifact` / `actions/download-artifact` v4 SHAs.

---

## 4. Fresh Production-Candidate ISO Evidence (`build-iso.yml` Run `52749988213`)

- **Artifact Name:** `Giri-OS-0.1-Genesis-AMD64` (Artifact ID `18243025115`, zip `1,755,514,648` bytes) — *NOT downloaded locally to keep `F:` untouched and `C:` clean.*
- **Small Evidence Artifact Downloaded:** `Giri-OS-Boot-Evidence` (ID `18241494674`, `4,147,069` bytes).
- **ISO Filename:** `giri-os-0.1-genesis-v6-amd64.iso`
- **ISO Size:** `1,762,754,560` bytes (`1,681 MB`)
- **SHA-256:** `4227e3b339fb1784c79326b3d3ac7ab3946ff3318a1d66ab2bc45a70bd107159` (`giri-os-0.1-genesis-v6-amd64.iso: OK`)
- **Signature:** **NONE** (`NOT SIGNED` — awaiting owner's air-gapped Ed25519 production signing key).
- **Kernel:** `linux-image-6.1.0-59-amd64` (`6.1.195-1`, fetched over verified HTTPS `bookworm-security`).
- **Brave Browser:** `brave-browser_1.101.68_amd64.deb`, `required_primary_fpr=DBF1A116C220B8C7164F98230686B78420038257`, no unsafe Chromium flags.
- **SBOM (CycloneDX 1.5):** `SBOM_OK distro=bookworm eco=Debian:12 bins=1356 source_mapped=1355 third_party=3 out=releases/giri-os-cyclonedx-1.5.json`
- **QEMU Headless Smoke Test (`BOOT-TEST-STATUS.txt`):** Script status **`PARTIAL`** strictly because no kernel serial markers were captured (`180.9s` BIOS / `180.8s` UEFI). **Visual inspection of `qemu-bios-175s.png` (`12:46:57`) and `qemu-uefi-175s.png` (`12:49:53`) confirms BOTH BIOS and UEFI booted straight to the live Giri Space desktop** — crisp glass ribbon wallpaper, `G` session menu left, centered live clock, right icons (`Network`, `Volume`, `Control Center`, `Bell`), rounded floating glass Dock with Brave/Files/Terminal/Notes/Gallery/Monitor/Settings, `Trash`, and `Install Giri OS 0.1 Genesis` desktop shortcut; zero legacy mode labels or bottom-right watermark.

---

## 5. Security, CVE & Hosting Status

- **`DLA-5015-1` (`imagemagick`, Deb 12):** **FIXED in fresh ISO `52749988213`!** Verified in build log: `imagemagick-6-common`, `libmagickcore-6.q16-6`, and `libmagickwand-6.q16-6` upgraded to **`8:6.9.11.60+dfsg-1.6+deb12u17`** over verified `https://security.debian.org/debian-security bookworm-security`.
- **`DSA-6738-1` (`exim4`, Deb 13):** Not installed on Debian 12 ISO (`0` log matches). Verify `>= 4.98.2-1+deb13u8` post-upgrade on Debian 13.
- **`brave-browser` / `brave-keyring`:** `1.101.68` / `1.20` (matches latest Brave Linux release Dec 22, 2026).
- **2026 `needs_manual_review` CVEs:** Prior baseline triage recorded `1,933` Deb 12 (+ `11` fetch timeouts) and `2,195` Deb 13 entries; re-scan the fresh `giri-os-sbom.tsv` artifact from `52749988213` prior to public release.
- **GitHub Metadata (re-verified via API):**
  - `abhinavgiri45/giri-os`: `3/3` secret names present, `6/6` canonical variables verified, `1` unused extra variable `GIRI_GITHUB_FALLBACK_OWNER`.
  - `abhinavgiri45/giri-os-private-releases`: **`private: true`**.
  - **`H-01` STILL OPEN:** `abhinavgiri45/giri-os` has **`total_count: 0` environments** (`private-release-publish` missing on public repo; exists on private repo without protection rules).
- **B2 / GitHub App Scope:** `gh api user/installations` returned HTTP `403`; B2 bucket restriction/SSE-B2/Object Lock remain `OWNER-CONFIRMED / NOT INDEPENDENTLY VERIFIED`.
- **Disk Usage:** `F:` `54.92 GB` used / **`5.08 GB` free** · `C:` `124.88 GB` used / **`280.29 GB` free**.

---

## 6. Official Website Verification (`https://giri-os.pages.dev`)

- Built & tested cleanly from `e30381ff15f6ff749dca726a18fc81868b3feea1`: `npm ci && npm run build && npm run test:all` (`exit 0`, `2548` modules, `19` pre-rendered HTML routes, `435.9 KB` JS / `45.5 KB` CSS, `WEB_DIST_SECRET_CHECK=0`).
- Live verified on `https://giri-os.pages.dev`: `/downloads/` serves `/assets/index-_6O6d4wV.js` & `/assets/index-C5bNAYw1.css`, `DownloadsPage-DYP6u0KZ.js` (`0.1.0-beta.1`, `HOLD`, `RC=70`), `StatusPage-DM2_EqrW.js`, `SecurityPage-CVUTFL_a.js` (`CycloneDX`, `1.101.68`), `/roadmap/` (`"Genesis to Orbit"` absent).
- Website accurately displays `HOLD` with zero fake public download URLs; update with the public ISO URL + SHA-256 + detached Ed25519 signature only after all gates below pass.

---

## 7. 18-Row Final Release Acceptance Matrix

| # | Gate | Status | Evidence / Blocker |
| :---: | :--- | :---: | :--- |
| 1 | Canonical `main` source integration | **`PASS`** | Direct normal commits through `a9ca840` on `abhinavgiri45/giri-os` `main` |
| 2 | Strict GCC 12 Release + Debug `-Werror` | **`PASS`** | Run `52748490243` |
| 3 | Native CTest suite (`13/13`) | **`PASS`** | Run `52748490243` (`100%`) |
| 4 | ASan/UBSan + leak check (`3×`, `12/12`) | **`PASS`** | Run `52748490243` |
| 5 | Debian `.deb` lifecycle (install/upgrade/purge) | **`PASS`** | `GIRI_DEB_LIFECYCLE_OK` (`52748490243`) |
| 6 | Xvfb + Openbox + Picom + Dunst + GiriGlassKit | **`PASS`** | `GIRI_SPACE_NATIVE_OK` (`52748490243`) |
| 7 | `shellcheck`, `cppcheck`, Python publisher & SBOM tests (`16/16` incl. live `openssl` RS256) | **`PASS`** | Run `52748490243` (`0` skipped) |
| 8 | CodeQL (Python + C/C++ Manual Qt6) | **`PASS`** | Run `52749987106` (`0` open alerts) |
| 9 | Fresh `main` ISO build + HTTPS `bookworm-security` + 16-bin SquashFS audit + CycloneDX 1.5 SBOM | **`PASS`** | Run `52749988213` (`1,762,754,560` bytes, `SBOM_OK bins=1356`) |
| 10 | `DLA-5015-1` (`imagemagick deb12u17`) & Brave `1.101.68` pin | **`PASS`** | Confirmed in `52749988213` build log |
| 11 | QEMU BIOS + UEFI live desktop boot | **`PASS` (Visual) / `PARTIAL` (Serial)** | `qemu-bios-175s.png` & `qemu-uefi-175s.png` show live desktop; serial markers absent |
| 12 | Official website build, tests & live deploy (`HOLD` state) | **`PASS`** | `e30381f` live on `https://giri-os.pages.dev` |
| 13 | GitHub environment protection (`H-01`) | **`BLOCKED`** | `private-release-publish` missing on `abhinavgiri45/giri-os` (`total_count: 0`) |
| 14 | Offline production Ed25519 signing key & `.asc` signature | **`BLOCKED`** | Not provisioned (cannot generate silently) |
| 15 | Fresh BIOS/UEFI Calamares installed-system VM validation | **`NOT TESTED`** | Awaits owner approval for `C:\GiriOS-PrivateBeta-Validation\` (`~12–16 GB`) |
| 16 | Fresh ISO Debian 12→13 migration & `ext4` rollback rerun (`btrfs` `RC=70`) | **`NOT TESTED`** | Prior M1.10 VM passed historically; not re-run on `a9ca840` ISO |
| 17 | Public download hosting / signed manifest / live E2E publish | **`BLOCKED`** | Awaits owner decision (public read-only B2 prefix or public GitHub Releases without exposing private fallback repo) + `H-01` + signing |
| 18 | Physical hardware (i5-2400 / 8 GB / Intel HD Graphics 2000 `8086:0102`) | **`NOT TESTED`** | Bare-metal USB test required |

---

## 8. Final Verdict & Exact Required Owner Actions

**Final Verdict: `HOLD` — NOT `PUBLIC RELEASED`.**

Every code, CI, CodeQL, fresh ISO build, HTTPS security-update (`DLA-5015-1`), Brave pin, CycloneDX 1.5 SBOM, QEMU BIOS/UEFI live-desktop boot, and website-deployment step achievable without owner-only secrets/approvals is **complete and pushed to `main`**.

To transition from `HOLD` to `PUBLIC RELEASED`, complete these 5 owner actions:

1. **Fix `H-01`:** Create the **`private-release-publish`** environment on `abhinavgiri45/giri-os` (`main` branch rule, required reviewer `abhinavgiri45`, admin bypass OFF) and consider scoping the 3 publisher secrets to that environment.
2. **Provision Air-Gapped Production Signing Key:** Generate the offline Ed25519 master + `[S]` signing subkey outside Git/CI/VM, publish its public keyring/fingerprint, and sign `manifest.json` + ISO checksums.
3. **Approve Local Validation Storage:** Authorize `C:\GiriOS-PrivateBeta-Validation\` (`~12–16 GB` from `280.29 GB` free on `C:`, leaving `F:` untouched) to download `giri-os-0.1-genesis-v6-amd64.iso` (`52749988213`) and run fresh BIOS/UEFI/Calamares installs plus Debian 12→13 migration & `ext4` rollback tests (also re-scan `giri-os-sbom.tsv` for 2026 `needs_manual_review` CVEs).
4. **Select Public Download Distribution:** Approve a public read-only B2 download prefix (or public GitHub Release on `abhinavgiri45/giri-os` — **never** exposing `abhinavgiri45/giri-os-private-releases` or B2 keys), upload the signed artifacts, verify anonymous download + SHA-256 + `gpgv`, and update `https://giri-os.pages.dev` with real download links.
5. **Physical Hardware Acceptance:** Boot and validate on the target Intel Core i5-2400 / 8 GB DDR3 / Intel HD Graphics 2000 (`8086:0102`) machine via USB before removing the HD 2000 untested notice.

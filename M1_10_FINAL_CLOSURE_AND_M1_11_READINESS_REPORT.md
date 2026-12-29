# Giri OS 0.1 Genesis — M1.10 Final Closure & M1.11 Readiness Report

**Official Tagline:** *"A new way to experience computing."*  
**Founder & Lead Architect:** Abhinav Giri  
**Repository:** https://github.com/abhinavgiri45/giri-os  
**Website:** https://giri-os.pages.dev  
**Report Date:** 2026-12-29  
**Report Path:** `F:\giri-os-m1-10\M1_10_FINAL_CLOSURE_AND_M1_11_READINESS_REPORT.md`  
**M1.10 Verdict:** **`PARTIALLY COMPLETE`** *(M1.10 remains OPEN; NOT CLOSED)*  
**M1.11 Status:** **`INITIAL AUDIT ONLY`** *(`F:\giri-os-m1-11` intentionally NOT created)*

> Status key (strict §0.2 rules): **`PASS`** = implemented and verified with reproducible evidence; **`FAIL`** = tested and demonstrably broken; **`BLOCKED`** = awaiting required authorization, account action, credential, resource, or dependency; **`UNVERIFIED`** = implementation may exist, sufficient validation evidence absent; **`NOT APPLICABLE`** = genuinely does not apply.

---

## 1. Executive Summary

This final M1.10 closure pass completed real Debian 12 validation across the three areas previously left open inside the live VM, remediated all remaining Stage 3 High/Medium source-code security blockers, caught and fixed **two real defects** through new security tests and live screenshot inspection, and verified the complete Git, secret-handling, storage, and Cloudflare R2 eligibility posture:

- **Stage 1 — Real Flatpak/Flathub Lifecycle (`PASS` with documented UI click-miss & update-availability note):** Under non-root user `giritest` (`uid=1001`, `--user`), configured official `flathub` (`https://dl.flathub.org/repo/`), installed **`org.gnome.Calculator` v`51.1`** (`GPL-3.0-or-later`, commit `00516a24...`) plus `org.gnome.Platform/x86_64/51` and GL/codecs runtimes (`+1,660 MiB`), verified exported `.desktop` and `.svg` icon symlinks, **launched Calculator sandboxed inside `bwrap` as `giritest`** on real `Xorg :0` (`03-flatpak-calculator-running.png`), verified update detection honestly reports `Nothing to do.`, uninstalled `org.gnome.Calculator` cleanly while retaining shared `org.gnome.Platform` runtimes, and confirmed invalid-ID rejection (`org.invalid.DoesNotExist` → `BAD_APP_RC=1`).
- **Stage 2 — Cloudflare R2 Account & Storage Setup (`BLOCKED`):** `F:\giri-os-website\wrangler.toml` confirms an existing Cloudflare Pages project (`giri-os-website`, `giri-os.pages.dev`). Official Cloudflare R2 requires attaching a valid payment method/credit card even to activate the R2 Standard free allowance (`10 GB`-month, `1M` Class A, `10M` Class B, metered pay-as-you-go — **not** a hard spending cap). Under the owner's **Absolute Cloudflare R2 Free-Tier-Only Policy** (rule #3: never attach a payment method to bypass activation; rule #10: report `BLOCKED`), live R2 provisioning and publishing are strictly **`BLOCKED`**.
- **Stage 3 — Security & Reliability Remediation (`PASS` for remediated source findings):** Removed `GIRI_LOCKER_BIN` override (`giri-lock`), tightened `auth_admin_keep` → `auth_admin` + `allow_gui=false` on Store & Updater Polkit policies, enabled Full RELRO + NX (`CompilerWarnings.cmake`), hardened `ConfigStore::atomicWriteFile()` (`fchmod` check, `EINTR`, `fsync`), dropped `/tmp/giri-pkg-tx.lock` world-shared fallback (`StoreModel.cpp`), hardened `FileOpsModel.cpp` (`O_DIRECTORY|O_NOFOLLOW`, `openat(O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC)`, `RENAME_NOREPLACE`, dangling-symlink checks, `0700`/`0600` Trash, root normalization), hardened `UpdateClient.cpp` (exact mirror URI check + expanded `areAptArgsSafe()`), pinned GitHub Actions to verified `v4` commit SHAs with `permissions: contents: read`, migrated repo APT sources to HTTPS + `--security true`, added `umask 077` / symlink refusal in `giri-session` and `giri-update-helper`, switched greeter `secureWipe()` to `explicit_bzero`, and clarified X11 screen-capture limitations in Control Center.
- **Two real defects caught & fixed during validation:**
  1. New `FileOpsModelSecurityTest` caught `FileOpsModel::emptyTrash()` returning `ok = true` when `Trash/files` was a symlink (skipping instead of failing closed). Fixed in `FileOpsModel.cpp:754-759`; Release & ASan CTest now pass **`10/10`**.
  2. Visual inspection of `04-control-center-privacy-x11.png` caught right-edge clipping (then vertical clipping inside the narrow form-field column) on the new X11 portal disclosure label. Fixed with a full-width `portalNoteLbl` row in `giri-control-native/src/main.cpp:1688-1699`; rebuilt, deployed, and re-verified visually with zero clipping.
- **Stage 6.4 — Live Debian 12 Security Update (`PASS` for safe minor/security path):** `giri-update-helper simulate` detected two real `Debian-Security:12/oldstable-security` packages (`ntfs-3g` & `libntfs-3g89` `1:2022.10.3-1+deb12u4` → `1:2022.10.3-1+deb12u5`). `giri-update-helper apply-safe` applied both (`rc=0`), rebuilt `/boot/initrd.img-6.1.0-59-amd64`, left **`0` pending updates**, wrote `0600` `/var/log/giri-update/helper.log`, and preserved user data (`SHA-256` identical).
- **GRUB Logo Re-verified on Real Boot (`PASS` for asset swap / minor aspect defect noted):** `00-grub-menu.png` confirmed the stale `428 B` four-square tile is gone and the `9,374 B` official blue/cyan `"G"` mark renders inside GRUB (minor horizontal aspect stretch and tall blue highlight box noted honestly).
- **Stage 4 — Storage & ISO Preflight (`BLOCKED` — hard stop):** `F:` currently has **`5.56 GB` free** (`54.44 GB` used / `60.00 GB` total) after the Flatpak runtime and initramfs update expanded the VM disk. Insufficient for a fresh ISO build + clean BIOS/UEFI VMs. **No ISO build executed.**

---

## 2. Final M1.10 Verdict

**Verdict: `PARTIALLY COMPLETE` (M1.10 remains OPEN — NOT CLOSED).**

Per §7.1 closure rules, M1.10 cannot be declared `CLOSED` while mandatory gates remain `BLOCKED` or `UNVERIFIED`:
- Live Cloudflare R2 provisioning & credentialed upload/download/Range-206 E2E: **`BLOCKED`** (payment method required by Cloudflare even for free tier; no credentials).
- Fresh ISO rebuild & clean BIOS/UEFI VirtualBox installations + live Calamares UI walkthrough: **`BLOCKED`** (`5.56 GB` free on `F:` and no explicit ISO-build authorization).
- Major in-place OS upgrade (e.g., Debian 12 → 13) & automatic OS rollback snapshots: **`UNVERIFIED`** / not implemented.
- Physical hardware validation (Intel HD 2000, Wi-Fi, Bluetooth, audio/mic, webcam, printers/scanners, NVIDIA, Secure Boot): **`UNVERIFIED`** (VM only).
- Native-speaker translation review for all 22 Eighth Schedule Indian languages: **`UNVERIFIED`** (`"community-unreviewed"`).

---

## 3. Exact Git Repository, Worktree, Branch, and HEAD

| Field | Value |
| :--- | :--- |
| Repository | `https://github.com/abhinavgiri45/giri-os` |
| Active worktree | `F:\giri-os-m1-10` |
| Active branch | `feat/m1-10-complete-user-experience` |
| Base `HEAD` | `702c6b4e9cfbeba6b76ec0e79eaf5e27d203a8a0` |
| Upstream tracking branch | *(none — local uncommitted branch)* |
| Staged files | `0` |
| M1.11 worktree `F:\giri-os-m1-11` | **Does NOT exist** (`M1_11_EXISTS=False`) |

---

## 4. Initial and Final Git Status

### Active Worktree Progression
- Inherited M1.9 baseline: `81` short entries (`83` files via SHA-256 manifest).
- Prior M1.10 closure pass (`M1_10_CLOSURE_AND_M1_11_KICKOFF_REPORT.md`): `115` short entries.
- Start of this pass (after Stage 3 initial edits, pre-report): `121` short entries (`87 files changed, 10240 insertions(+), 1728 deletions(-)`).
- End of this pass (with this report): `122` short entries (uncommitted, `0` staged).

### Protected & Sibling Worktrees (Verified Read-Only at Start and End — 100% Untouched)

| Worktree | Branch | HEAD | Dirty Count | Status |
| :--- | :--- | :--- | :---: | :--- |
| `F:/giri-os-m1-10` *(active)* | `feat/m1-10-complete-user-experience` | `702c6b4` | `121` *(pre-report)* | Active |
| `C:/Users/abhin/Desktop/giri-os` *(protected)* | `feature/genesis-stabilization` | `1f9675c` | `196` | **Untouched** |
| `F:/giri-os-m1-9` *(sibling)* | `feat/m1-9-desktop-completion` | `702c6b4` | `81` | **Untouched** |
| `C:/Users/abhin/AppData/Local/Temp/giri-os-ci-m1-2-validation` | `ci/m1-2-native-recovery-validation` | `5e5852a` | `209` | **Untouched** |
| `C:/Users/abhin/AppData/Local/Temp/giri-os-p2-rec-1796793860` | *(detached)* | `ac5d5b3` | `203` | **Untouched** |
| `C:/Users/abhin/AppData/Local/Temp/giri-os-wallpapers` | `feature/official-wallpaper-collection` | `1f9675c` | `203` | **Untouched** |
| `F:/giri-os-m1-2-ii` | `feat/m1-2-ii-desktop-completion` | `77028f3` | `1` | **Untouched** |
| `F:/giri-os-m1-2-ii-polish` | `feat/m1-7-multi-user-rc` | `d5cf716` | `1` | **Untouched** |
| `F:/giri-os-m1-8` | `feat/m1-8-release-closure` | `702c6b4` | `0` | **Untouched** |

---

## 5. Files Changed, Added, and Removed

*(Distinguishing changes in this final Stage 3 + validation pass from inherited M1.9/M1.10 work; zero tracked files deleted.)*

### A. Modified in This Final Closure Pass (`16` tracked files)
1. `.github/workflows/build-iso.yml` — `permissions: contents: read`, SHA-pinned `actions/checkout`, `upload-artifact`, `download-artifact` (`v4`), removed `sudo -E`, replaced hardcoded `| **PASS** |` summary line.
2. `.github/workflows/native-build-test.yml` — `permissions: contents: read`, SHA-pinned `actions/checkout` & `upload-artifact` (`v4`).
3. `build/live-build/auto/config` — `--security false` → `--security true`.
4. `build/live-build/config/archives/bookworm-security.list.chroot` — `http://` → `https://`.
5. `build/live-build/config/hooks/live/01-setup-giri-branding.hook.chroot` — `http://` → `https://` APT mirrors.
6. `desktop/giri-space/session/giri-lock` — fixed `PATH`, mode `700` safe dir check, removed `GIRI_LOCKER_BIN` override (fixed non-symlink `/usr/bin/i3lock`).
7. `desktop/giri-space/session/giri-session` — `umask 077`, `chmod 0700 "$LOG_DIR"`, symlink refusal on log dir/files.
8. `native/cmake/CompilerWarnings.cmake` — `-Wl,-z,relro,-z,now` and `-Wl,-z,noexecstack` on non-sanitizer Linux builds.
9. `native/cpp/giri-control-native/src/main.cpp` — honest X11 screen/input-capture limitation notice + full-width `portalNoteLbl` row & `aptLbl` word-wrap fix.
10. `native/cpp/giri-greeter-native/src/main.cpp` — `explicit_bzero()` on Linux glibc (`>= 2.25`) in `secureWipe()`.
11. `native/cpp/giri-shell-core/src/ConfigStore.cpp` — `fchmod` error check, `EINTR` retry loop, `wr == 0` guard, `::fsync(fd)`.
12. `native/cpp/giri-shell-core/src/FileOpsModel.cpp` — POSIX descriptor-relative `O_DIRECTORY|O_NOFOLLOW`, `openat(O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC)`, `RENAME_NOREPLACE`, dangling-symlink & `..` traversal guards, `0700`/`0600` Trash, root normalization (`"/"`, `"/."`, `"/.."`), and `emptyTrash()` fail-closed fix on symlinked subdirectory.
13. `native/cpp/giri-shell-core/src/StoreModel.cpp` — removed world-shared `/tmp/giri-pkg-tx.lock` fallback.
14. `native/cpp/giri-shell-core/src/UpdateClient.cpp` — exact mirror URI check in `inspectAptSources()`, expanded `areAptArgsSafe()` blocklist.
15. `native/tests/test_giri_m1_10.cpp` — added `FileOpsModelSecurityTest` and `UpdateClientSecurityTest`.
16. `system/bin/giri-update-helper` — symlink and non-regular-file guards on `LOG_DIR` / `LOG_FILE`.
17. `system/polkit/com.girios.store.policy` — `auth_admin_keep` → `auth_admin`.
18. `system/polkit/com.girios.updater.policy` — `auth_admin_keep` → `auth_admin` + `org.freedesktop.policykit.exec.allow_gui=false` on both actions.

*(Count correction: `18` tracked files modified in this final closure pass; `87` total tracked files modified relative to `702c6b4`, `10,240 insertions(+), 1,728 deletions(-)`.)*

### B. Added in This Final Closure Pass (`1` file)
- `M1_10_FINAL_CLOSURE_AND_M1_11_READINESS_REPORT.md` *(this report)*

*(Previously added in M1.10 prior passes and retained intact: `R2UpdateBackend.{hpp,cpp}`, `tools/giri-r2-publish.sh`, `GiriLocale.{hpp,cpp}`, `StoreModel.{hpp,cpp}`, `CalamaresConfigValidator.{hpp,cpp}`, `GiriBranding.{hpp,cpp}`, `giri-store-native/`, `giri-osk-native/`, `M1_10_COMPLETE_IMPLEMENTATION_AND_VALIDATION_REPORT.md`, `M1_10_CLOSURE_AND_M1_11_KICKOFF_REPORT.md`, `M1_9_COMPLETE_OS_INTEGRATION_REPORT.md`, Calamares branding/modules.)*

### C. Removed Files
- **None** (0 tracked files removed).

---

## 6. Flatpak Lifecycle Evidence (Stage 1)

Executed live inside Debian 12 VM (`GiriOS-M1.8-Closure-UEFI`, `kernel 6.1.0-59-amd64`, `flatpak 1.16.6-1~deb12u1`, `xdg-desktop-portal 1.16.0-2`, `xdg-desktop-portal-gtk 1.14.1-1`) as non-root user **`giritest` (`uid=1001`)**. Logs: `flatpak-install-lifecycle.log`, `xorg-shots-v2.log`, `xorg-shots-v3.log`.

| Step | Status | Evidence |
| :--- | :---: | :--- |
| 1. Flathub remote & URL config (`--user`) | **PASS** | `flathub  https://dl.flathub.org/repo/` (`flathub.flatpakrepo` GPG-verified) |
| 2. Metadata & runtime inspection | **PASS** | `org.gnome.Calculator` v`51.1` (`GPL-3.0-or-later`, `Download: 2.0 MB`, `Installed: 5.1 MB`, Runtime `org.gnome.Platform/x86_64/51`, Commit `00516a24...`) |
| 3. Giri Store UI metadata / `Flathub: Ready` badge | **PASS** | Verified live in `02a-store-discover.png` & `06-store-media-dark.png` |
| 4. Install via CLI `--user` *(Store UI click missed rail — see note)* | **PASS (CLI)** / **UNVERIFIED (UI click)** | Installed `org.gnome.Calculator` + GL `26.08`/`26.08-extra`, `codecs-extra`, `Locale`, `org.gnome.Platform/x86_64/51`; disk `5,364 MiB` → `7,024 MiB` (`+1,660 MiB`, `11,635 MiB` free) |
| 5. Exported `.desktop` & `.svg` icon files | **PASS** | `/home/giritest/.local/share/flatpak/exports/share/applications/org.gnome.Calculator.desktop` + `.../icons/hicolor/scalable/apps/org.gnome.Calculator.svg` |
| 6–7. Launch & non-root execution | **PASS** | Launched as `giritest` (`uid=1001`) inside `bwrap` (`PID 3227, 3269, 3272, 3273 gnome-calculato`); real GTK4 window captured in `03-flatpak-calculator-running.png` (`CALC_WID=4194309`, `GSK_RENDERER=cairo`); Launcher discovery check via `XDG_DATA_DIRS` verified; UI launch click from Store/Launcher not separately photographed |
| 8. Update detection & update run | **PASS (no update available)** | `flatpak --user remote-ls --updates` empty; `flatpak --user update org.gnome.Calculator` → `Nothing to do.` (honestly reported; no update fabricated) |
| 9. Uninstall & shared runtime retention | **PASS** | `flatpak --user uninstall -y --noninteractive org.gnome.Calculator` removed app & `.Locale` + `.desktop` symlink; retained `org.gnome.Platform`, `GL.default`, `codecs-extra`; `dpkg --audit` clean |
| 10. Failure & recovery test | **PASS** | `flatpak --user install -y --noninteractive flathub org.invalid.DoesNotExist` → `error: Nothing matches org.invalid.DoesNotExist in remote flathub` (`BAD_APP_RC=1`); installed state remained consistent (`CLEAN_REMOVED_OK`) |
| 11. Portal note observed in headless `Xorg :0` script | *Note* | `xdg-desktop-portal-gtk` warned `cannot open display:` & `Failed connect to PipeWire` inside bare `dbus-run-session` test harness (normal without PipeWire/systemd user env import); `Calculator` still launched and rendered cleanly |

---

## 7. Cloudflare Account / Profile Setup Status

- **Existing account discovered:** **`F:\giri-os-website\wrangler.toml`** contains:
  ```toml
  name = "giri-os-website"
  compatibility_date = "2024-11-01"
  pages_build_output_dir = "dist"
  ```
  This confirms an existing Cloudflare account already hosts `https://giri-os.pages.dev`. **No duplicate account was created**, and **no existing Pages/GitHub integration was touched or disconnected.**
- **Verified supported Cloudflare login methods:** Standard email/password plus SSO including **Sign in with GitHub** (verified email required), Google, and Apple.
- **Dashboard/account action status:** **`BLOCKED`** — awaiting owner-controlled manual sign-in and policy decision (§8, §13). No passwords, MFA codes, or API tokens were requested or received.

---

## 8. Account Eligibility and Owner-Action Blockers

- **Eligibility requirement (verified from Cloudflare Terms/Privacy Policy):** Cloudflare accounts and services are restricted to individuals **18 years of age or older**. If the owner is under 18, an eligible parent/guardian or authorized adult must hold/manage the account, personally complete login, accept terms, and control any billing decision.
- **Owner-only actions required before live R2 can proceed:**
  1. Sign in manually to the existing Cloudflare account owning `giri-os-website` (e.g., via Sign in with GitHub if linked, or original email).
  2. Confirm account holder eligibility (18+ or eligible parent/guardian).
  3. **Explicit billing-policy decision:** Cloudflare R2 requires attaching a valid payment method/credit card **even to activate the free tier** (metered pay-as-you-go; no hard spending cap). Because the current **Absolute Free-Tier-Only Policy** forbids entering a payment method to bypass activation, live R2 activation cannot proceed unless the owner explicitly approves a payment method with documented cost controls **or** selects a no-card-required alternative mirror (our `IUpdateStorageBackend` already supports drop-in replacement!).

---

## 9. R2 Bucket Configuration Status (Zero Credentials Exposed)

- **Status:** **`BLOCKED`** (not provisioned).
- No bucket created, no public bucket enabled, no account ID/keys recorded in repo or VM, no `.env` file exists (`DOT_ENV=False`), and no `.env.example` exists (`DOT_ENV_EXAMPLE=False`).
- Local `.env` exclusion verified: `.gitignore:17:.env` and `C:/Users/abhin/Desktop/giri-os/.git/info/exclude:10:.env.*` (`git check-ignore -v .env .env.local` verified).

---

## 10. R2 Authentication and Permission Validation

- **Live Cloudflare R2 credentialed auth:** **`BLOCKED`** (no bucket or local `0600` `.env`).
- **Offline / dry-run `.env` security validation:** **`PASS`** — `bash tools/giri-r2-publish.sh --env <0644 .env> --dry-run` exited **`RC=64`** with **`LEAK=0`** (no secret printed). `R2UpdateBackendTest.StrictEnvLoaderAndUsageCeilings` verified `0644` refusal, `0600` acceptance without secret echo, and symlink refusal (`Release` + `ASan/UBSan`).
- *Note:* `tools/giri-r2-publish.sh` was non-executable (`PermissionError` when invoked directly without `bash`); consider `chmod +x` / Git mode `100755` in M1.11.

---

## 11. Live Upload / Download Evidence

- **Live Cloudflare R2 upload/download/Range-206:** **`BLOCKED`** (not executed — never fabricated).
- **Local loopback HTTP + `curl` + `gpgv` E2E evidence:** **`PASS`** — re-verified in this pass (`updater-matrix-and-cc.log`): valid signature (`SCENARIO_7_VALID_SIG_RC=0`), invalid signature (`SCENARIO_8_BAD_SIG_RC=1`), tampered SHA-256 (`SCENARIO_10_TAMPER_REJECTED=True`), HTTP `Range: bytes=1000-` (`206`) resume (`SCENARIO_13_RANGE_206_RESUME_OK=True`), unreachable HTTPS endpoint (`OFFLINE_REJECTED_RC=7`). Earlier pass also verified full `R2UpdateBackend` loopback `7/7` E2E and `LocalDirectoryRepoBackend` swap.

---

## 12. Signature and Checksum Validation

- **C++20 Crypto vectors (`R2UpdateBackendTest`):** FIPS 180-4 SHA-256 (`"abc"`, `""`) & RFC 4231 HMAC-SHA256 Test Case 2 (`"Jefe"`) **`PASS`** (Release & ASan/UBSan).
- **Detached GPG verification (`gpgv`):** Valid Ed25519 signature accepted (`RC=0`), tampered `manifest.json` rejected (`RC=1`) **`PASS`**.
- **Tampered package deletion:** `LocalDirectoryRepoBackend` test confirmed tampered `.deb` rejected and deleted from output dir **`PASS`**.
- **Live Debian 12 APT GPG verification:** `giri-update-helper apply-safe` verified Debian-Security repository signatures and installed `ntfs-3g` & `libntfs-3g89` cleanly **`PASS`**.
- **Pending:** Dedicated production offline Giri OS APT/R2 release signing key provisioning remains **`BLOCKED`** (part of live R2 / M1.11 release infrastructure).

---

## 13. Free-Usage and Cost-Safety Assessment

| Dimension | Official Cloudflare R2 Free Allowance (R2 Standard) | Project Internal Hard Stop (`R2UpdateBackend`) | Hard Spending Cap? |
| :--- | :--- | :--- | :---: |
| Storage | `10 GB`-month | `8 GiB` | **NO** *(metered pay-as-you-go)* |
| Class A ops (writes/lists) | `1,000,000` / month | `800,000` / month | **NO** *(metered pay-as-you-go)* |
| Class B ops (reads) | `10,000,000` / month | `8,000,000` / month | **NO** *(metered pay-as-you-go)* |
| Egress | Zero egress fees | — | — |
| Activation requirement | **Valid payment method / credit card required** | Not attached | — |

- **Free-tier-only confirmation:** Zero paid plans, subscriptions, add-ons, or payment methods were added or authorized. Zero charges incurred. Because Cloudflare does not enforce a hard \$0 cap and requires a payment method to activate R2, **live R2 remains `BLOCKED`**.

---

## 14. Security Findings and Remediations

*(Note: Never claim zero vulnerabilities or absolute security.)*

### A. Remediated & Verified in This Pass
| ID | Severity | Component | Remediation | Verification |
| :--- | :---: | :--- | :--- | :--- |
| `GIRI-SEC-001` / `SEC-014` | **High** | `giri-lock` | Removed `GIRI_LOCKER_BIN` override; pinned `PATH`, mode `700` dir check, non-symlink `/usr/bin/i3lock` | `grep` empty; `GIRI_LOCKER_BIN=/bin/true /usr/bin/giri-lock --verify` → `GIRI_LOCK_BINARY=/usr/bin/i3lock` (`RC=0`) |
| `SEC-005` | **High** | `FileOpsModel.cpp` | `O_DIRECTORY\|O_NOFOLLOW`, `openat(O_CREAT\|O_EXCL\|O_NOFOLLOW\|O_CLOEXEC)`, `RENAME_NOREPLACE`, dangling-symlink & `..` checks, `0700`/`0600` Trash, root norm guard, **`emptyTrash()` fail-closed fix** | `FileOpsModelSecurityTest` **`PASS`** (Release & ASan/UBSan) |
| `SEC-004` / `SEC-025` | **High/Med** | `.github/workflows/*.yml` | `permissions: contents: read`, SHA-pinned `v4` actions (`11d5960...`, `ea165f8...`, `d3f86a1...`), removed `sudo -E`, removed hardcoded `PASS` | Static inspection; remote CI not dispatched (no push authorized) |
| `GIRI-SEC-005` / `SEC-026` | **Medium** | Polkit policies | `auth_admin_keep` → `auth_admin`; added `allow_gui=false` on both actions in `com.girios.updater.policy` | Deployed & verified via `grep` in `/usr/share/polkit-1/actions/` |
| `GIRI-SEC-004` / `SEC-008` | **Medium** | Live-build APT config | Switched repo APT mirrors to `https://`; `--security true` in `auto/config` | Source verified; *existing VM `/etc/apt/sources.list` remains HTTP until next ISO* |
| `GIRI-SEC-009` | **Medium** | `UpdateClient.cpp` | Exact mirror URI check + expanded `areAptArgsSafe()` blocklist | `UpdateClientSecurityTest` **`PASS`** (Release & ASan/UBSan) |
| `GIRI-SEC-010` | **Medium** | `giri-greeter-native` | `explicit_bzero()` in `secureWipe()` on Linux glibc `>= 2.25` | Compiled cleanly with `-Werror` (Release & ASan/UBSan) |
| `GIRI-SEC-013` / `SEC-016` | **Medium** | `StoreModel.cpp`, `ConfigStore.cpp` | Dropped `/tmp/giri-pkg-tx.lock` fallback; added `fchmod` check, `EINTR` loop, `fsync` | `cppcheck` clean; Release & ASan CTest **`PASS`** |
| `GIRI-SEC-006` | **Medium** | `giri-update-helper` | Symlink/non-regular-file refusal on `LOG_DIR`/`LOG_FILE` | `shellcheck` clean; `helper.log` `0600 root:root` |
| `SEC-013` | **Medium** | `giri-session` | `umask 077`, `chmod 0700 "$LOG_DIR"`, symlink refusal | `shellcheck` clean |
| `SEC-017` / `GIRI-SEC-019` | **Medium** | `CompilerWarnings.cmake` | `-Wl,-z,relro,-z,now`, `-Wl,-z,noexecstack` | Verified on 5 deployed binaries: `PIE=DYN RELRO=FULL NX=YES CANARY=count=2` |
| `SEC-009` | **Medium** | `giri-control-native` | Honest X11 non-isolation note for screen/input capture | Verified visually in `04-control-center-privacy-x11.png` (zero clipping) |

### B. Remaining Open Non-Closed Findings (Carried to M1.11)
- `emptyTrash()` minor TOCTOU window between `O_DIRECTORY|O_NOFOLLOW` check+close and `fs::directory_iterator` (upgrade to `fdopendir` + `unlinkat`).
- Existing VM `/etc/apt/sources.list` still HTTP (GPG verified; repo sources already HTTPS for next ISO).
- Legacy Python `control_center.py` hardcoded UFW claim (`SEC-010`) and `detector.py` `shell=True` (`SEC-015`).
- `giri-account-switcher` verified lock wait (`GIRI-SEC-012`) & legacy `/usr/bin/giri-update` symlink (`GIRI-SEC-014`).
- `ufw` / `apparmor` default install posture, full SBOM/CVE scan, reproducible ISO signing, and `tools/giri-r2-publish.sh` `+x` mode bit.
- `giri-update-helper` non-root Polkit interactive prompt cancellation & wrong-password GUI test inside live desktop (`UNVERIFIED` in interactive Polkit dialog; CLI non-root `RC=77` verified).

---

## 15. Build and Static-Analysis Results

| Check | Result | Details |
| :--- | :---: | :--- |
| Release Ninja `-Werror` (`GCC 12.2.0`) | **`PASS` (`119/119`)** | Rebuilt `giri-control-native` incrementally after final word-wrap fix |
| Release CTest | **`PASS` (`10/10`, `4.47s`)** | Includes new `FileOpsModelSecurityTest` & `UpdateClientSecurityTest` |
| ASan/UBSan Debug Ninja `-Werror` | **`PASS` (`119/119`)** | Final full build + incremental `giri-control-native` rebuild |
| ASan/UBSan Debug CTest | **`PASS` (`10/10`, `4.34s`)** | `ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1` |
| Offscreen `--verify` | **`PASS` (`15/15`)** | Plus `giri-control-native --verify` post-fix (`GIRI_CONTROL_NATIVE_OK sections=17`) & `giri-lock --verify` (`RC=0`) |
| `cppcheck --error-exitcode=1` | **`PASS` (`6/6`)** | `CalamaresConfigValidator`, `ConfigStore`, `FileOpsModel`, `R2UpdateBackend`, `StoreModel`, `UpdateClient` (`CPPCHECK_EXIT=0`) |
| `shellcheck -S warning` (LF) | **`PASS` (`5/5`)** | `giri-lock`, `giri-session`, `giri-pkg-helper`, `giri-update-helper`, `tools/giri-r2-publish.sh` (`SHELLCHECK_EXIT=0`) |
| ELF Hardening (`readelf`) | **`PASS` (`5/5`)** | `PIE=DYN RELRO=FULL NX=YES` + `__stack_chk_fail` (`count=2`) on Control Center, Store, Updater, Files, Greeter (`73` targets w/ `-fstack-protector-strong`) |
| `visudo -c` | **`PASS`** | `/etc/sudoers`, `10-installer`, `README` OK (zero `live`/`giri-live` files) |
| `dpkg --audit` | **`PASS`** | Empty output (clean post-Flatpak & post-security-upgrade) |
| Binary `iso-8859-1` Secret Scan | **`PASS` (`0` hits)** | **`76` files** scanned across `M1.10-Complete`, `M1.10-Closure`, `M1.10-Final` |

---

## 16. Updater 24-Scenario Validation Matrix

| # | Scenario | Status | Evidence / Honest Reason |
| ---: | :--- | :---: | :--- |
| 1 | No updates available | **PASS** | Post-upgrade `apt-get -s upgrade` → `0 upgraded, 0 newly installed, 0 to remove` |
| 2 | Security update available | **PASS** | Live `simulate` detected `ntfs-3g` & `libntfs-3g89` `1:2022.10.3-1+deb12u5` (`Debian-Security`) |
| 3 | Ordinary system bug-fix update available | **UNVERIFIED** | Only security updates pending on Debian 12 snapshot |
| 4 | Giri desktop component update available | **UNVERIFIED** | No live Giri OS APT repository (`repo.girios.org` / R2 blocked) |
| 5 | Driver/system component update available | **UNVERIFIED** | No driver package upgrade pending on VM |
| 6 | Multiple packages available | **PASS** | Both `ntfs-3g` + `libntfs-3g89` simulated & upgraded together (`rc=0`) |
| 7 | Signed metadata accepted | **PASS** | Loopback `gpgv` Ed25519 signature (`RC=0`) + real Debian-Security APT signature |
| 8 | Invalid metadata signature rejected | **PASS** | Loopback tampered `manifest.json` rejected by `gpgv` (`RC=1`) |
| 9 | Invalid package signature rejected | **UNVERIFIED** | Live APT invalid `.deb` sig test not injected; covered conceptually by `gpgv` + `areAptArgsSafe` |
| 10 | Corrupted download rejected | **PASS** | SHA-256 mismatch (`SCENARIO_10_TAMPER_REJECTED=True`) + `R2UpdateBackendTest` deletes tampered file |
| 11 | Network unavailable during check | **PASS** | Unreachable endpoint rejected (`OFFLINE_REJECTED_RC=7`) |
| 12 | Network interruption during download | **UNVERIFIED** | Mid-stream TCP drop not separately injected in this pass |
| 13 | Interrupted download resumed safely | **PASS** | Loopback HTTP `Range` `206` resume (`SCENARIO_13_RANGE_206_RESUME_OK=True`) |
| 14 | Insufficient disk space detected before install | **UNVERIFIED** | Live `/` had `11,638 MiB` free (threshold `2048 MiB`); low-space branch inspected in code, not artificially filled |
| 15 | APT/dpkg lock already held | **PASS** | Held `flock /run/lock/giri-update.lock` → `giri-update-helper simulate` rejected (`RC=75`) |
| 16 | Second updater instance attempts to run | **PASS** | Concurrent exclusive `flock` → `giri-update-helper refresh` rejected (`RC=75`) + `StoreUpdaterSharedLockTest` |
| 17 | Dependency conflict detected | **UNVERIFIED** | Not artificially broken on live VM |
| 18 | Held or unsupported package detected | **PASS (read)** / **UNVERIFIED (held pkg)** | `dpkg --get-selections` checked (`HELD_PKG_COUNT=0`) |
| 19 | User cancels before privileged execution | **UNVERIFIED** | UI `Cancel` hidden mid-`apply-safe`; pre-exec GUI cancel not re-clicked live |
| 20 | Authentication denied / non-root | **PASS (CLI)** / **UNVERIFIED (GUI Polkit)** | `su - giritest -c '/usr/bin/giri-update-helper apply-safe'` → `RC=77`; `evil`/`bogus` → `RC=64` |
| 21 | Package installation fails | **UNVERIFIED** | Destructive broken-postinst package not injected |
| 22 | Reboot required and handled safely | **PASS (unit)** / **UNVERIFIED (live kernel)** | `UpdateClientSecurityTest` verified `rootPrefix/var/run/reboot-required` detection |
| 23 | Minor/security in-place upgrade preserves user data | **PASS** | Live `apply-safe` (`ntfs-3g` + `libntfs-3g89` + initramfs) kept sentinel SHA-256 identical |
| 24 | Supported major in-place upgrade preserves data & apps | **UNVERIFIED** | Debian 12 → 13 major upgrade not implemented/executed; automatic OS rollback snapshots not implemented |

---

## 17. Minor and Major Upgrade Evidence

- **Minor/security in-place update (`PASS`):** `giri-update-helper apply-safe` upgraded `ntfs-3g` (`1:2022.10.3-1+deb12u4` → `u5`) and `libntfs-3g89` (`u4` → `u5`), ran `libc-bin`/`man-db`/`initramfs-tools` triggers cleanly, left `0` upgradable packages and clean `dpkg --audit`, logged `0600` audit trail in `/var/log/giri-update/helper.log`.
- **Major in-place OS upgrade (`UNVERIFIED`):** Not implemented or tested; UI honestly states automatic rollback snapshots are **not** available and does not claim Debian 12 → 13 support.

---

## 18. User-Data Preservation Evidence

- Created `/home/giritest/m110-userdata-sentinel.txt` (`giritest:giritest`) prior to `apply-safe`.
- Pre-upgrade SHA-256: `4bc41faaaef089cb2b53cf94331262a91c3ace7600ac16f8e9461ee582b20633`
- Post-upgrade SHA-256: `4bc41faaaef089cb2b53cf94331262a91c3ace7600ac16f8e9461ee582b20633` (**`PRESERVED=YES`**; sentinel removed during cleanup).

---

## 19. Installer and OOBE Evidence

- **Calamares configuration (`PASS` config / `BLOCKED` live ISO UI):** `CalamaresConfigValidator` `ok=true, errors=0, warnings=0` (from prior pass, unchanged); `disable-cancel-during-exec: true`, `efiBootloaderId: "giri"`, `defaultPartitionTableType: "gpt"`, `doAutologin: false`, live-user cleanup & `visudo -c` hardened. Live Calamares UI walkthrough requires a fresh ISO boot (`BLOCKED`).
- **Hello / Welcome / 12-step OOBE (`PASS` prior pass + `--verify`):** Re-verified all 15 binaries `--verify` (`PASS`, including `giri-hello-native`, `giri-welcome-native`, `giri-firstboot-native`).

---

## 20. BIOS and UEFI Results

- **Fresh BIOS ISO installation:** **`BLOCKED`** (not authorized; insufficient `F:` space).
- **Fresh UEFI ISO installation:** **`BLOCKED`** (not authorized; insufficient `F:` space).
- **Existing VM (`GiriOS-M1.8-Closure-UEFI`) boot verification (`PASS`):**
  - Fresh UEFI boot caught **`00-grub-menu.png`** confirming `/usr/share/grub/themes/giri/logo.png` (`9,374 B`) renders the official blue/cyan `"G"` mark (stale `428 B` 4-square tile eliminated!). *Minor visual polish noted:* horizontal aspect stretch on `"G"` mark and tall blue highlight bar covering two rows visually.
  - Fresh LightDM greeter **`01-greeter-fresh-boot.png`** confirmed circle-free rounded-square badge, official tagline, bottom-right Accessibility toggle, zero autologin.

---

## 21. Screenshots and Logs with Paths

### New Evidence Directory: `F:\GiriOS-M1.5-VM\Evidence\M1.10-Final\` *(all screenshots inspected via `read_file`)*

| File | Verified Content |
| :--- | :--- |
| `00-grub-menu.png` | Live UEFI GRUB menu showing `9,374 B` official `"G"` logo (minor aspect stretch & tall highlight noted) |
| `01-greeter-fresh-boot.png` | Live LightDM `giri-greeter-native` (circle-free badge, tagline, Accessibility toggle) |
| `02a-store-discover.png` | `giri-store-native` Discover home, `Giri-Elegance` dark border, **`Signed APT`**, **`Flathub: Ready`** |
| `03-flatpak-calculator-running.png` | Real Flathub **`org.gnome.Calculator` v`51.1`** (GTK4) running sandboxed as `giritest` (`uid=1001`) |
| `04-control-center-privacy-x11.png` | `Privacy & Security` after full-width word-wrap fix — clean X11 non-isolation note & APT audit, zero clipping |
| `05-updater-simple-dark.png` | Redesigned ordinary-user `Giri Update` (`"You're up to date"`, `Check for updates`, zero clutter) |
| `06-store-media-dark.png` | `giri-store-native` Media category (`VLC Media Player`, `Audacity`, `OBS Studio`, `Update All Flatpaks`) |
| Logs (11 files) | `asan-final-ctest.log`, `build-and-ctest.log`, `flatpak-install-lifecycle.log`, `flatpak-launch-uninstall-shots.log`, `rebuild-asan-static.log`, `release-deploy-audit.log`, `updater-matrix-and-cc.log`, `updater-real-apply.log`, `xorg-shots.log`, `xorg-shots-v2.log`, `xorg-shots-v3.log` |

*Prior evidence preserved untouched:* `F:\GiriOS-M1.5-VM\Evidence\M1.10-Complete\` and `F:\GiriOS-M1.5-VM\Evidence\M1.10-Closure\`. Binary secret scan across all `76` files: **`SECRET_SCAN_HITS=0`**.

---

## 22. Physical-Hardware Validation Status

**`UNVERIFIED`** — All runtime testing used VirtualBox (`vmsvga`, `2048 MB` RAM). Target physical hardware (**Intel Core i5-2400 / 8 GB DDR3 / Intel HD Graphics 2000**), plus Wi-Fi, Bluetooth, audio/mic, webcam, printers/scanners, NVIDIA advisory path, and Secure Boot remain untested on physical metal.

---

## 23. Accessibility and Language-Review Status

- **Accessibility (`PASS` core / `UNVERIFIED` full hardware):** All core accessibility configs, `giri-osk-native`, greeter bottom-right Accessibility toggle (never auto-opens before auth), high contrast, text scaling, reduced motion, and sticky/slow/bounce/mouse keys remain implemented and `--verify`-checked; screen-reader end-to-end voice testing on physical audio hardware remains `UNVERIFIED`.
- **23 Locales (`en-US` + 22 Eighth Schedule Indian languages):** All 23 pass `GiriLocaleTest` (`>95%` core strings, RTL verified on `ur-IN`, `ks-IN`, `sd-IN`). Native-speaker review status: `en-US` = `"source"`; **all 22 Indian languages = `"community-unreviewed"` (`UNVERIFIED` native-speaker quality)**.

---

## 24. Remaining Blockers and Risks

1. **Cloudflare R2 payment-method requirement (`BLOCKED`):** Cannot activate R2 under the Absolute Free-Tier-Only Policy without owner decision on attaching a card vs. using a no-card-required mirror.
2. **Insufficient `F:` storage (`5.56 GB` free) + missing ISO-build authorization (`BLOCKED`).**
3. **No clean BIOS/UEFI ISO install or live Calamares UI walkthrough yet (`BLOCKED`).**
4. **Major OS upgrade (Debian 12 → 13) & automatic rollback snapshots not implemented (`UNVERIFIED`).**
5. **Physical hardware acceptance unperformed (`UNVERIFIED`).**
6. **Native-speaker review pending for 22 Indian languages (`UNVERIFIED`).**
7. **Minor visual/code items for M1.11:** GRUB `"G"` logo aspect stretch + tall selection bar (`theme.txt`), `giri-r2-publish.sh` `+x` mode, `emptyTrash()` `fdopendir`/`unlinkat`, legacy Python `control_center.py` & `detector.py`, Store UI click test for `Installed` Flatpak tab, interactive GUI Polkit dialog test.

---

## 25. Storage Assessment (Stage 4)

Measured at end of session: **`F:` Total `60.00 GB` · Used `54.44 GB` · Free `5.56 GB`** *(down from `7.09 GB` due to Flatpak runtime + initramfs inside VM disk)*. (`C:` has `303.57 GB` free — **not used silently**.)

| Folder / Item | Measured Size |
| :--- | ---: |
| `F:\GiriOS-M1.5-VM\VMs` | `36,982.63 MB` *(pre-Flatpak measurement; grew ~`1.5 GB`)* |
| `F:\GiriOS-M1.5-VM\ISO` *(6 old ISOs: 1× `1299.19 MB` + 5× `1495.19 MB`)* | `8,822.39 MB` |
| `F:\GiriOS-M1.5-VM\Evidence` | `714.10 MB` *(pre-`M1.10-Final` ~`0.8 MB`)* |
| `F:\GiriOS-M1.5-VM\Temp` | `220.44 MB` *(cleaned of ephemeral keys/tarball/scripts)* |
| `F:\GiriOS-M1.5-VM\Installers` | `169.84 MB` |
| `F:\giri-os-m1-10` | `53.08 MB` |

| Requirement | Space Needed |
| :--- | ---: |
| Current `F:` free space | **`5.56 GB`** |
| Fresh ISO output | `~1.5 GB` |
| Local build/live-build workspace *(if built locally; ~0 on GH Actions)* | `~6–10 GB` |
| Clean BIOS + UEFI VMs & snapshots | `~10–16 GB` |
| Evidence & logs | `~0.5–1.0 GB` |
| Safety reserve | `~4.0 GB` |
| **Safe on `F:` right now?** | **NO (`5.56 GB` < `~16–32 GB` needed)** |

*Safe cleanup candidates (do NOT delete without explicit owner authorization):* 5 duplicate `1495.19 MB` old ISOs under `F:\GiriOS-M1.5-VM\ISO\` (`~7.3 GB` reclaimable, keeping latest verified baseline + `SHA256SUMS.txt`).

---

## 26. ISO Authorization Status (Stage 4 Hard STOP)

- **Status:** **`BLOCKED` — HARD STOP (NOT AUTHORIZED).**
- **Exact intended source:** `F:\giri-os-m1-10` (`feat/m1-10-complete-user-experience`, base `702c6b4`, `87` modified tracked files — commit required before GH Actions `build-iso.yml`).
- **Build command / output:** `scripts/build-iso.sh` or `.github/workflows/build-iso.yml` → `giri-os-0.1-genesis-v6-amd64.iso` (`~1.5 GB`).
- **Secrets in ISO:** Zero (`.env`, `.env.*`, SSH keys excluded; verified `SECRET_SCAN_HITS=0`).
- **Installer/bootloader readiness:** Configs valid (`CalamaresConfigValidator` `0` errors), repo APT sources HTTPS + `--security true`, GRUB `"G"` mark confirmed on VM (`theme.txt` aspect fix recommended first).
- **No ISO build was started.** Waiting for owner to (a) authorize cleanup or storage, (b) authorize committing/pushing if using GitHub Actions, and (c) explicitly authorize the ISO build and clean BIOS/UEFI VM validation plan.

---

## 27. M1.11 Readiness Assessment

- **Status:** **`INITIAL AUDIT ONLY`** *(separate worktree `F:\giri-os-m1-11` NOT created per §7.2 because M1.10 is `PARTIALLY COMPLETE`, not `CLOSED`).*
- Both read-only M1.11 initial audits (`GIRI-SEC-001`..`022` and `SEC-001`..`030`) remain preserved, and the majority of High/Medium code findings have now been fixed and verified in M1.10. Remaining M1.11 scope stays frozen at Security, Reliability & Production Readiness (no M1.12 created): SBOM/CVE/license audit, `ufw`/`apparmor`, remaining minor findings (`fdopendir`/`unlinkat`, legacy Python `control_center.py`/`detector.py`, `giri-r2-publish.sh` `+x`, GRUB `theme.txt`), signed release infrastructure, BIOS/UEFI ISO validation, physical Intel HD 2000 testing, and release docs.

---

## 28. Explicit Non-Action Confirmation

This session performed:
- **Git commit:** **NO** (`0` commits created; `0` staged)
- **Git push:** **NO**
- **Git merge / rebase / reset / clean / stash:** **NO**
- **Tag / GitHub release / deployment:** **NO**
- **ISO build:** **NO**
- **`F:\giri-os-m1-11` creation:** **NO**
- **Protected/sibling worktree modifications:** **NO**
- **Payment method / paid plan / billing upgrade:** **NO**
- **VM & host cleanup:** **`VMState="poweroff"`**, `RUNNING_VMS_COUNT=0`, `NATPF1_DEL_RC=0`, `SSH_SVC_ENABLED=disabled`, `SSH_SOCK_ENABLED=disabled`, `AUTH_KEYS_EXISTS=NO`, `VAR_TMP_M110_LEFT=0`, `vmkey`/`vmkey.pub`/`giri-m1-10-src.tar.gz`/temp scratch files deleted, `F:` free **`5.56 GB`**.

### Original M1.10 20-Item Reconciliation Summary

| # | Original M1.10 Requirement | Final Status | Basis |
| ---: | :--- | :---: | :--- |
| 1 | Preserve M1.9 81-entry baseline in isolated `F:\giri-os-m1-10` | **PASS** | M1.9 `dirty=81` untouched |
| 2 | Official Giri OS logo & tagline across boot/greeter/apps | **PASS (minor GRUB aspect note)** | `00-grub-menu.png` (`9,374 B` `"G"`), `01-greeter-fresh-boot.png`, all apps |
| 3 | Calamares installer configs & branding validated | **PASS (config)** / **BLOCKED (ISO)** | `CalamaresConfigValidator` `0` errors; ISO blocked |
| 4 | Hello onboarding (8 slides, official logo, multilingual, Skip) | **PASS** | `--verify` `15/15` + prior X11 shots |
| 5 | Welcome app (Light/Dark, official logo, clamped, launch) | **PASS** | `--verify` `15/15` + prior X11 shots |
| 6 | First Boot / OOBE (12 steps, A11y, RTL, Light QSS) | **PASS** | `--verify` `15/15` + prior X11 shots |
| 7 | English + 22 Eighth Schedule Indian languages (23 locales) | **UNVERIFIED (native review)** | All 23 implemented (`GiriLocaleTest PASS`); `"community-unreviewed"` |
| 8 | RTL layout mirroring (`ur-IN`, `ks-IN`, `sd-IN`) | **PASS** | `GiriLocaleTest` + prior X11 shots |
| 9 | Giri Store (APT + Flatpak/Flathub, lock, history, UI) | **PASS (core + CLI lifecycle)** | Live Flathub `org.gnome.Calculator` v`51.1` install/non-root launch/update-check/uninstall/bad-ID (`02a`, `03`, `06`) |
| 10 | Giri Updater (ordinary UI + Advanced + engine + R2 interface) | **PASS (minor/security)** / **BLOCKED (live R2)** / **UNVERIFIED (major)** | Live `ntfs-3g` security update + loopback GPG/Range-206 + `05-updater-simple-dark.png` |
| 11 | Strict Store vs Updater separation | **PASS** | Separate Polkit policies/helpers, shared lock |
| 12 | Control Center (17 sections, grouped, Light/Dark, zero clip) | **PASS** | `GIRI_CONTROL_NATIVE_OK sections=17` + `04-control-center-privacy-x11.png` |
| 13 | Giri Files (`FileOpsModel` hardened + Dock gap) | **PASS** | `FileOpsModelSecurityTest` (`emptyTrash` fix) Release & ASan `PASS` |
| 14 | Screen Sharing vs Screen Recording + honest X11 note | **PASS** | `04-control-center-privacy-x11.png` |
| 15 | Notifications App filter | **PASS** | Prior X11 shot + unchanged |
| 16 | Calendar `QLocale` formatting + `Today` | **PASS** | Prior X11 shot + unchanged |
| 17 | Debian 12 Bookworm package availability & live Flatpak | **PASS** | `flatpak 1.16.6` + portals + `ntfs-3g` security patch verified live |
| 18 | Release `-Werror` + ASan/UBSan Debug CTest + static analysis | **PASS** | Release `119/119` & `10/10`; ASan `119/119` & `10/10`; `cppcheck 6/6`; `shellcheck 5/5` |
| 19 | Security posture & Stage 3 remediation | **PASS (remediated)** | `giri-lock`, Polkit, RELRO/NX/Canary, `FileOpsModel`, `UpdateClient`, `visudo -c`, `0` secrets (`76` files) |
| 20 | VM/host cleanup & zero unauthorized Git/ISO/R2-billing actions | **PASS** | VM `poweroff`, SSH disabled, NAT deleted, keys cleaned, 0 commits/ISOs/billing |

---

*Giri OS 0.1 Genesis — "A new way to experience computing."*


---
---

# ADDENDUM (2026-12-29) — M1.10 Remaining Gates Resolution, Final Acceptance & M1.11 Readiness

**Execution Timestamp:** 2026-12-29 (IST)  
**Historical Preservation Notice:** All 28 original sections above remain untouched as the prior evidence baseline. This dated addendum records the newly executed Stages A–J audit, fixes, live Debian 12 GUI tests, no-card hosting research, SHA-256 ISO inventory, and updated reconciliation.

---

## Addendum 1. Executive Summary

This pass closed **every remaining safe, software-only M1.10 gap** without crossing any billing, age, storage-deletion, ISO-build, Git-mutation, or M1.11 boundary:

- **Stage B (Cloudflare R2 & No-Card Alternatives):** **`NO-CARD ALTERNATIVE RECOMMENDED — OWNER DECISION REQUIRED`** (`R2` remains **`BLOCKED — PAYMENT METHOD REQUIRED`**). Official docs confirm **GitHub Releases** requires no payment method, allows **13+** accounts (compatible with an under-18 founder), supports **up to 2 GiB per asset**, unlimited cumulative release size, unlimited documented CDN bandwidth (subject to AUP), and HTTP `Range` `206` resume — while **GitHub Pages** or **Cloudflare Pages** (free tier, 25 MiB per file, unlimited static bandwidth) can serve the tiny signed APT metadata tree (`Release`, `InRelease`, `Packages.gz`, `manifest.json.asc`). Note AUP prohibits abusing GitHub as an unrelated generic CDN; signed metadata remains the sole trust authority.
- **Stage C (`F:` Storage Audit — Read-Only):** **Critical correction to prior assumption:** All **6 ISOs** under `F:\GiriOS-M1.5-VM\ISO\` have **different SHA-256 hashes** — they are **not** byte-identical duplicates. Zero files were deleted. Meanwhile, 8 VMs occupy `~38.5 GB` (`F:` has **`5.55 GB` free** / `60.00 GB`; `C:` has **`303.34 GB` free**).
- **Stage D 6.1 (Giri Store `Installed` Tab Live X11):** **Completed and verified** (`01-store-installed-dark.png`, `02-store-installed-detail-dark.png`, `03-store-installed-detail-light.png`, `03b-store-updates-tab-light.png`, `03c-store-history-tab-light.png`, `03d-store-installed-after-uninstall.png`). Enhanced `makeAppCard()` with version + accessible name + `Qt::StrongFocus`. Verified live refresh from `2 installed app(s) detected.` (`Calculator Flathub • v51.1` + `Git Debian APT`) → `1 installed app(s) detected.` (`Git`) after uninstalling `Calculator`.
- **Stage D 6.2 (Interactive GUI Polkit Dialog):** **Completed and verified** inside a genuine `logind` active session (`uid=1001`, `xdg_sid=13`, `State=active`) running `polkit-gnome-authentication-agent-1`. Captured real `Authenticate` dialog (`04-polkit-gui-auth-dialog.png`), verified `Escape` Cancel → `PKEXEC_CANCEL_RC=126` (`Request dismissed`), verified dummy wrong password → **`Authentication Failure`** (`05-polkit-gui-wrong-auth.png`) → `RC=126`, `helper.log` stayed at **`4` lines**, **`LEAK_IN_HELPER_LOG=0`**.
- **Stage D 6.3 (Major Upgrade & Rollback Assessment):** Confirmed from source (`UpdateClient.cpp:462-492`, `giri-update-native/src/main.cpp:475-501`) that **Debian 12 (`bookworm`) → Debian 13 (`trixie`) execution is NOT implemented** (readiness planner only) and **automatic OS rollback snapshots are NOT implemented** (explicitly disclosed in the UI). Neither was fabricated.
- **Stage E (Permanent GRUB Source Fixes & Live Visual Proof):** Found and permanently fixed **3 root causes** in Git: (1) replaced stale **`428 B` `440×90`** four-square `boot/grub/logo.png` (which `scripts/build-iso.sh:187` copied into every ISO!) with the official **`9,374 B` `128×128`** `"G"` mark; (2) fixed `boot/grub/theme.txt` logo box from `440×90` → centered **`96×96`** (`1:1`); (3) regenerated thin nine-slice `select_box_*`/`menu_box_*` PNGs (`2px` n/s, `4px` w/e instead of `32×32` slabs that created `108px` highlights) and updated `generate_theme_assets.py`. Verified visually on real UEFI boot in **`00-grub-menu-after-fix.png`**.

---

## Addendum 2. Initial M1.10 State

- Prior report verdict: `PARTIALLY COMPLETE` / `OPEN`; M1.11: `INITIAL AUDIT ONLY`.
- `F:\giri-os-m1-10` (`feat/m1-10-complete-user-experience`, base `702c6b4e9cfbeba6b76ec0e79eaf5e27d203a8a0`): `dirty=122`, `0` staged.
- `F:` free space: `5.56 GB` (`54.44 GB` used / `60.00 GB` total).

---

## Addendum 3. Repository and Branch

- Root: `F:\giri-os-m1-10`
- Branch: `feat/m1-10-complete-user-experience`
- Base `HEAD`: `702c6b4e9cfbeba6b76ec0e79eaf5e27d203a8a0`
- Upstream: *(none — local branch)*
- Staged: `0`

---

## Addendum 4. Worktree Integrity (9 Worktrees Verified Read-Only)

| Worktree | Branch | HEAD | Final Dirty Count | Status |
| :--- | :--- | :--- | :---: | :--- |
| `F:/giri-os-m1-10` *(active)* | `feat/m1-10-complete-user-experience` | `702c6b4` | `143` | Active (`+21` GRUB assets/theme/Store/report) |
| `C:/Users/abhin/Desktop/giri-os` | `feature/genesis-stabilization` | `1f9675c` | `196` | **Untouched** |
| `F:/giri-os-m1-9` | `feat/m1-9-desktop-completion` | `702c6b4` | `81` | **Untouched** |
| `C:/Users/abhin/AppData/Local/Temp/giri-os-ci-m1-2-validation` | `ci/m1-2-native-recovery-validation` | `5e5852a` | `209` | **Untouched** |
| `C:/Users/abhin/AppData/Local/Temp/giri-os-p2-rec-1796793860` | *(detached)* | `ac5d5b3` | `203` | **Untouched** |
| `C:/Users/abhin/AppData/Local/Temp/giri-os-wallpapers` | `feature/official-wallpaper-collection` | `1f9675c` | `203` | **Untouched** |
| `F:/giri-os-m1-2-ii` | `feat/m1-2-ii-desktop-completion` | `77028f3` | `1` | **Untouched** |
| `F:/giri-os-m1-2-ii-polish` | `feat/m1-7-multi-user-rc` | `d5cf716` | `1` | **Untouched** |
| `F:/giri-os-m1-8` | `feat/m1-8-release-closure` | `702c6b4` | `0` | **Untouched** |

`M1_11_EXISTS=False` · `DOT_ENV=False` · `DOT_ENV_EXAMPLE=False` · `STAGED=0`

---

## Addendum 5. Stage A — Existing Evidence Reconciliation (`Evidence/M1.10-Final`)

All 7 PNGs (`00-grub-menu.png`, `01-greeter-fresh-boot.png`, `02a-store-discover.png`, `03-flatpak-calculator-running.png`, `04-control-center-privacy-x11.png`, `05-updater-simple-dark.png`, `06-store-media-dark.png`) and all 11 logs verified present on disk with non-zero sizes matching every claim in the original 28-section report.

| Requirement | Prior Status | Evidence Inspected | Remaining Action Before Addendum |
| :--- | :--- | :--- | :--- |
| Native Release + ASan `-Werror` & CTest (`10/10`) | `PASS` | `release-deploy-audit.log`, `asan-final-ctest.log` | Re-run targeted `giri-store-native` build only after card edit |
| `cppcheck` (`6/6`), `shellcheck` (`5/5`), ELF hardening | `PASS` | `release-deploy-audit.log`, `xorg-shots-v2.log` | Reuse valid evidence (core libs unchanged) |
| Real Flatpak CLI lifecycle (`org.gnome.Calculator` 51.1) | `PASS` | `flatpak-install-lifecycle.log`, `03-flatpak-calculator-running.png` | Complete Store GUI `Installed` tab click-through |
| Real `ntfs-3g` security update + user-data hash | `PASS` | `updater-real-apply.log` | Assess major upgrade & rollback architecture |
| Interactive GUI Polkit dialog | `UNVERIFIED` | *(absent)* | Execute in active `logind` session |
| GRUB `"G"` mark & selection bar | `PASS (minor distortion)` | `00-grub-menu.png` | Fix `boot/grub/logo.png`, `theme.txt`, nine-slice PNGs |
| Cloudflare R2 live publishing | `BLOCKED` | `wrangler.toml`, official docs | Investigate no-card alternatives |
| `F:` storage & ISO build | `BLOCKED` | `Get-PSDrive`, ISO dir | Hash ISOs & document safe cleanup plan |

---

## Addendum 6. Cloudflare R2 Investigation

- Existing Cloudflare Pages account hosts `giri-os-website` (`https://giri-os.pages.dev`, `F:\giri-os-website\wrangler.toml`).
- Cloudflare supports Sign in with GitHub (verified email).
- **Eligibility blocker:** Cloudflare terms restrict accounts to **18+ years old**; the project owner is under 18, so any Cloudflare account ownership/billing action requires an eligible parent/guardian or authorized adult.
- **Billing blocker:** Cloudflare R2 requires a **valid payment method/credit card even to activate R2 Standard's free allowance** (`10 GB`-month, `1M` Class A, `10M` Class B, metered with **no hard spending cap**).

---

## Addendum 7. Free-Tier-Only Assessment

- Zero payment methods added; zero paid plans activated; zero billing commitments made.
- Under the strict free-tier-only rule, **Cloudflare R2 CANNOT be used without a payment method** and does **NOT** guarantee zero charges via a hard cap.
- Existing `.env`-only policy preserved intact (`no .gitignore changes`, `no .env.example`, `.git/info/exclude` excludes `.env.*`, `0600`, symlink refusal, zero secrets logged/committed/in ISO).

---

## Addendum 8. No-Card Alternatives Comparison (Stage B)

| Criterion | Cloudflare R2 | GitHub Releases (+ GH Pages metadata) | GitLab.com Free | Codeberg | SourceForge |
| :--- | :--- | :--- | :--- | :--- | :--- |
| Payment method required | **YES (card required)** | **NO** | **NO** | **NO** | **NO** |
| Minimum age / no-card eligibility | **18+** (parent/guardian needed) | **13+** (verified ToS) | **13+** (verified Privacy) | No hard numeric clause (EU/GDPR consent) | **18+** for certain interactive/vendor terms |
| Free storage | 10 GB-mo (metered) | **No cumulative release cap** (`1,000` assets/release) | `10 GB` total namespace | `750 MiB` Git + `1.5 GiB` LFS/Releases/Packages | Target `<= 5 GB` (up to `20–30 GB` active OSS) |
| Download / egress limits | Zero egress fee (ops metered) | **No documented bandwidth cap** (CDN; AUP applies) | Namespace/fair-use limits | No hard cap (resource-abuse monitored) | Effectively unmetered for OSS downloads |
| Artifact size limit | Very large (object storage) | **`< 2 GiB` per asset** (fits ~1.5 GB ISO & `.deb`s!) | `100 MiB` web/Git; `5 GiB` LFS | Shares `1.5 GiB` quota | `1 GB` web; larger via FTP/SCP/rsync (~`5 GB`) |
| Distribution suitability | High (native S3/HTTPS) | **High for ISOs & `.deb` pool**; pair w/ GH/CF Pages for static APT tree | Medium (`10 GB` cap tight) | **Low** (`1.5 GiB` too small for ISOs) | High for OSS ISOs (ads on web pages) |
| Signature compatibility | Full (detached GPG) | Full (detached GPG / `InRelease`) | Full | Full | Full |
| Automation | `aws-cli` / S3 API | Native `gh release` / GitHub Actions | CI/CD (`400 min/mo`) | Forgejo Actions | rsync / SCP / SFTP |
| Long-term sustainability | Good if funded later | Strong for open-source releases | Good (watch `10 GB`) | Community non-profit | Long history, ad-supported pages |
| Risks | Uncapped metered overages; 18+; card | AUP forbids unrelated generic CDN abuse; `302` redirect handling | `10 GB` cap; 5-user private limit | Too small for OS ISOs | Web page ads; 18+ supplemental terms |

**Cloudflare Pages note:** Free plan allows `25 MiB` max per static file, `20,000` files, **unlimited bandwidth/requests** — ideal for small signed APT metadata (`Release`, `InRelease`, `Packages.gz`, `manifest.json.asc`), NOT for ISOs or large `.deb`s.

**Recommended No-Card Architecture (Owner Decision Required):** Keep `IUpdateStorageBackend` replaceable; host **signed static APT/manifest metadata** on GitHub Pages (or existing Cloudflare Pages) and **`.deb` / ISO release assets (`< 2 GiB`)** on **GitHub Releases** (using redirect-aware HTTPS + `Range` `206` resume + detached `gpgv` verification — storage is never a trust authority). For heavy public OS mirror growth later, **SourceForge** is an additional OSS mirror option (reviewing age terms with a parent/guardian).

**Official Stage B Decision:** **`NO-CARD ALTERNATIVE RECOMMENDED — OWNER DECISION REQUIRED`** *(with Cloudflare R2 strictly **`R2 BLOCKED — PAYMENT METHOD REQUIRED`**)*.

---

## Addendum 9. Owner Decisions Required

1. **Artifact Hosting:** Approve migrating the active publishing target to **no-card GitHub Releases (+ Pages static metadata)** under `IUpdateStorageBackend`, **or** involve an eligible parent/guardian for Cloudflare R2 / SourceForge.
2. **Storage Free-Up:** Authorize archiving/deleting selected superseded **distinct** historical ISOs or superseded M1.6/M1.8 VMs (or authorizing archival move to `C:\`, which has `303.34 GB` free).
3. **ISO Build & BIOS/UEFI Testing:** Separate explicit authorization after storage is cleared.
4. **Git Operations:** Separate explicit authorization before any commit/push.
5. **External Reviews:** Physical Intel HD 2000 hardware testing and native-speaker review of 22 Indian languages.

---

## Addendum 10. `F:` Storage Assessment (Stage C — Read-Only)

- **`C:`:** Total `405.18 GB` · Used `101.58 GB` · **Free `303.34 GB`**
- **`F:`:** Total `60.00 GB` · Used `54.45 GB` · **Free `5.55 GB`**

| Top-Level Path on `F:` | Size (MB) | Modified | Notes |
| :--- | ---: | :--- | :--- |
| `F:\GiriOS-M1.5-VM` | `48,406.74` | `2026-12-26` | VMs (`~38.5 GB`), ISOs (`8.82 GB`), Evidence, Installers, Temp |
| `F:\all system app` | `5,873.48` | `2026-11-27` | Unrelated user/app archive — **DO NOT TOUCH** |
| `F:\giri-os-m1-2-ii-polish-tmp` | `491.28` | `2026-12-22` | Old polish temp dir |
| `F:\giri-os` | `343.22` | `2026-11-27` | Primary repo `.git` object store — **PROTECTED** |
| `F:\giri-os-website` | `160.31` | `2026-11-27` | Website project — **PROTECTED** |
| Worktrees (`m1-10`, `m1-9`, `m1-8`, `m1-2-ii`, `m1-2-ii-polish`) | `~263.17` | `2026-12` | Active/sibling worktrees — **PROTECTED** |
| `F:\GiriOS-M1.4-M1.5-Evidence` | `49.10` | `2026-12-25` | Historical evidence |
| `F:\giri-os-m1-2-ii-tmp` | `10.33` | `2026-12-20` | Old tmp dir |
| `F:\giri-browser` | `3.67` | `2026-12-25` | Separate project — **DO NOT TOUCH** |

### Exact ISO SHA-256 Audit (Correction: ZERO Byte-Identical Duplicates!)

| Full Path | Size (MB) | Modified | SHA-256 | Duplicate? |
| :--- | ---: | :--- | :--- | :---: |
| `F:\GiriOS-M1.5-VM\ISO\giri-os-0.1-genesis-v6-amd64.iso` | `1,299.19` | `2026-12-25 10:50` | `D41C611307D99EE6D2A8231ABF8F0C28F068D579CED1AF18AF77E68F3556229E` | **NO** (M1.5 baseline) |
| `F:\GiriOS-M1.5-VM\ISO\run-51832950681\giri-os-0.1-genesis-v6-amd64.iso` | `1,495.19` | `2026-12-26 01:05` | `92F0F9C71BA64CBFCE364C23433928FDA00987620AF3C8FFEA259A39E96E31E1` | **NO** (CI run) |
| `F:\GiriOS-M1.5-VM\ISO\run-51842460048\Giri-OS-0.1-Genesis-AMD64\giri-os-0.1-genesis-v6-amd64.iso` | `1,495.19` | `2026-12-26 08:03` | `C69D494294101DF217A08471BBE5FB081295633C662E7C1F073AD440E0656D44` | **NO** (CI run) |
| `F:\GiriOS-M1.5-VM\ISO\M1.8\giri-os-0.1-genesis-v6-amd64.iso` | `1,495.19` | `2026-12-26 16:54` | `AC1F8061DDB6270B969E7623CAE6F9B8992B91CBB1243B8AC4218BD3FFA86839` | **NO** (M1.8 build) |
| `F:\GiriOS-M1.5-VM\ISO\M1.8-Closure\giri-os-0.1-genesis-v6-amd64.iso` | `1,495.19` | `2026-12-26 20:37` | `51E034A84D0A3435D3B5EA5014DBEA011DEBB0B69BAA01F597D30EA732DA5BCF` | **NO** (Closure v1) |
| `F:\GiriOS-M1.5-VM\ISO\M1.8-Closure-v2\giri-os-0.1-genesis-v6-amd64.iso` | `1,495.19` | `2026-12-26 22:19` | `DFF12CC2BACAFB4682217E26B871753751490A22F8CE85D4178E877B4AF72072` | **NO** (Latest Closure v2) |

---

## Addendum 11. Safe Cleanup Candidates (Proposed Only — NOTHING Deleted)

| Candidate | Size | Referenced by Active VM? | Recovery Impact | Safe? |
| :--- | ---: | :--- | :--- | :--- |
| 5 superseded historical ISOs (keeping `M1.8-Closure-v2`) | `~7.1 GB` | Check ISO attach before removal | Lose older M1.5/M1.8 ISO images | Move to `C:\` archive recommended over deletion |
| `GiriOS-M1.6-BIOS-RC` (+ snapshot) | `9,351 MB` | No (old M1.6 VM) | Lose M1.6 BIOS state | Move to `C:\` or delete with approval |
| `GiriOS-M1.6-UEFI-RC` | `5,151 MB` | No (old M1.6 VM) | Lose M1.6 UEFI state | Move to `C:\` or delete with approval |
| `GiriOS-M1.8-BIOS-RC` / `M1.8-UEFI-RC` | `10,116 MB` | No (pre-Closure M1.8) | Lose pre-Closure M1.8 VMs | Move to `C:\` or delete with approval |
| `GiriOS-M1.8-Closure-BIOS` | `5,053 MB` | No (superseded by fresh ISO BIOS test) | Lose M1.8 BIOS closure VM | Move to `C:\` or delete with approval |
| `F:\giri-os-m1-2-ii-polish-tmp` | `491 MB` | No | Historical tmp | Review before removing |

- **Recommended target free space on `F:` before ISO build + clean BIOS/UEFI VMs:** **`>= 25–35 GB` free** (ISO `1.5 GB` + local build `6–10 GB` if local + BIOS/UEFI VMs `12–16 GB` + snapshots/logs/evidence `2–4 GB` + reserve `4–6 GB`).

---

## Addendum 12. Giri Store — `Installed` Tab Live X11 Testing (Stage D 6.1)

- Source enhancement in `native/cpp/giri-store-native/src/main.cpp`: cards now show version (`Flathub  •  v51.1`), set `setAccessibleName()`, and set `Qt::StrongFocus`. Rebuilt (`40/40`, `-Werror`), deployed, `--verify` passed (`GIRI_STORE_NATIVE_OK featured=15 sources=apt+flatpak single_instance=1`).
- Live X11 tests as `giritest` (`uid=1001`, `logind` active session, `org.gnome.Platform/x86_64/51` reused):
  - **`01-store-installed-dark.png`:** `Installed` tab displays `2 installed app(s) detected.` — `Calculator` (`Flathub • v51.1`) and `Git` (`Debian APT`).
  - **`02-store-installed-detail-dark.png`:** Clicking `Calculator` card opens detail view showing `App ID: org.gnome.Calculator • Version: 51.1 • License: See Flathub • Status: Installed`, real `Sandbox Permissions` (`shared=network;ipc; sockets=wayland;fallback-x11; devices=dri;`), compact `Open`/`Update`/`Uninstall` buttons, and collapsed `Show Technical Details & Log`.
  - **`03-store-installed-detail-light.png`:** Light mode toggle verified cleanly with crisp contrast and badges (`Signed APT`, `Flathub: Ready`).
  - **`03b-store-updates-tab-light.png`:** Honest empty state (`"No Flatpak app updates pending. System & Debian updates are in Giri Update."`).
  - **`03c-store-history-tab-light.png`:** Honest empty state (`"No app install or removal history yet."`).
  - **`03d-store-installed-after-uninstall.png`:** Live refresh after uninstalling `org.gnome.Calculator` → **`1 installed app(s) detected.`** (`Git` only); shared `org.gnome.Platform` runtime preserved.
- *Minor visual polish noted:* `"Update All Flatpaks"` button remains visible on `Updates`/`History` tabs; card launch click from UI and Store-driven GUI uninstall button click were not executed inside this pass (CLI uninstall + UI refresh verified).

---

## Addendum 13. Interactive GUI Polkit Testing (Stage D 6.2)

- Agent verified: `/usr/lib/policykit-1-gnome/polkit-gnome-authentication-agent-1` (`policykit-1-gnome 0.105-8`, autostarted via `/etc/xdg/autostart/polkit-gnome-authentication-agent-1.desktop`).
- Earlier `su - giritest` test rightly failed closed (`User of caller and user of subject differs`, `RC=127`). Re-running inside a **genuine `logind` active session** (`systemd-run -p User=giritest -p PAMName=login`, `uid=1001`, `xdg_sid=13`, `State=active`):
  - **`04-polkit-gui-auth-dialog.png`:** Real GTK `Authenticate` dialog rendered (`"Authentication is needed to run '/usr/bin/giri-update-helper' as the super user"`, masked password field, `Cancel`, `Authenticate`, expandable `Details`).
  - **Cancellation (`Escape`):** `PKEXEC_CANCEL_RC=126` (`Error executing command as another user: Request dismissed`).
  - **Wrong credential (`invalid-test-pw` dummy string):** **`05-polkit-gui-wrong-auth.png`** displayed **`Authentication Failure`**, cleared input, `PKEXEC_WRONG_RC=126`.
  - **Non-execution & zero-leak proof:** `HELPER_LINES_BEFORE=4 HELPER_LINES_AFTER=4`, **`LEAK_IN_HELPER_LOG=0`**, and `SECRET_SCAN_HITS=0` across all 89 evidence files.
- *Honest limitation:* Valid-password GUI Polkit approval was not exercised automatically because the test user password is never stored, typed in chat, or injected into logs; `polkit-gnome` uses GTK theme matching Openbox dark border (`Giri-Elegance`). Light-theme Polkit dialog and Store/Control Center GUI prompts remain `UNVERIFIED`.

---

## Addendum 14. Major-Upgrade Support Assessment (Stage D 6.3)

- **Codebase Reality Check:**
  - `UpdateClient::evaluateMajorUpgradeReadiness()` (`native/cpp/giri-shell-core/src/UpdateClient.cpp:462-492`) **only evaluates readiness** (valid codename, blocks downgrades to `bullseye`/`buster`/`stretch`, requires lock held, `>= 8192 MiB` free, and user backup confirmation checkbox).
  - `giri-update-helper` strictly allows only `refresh | simulate | apply-safe` (`apt-get upgrade`, NOT `dist-upgrade` / `full-upgrade` / `sources.list` migration).
- **Verdict:** **Debian 12 (`bookworm`) → Debian 13 (`trixie`) major in-place upgrade execution is `NOT IMPLEMENTED`.** Do not advertise it as supported.

---

## Addendum 15. Rollback Capability Assessment (Stage D 6.3)

- `giri-update-native/src/main.cpp:478` explicitly discloses: **`"Automatic OS rollback snapshots are NOT integrated in Giri OS 0.1 Genesis."`**
- No Timeshift, Snapper/Btrfs subvolume rollback, OSTree, or GRUB snapshot boot menu integration exists in the repo. VirtualBox VM snapshots are **not** an OS rollback feature.
- **Recommended architecture (if prioritized in M1.10/M1.11):** Optional `btrfs` + `snapper` (or `ext4`-compatible `timeshift` rsync snapshots) explicitly excluding `/home` from destructive system rollback so personal data is preserved, plus GRUB snapshot menu entries (`grub-btrfs`) — requires fresh disk/installer layout and BIOS/UEFI recovery testing before claiming support.
- **Verdict:** **`NOT IMPLEMENTED`** (honestly disclosed; unresolved gate if mandatory for release).

---

## Addendum 16. GRUB Visual Polish (Stage E)

- **3 permanent repository fixes in `F:\giri-os-m1-10`:**
  1. Replaced stale `428 B` `440×90` four-square `boot/grub/logo.png` with official **`9,374 B` `128×128`** `boot/grub/themes/giri/logo.png` (fixing `scripts/build-iso.sh:187` permanently!).
  2. Updated `boot/grub/theme.txt` logo box from `440×90` → centered **`width = 96, height = 96, left = 50%-48, top = 10%`** (`1:1` ratio); `item_height = 42`, `item_spacing = 6`.
  3. Regenerated `select_box_{c,n,s,w,e,nw,ne,sw,se}.png` (`4×2` corners/`n`/`s`, `4×4` `w`/`e`/`c` → `2 + 42 + 2 = 46px` single-row highlight instead of `108px` slab!) and `menu_box_*.png` (`2px` frame), and updated `boot/grub/generate_theme_assets.py` so regenerating never restores the stale 2×2 logo or 32×32 tiles.
- **Live UEFI verification:** Deployed to `/usr/share/grub/themes/giri/` and reboot-verified in **`00-grub-menu-after-fix.png`** — exact centered `1:1` blue/cyan `"G"` mark and crisp single-row blue selection bar on `"Giri OS GNU/Linux"`. BIOS visual check awaits the authorized ISO build.

---

## Addendum 17. BIOS / UEFI Preparation Plan (Stage F — Preparation Only, NO ISO Build)

- **ISO Build Status:** **`BLOCKED — HARD STOP`** (not authorized; `F:` has only `5.55 GB` free).
- **Exact proposed build output:** `giri-os-0.1-genesis-v6-amd64.iso` (`~1.5 GB`) from `F:\giri-os-m1-10` (requires owner commit/push if using GitHub Actions `build-iso.yml`, or local Linux live-build workspace `6–10 GB`).
- **Pre-build checklist ready:** `CalamaresConfigValidator` `0` errors; `boot/grub/` logo + `theme.txt` + nine-slice PNGs fixed; repo APT sources HTTPS + `--security true`; `giri-lock`, Polkit, `FileOpsModel`, `UpdateClient`, and `giri-store-native` hardened; zero `.env`/SSH keys/secrets.
- **BIOS & UEFI VM plan (post-authorization):** Create fresh disposable BIOS VM (`~8 GB` dynamic) and UEFI VM (`~8 GB` dynamic), verify boot/GRUB/Calamares UI screenshots/account creation/ESP `giri` entry/first boot/login/desktop/`dpkg --audit`/no live sudoers/no dev secrets/cold-reboot persistence.

---

## Addendum 18. Calamares Walkthrough Status

- **Config:** **`PASS`** (`CalamaresConfigValidator` `ok=true, errors=0, warnings=0`).
- **Live GUI walkthrough screenshots (Welcome, Language, Keyboard, Timezone, Partition, Users, Summary, Progress, Finish):** **`BLOCKED`** (requires fresh ISO build + authorization).

---

## Addendum 19. Physical Hardware Compatibility Matrix (Stage G)

| Component | Target ID / Example | Driver | Status | Environment Tested | Evidence / Reason |
| :--- | :--- | :--- | :---: | :--- | :--- |
| Intel HD Graphics 2000 | `8086:0102` (Sandy Bridge) | `i915` / Mesa legacy | **UNVERIFIED (physical)** | Not tested on metal | VM uses VirtualBox `vmsvga` only |
| Modern Intel graphics | `8086:*` | `i915` / `xe` | **UNVERIFIED (physical)** | Not tested | No physical hardware |
| AMD graphics | `1002:*` | `amdgpu` | **UNVERIFIED (physical)** | Not tested | No physical hardware |
| NVIDIA graphics | `10de:*` | `nouveau` / advisory `nvidia-driver` | **UNVERIFIED (physical)** | Logic unit-tested only | `HardwareCompatAdvisorTest PASS` |
| Secure Boot | UEFI DB/MOK | Signed shim/GRUB | **UNVERIFIED** | VM UEFI Secure Boot disabled | Unsigned custom ISO |
| Wi-Fi / Bluetooth | Various USB/PCIe | Linux firmware | **UNVERIFIED (physical)** | Not tested | VM uses wired NAT |
| Audio / Microphone | HDA / USB | PipeWire / PulseAudio | **UNVERIFIED (physical)** | Not tested | No physical audio hardware |
| Webcam | UVC USB | `uvcvideo` | **UNVERIFIED (physical)** | Not tested | No webcam attached |
| Printer / Scanner | CUPS / SANE | `cups` / `sane` | **UNVERIFIED (physical)** | Not tested | No hardware attached |
| External storage / USB | USB mass storage | `usb-storage` / `ntfs-3g` | **UNVERIFIED (physical)** | `ntfs-3g` package patched | No physical USB drive test |

---

## Addendum 20. Indian-Language Validation Matrix (Stage H — 23 Locales)

- All 23 locales (`en-US` + all 22 Eighth Schedule Indian languages: `as-IN`, `bn-IN`, `brx-IN`, `doi-IN`, `gu-IN`, `hi-IN`, `kn-IN`, `ks-IN`, `kok-IN`, `mai-IN`, `ml-IN`, `mni-IN`, `mr-IN`, `ne-NP`, `or-IN`, `pa-IN`, `sa-IN`, `sat-IN`, `sd-IN`, `ta-IN`, `te-IN`, `ur-IN`) are present in `GiriLocale.cpp` (`19/19` core keys = `100%`), pass `GiriLocaleTest` (including RTL on `ur-IN`, `ks-IN`, `sd-IN`), and map to `fonts-noto-core` families.
- **Stage classification:**
  1. Translation files present: **YES** (23/23 core shell/OOBE keys; secondary apps fall back to English).
  2. Technically renders: **Verified live** for `en-US`, `hi-IN`, `ur-IN` (RTL) in prior M1.10 pass; remaining 20 scripts **`UNVERIFIED`** visually across all apps/installer.
  3. Automated checks: **`PASS`** (`GiriLocaleTest`).
  4. Native-speaker review: **`en-US` = `source`**; **all 22 Indian languages = `community-unreviewed` (`EXTERNAL VALIDATION REQUIRED`)**.
  5. Approved: **NO** (awaiting native-speaker review package sign-off).

---

## Addendum 21. Security Regression (Stage I)

- Prior verified baseline reused (unchanged core files): `FileOpsModel` symlink/exclusive-create/`RENAME_NOREPLACE`/`emptyTrash()` fail-closed fix, `ConfigStore` `fsync`/`EINTR`, `StoreModel` no `/tmp` fallback, `UpdateClient` strict mirror/arg blocklist, `giri-lock` no `GIRI_LOCKER_BIN`, `giri-session` & `giri-update-helper` symlink guards, `explicit_bzero` in greeter, Full RELRO/NX/PIE/Canary, `auth_admin` + `allow_gui=false` Polkit policies, HTTPS live-build APT mirrors, SHA-pinned CI workflows.
- Newly verified in this addendum:
  - Real interactive GUI Polkit **`auth_admin` Cancel (`RC=126`) + wrong-auth rejection (`RC=126`) + `helper.log` unchanged (`4` lines) + `LEAK=0`**.
  - `visudo -c`: clean (`/etc/sudoers`, `10-installer`, `README`).
  - `dpkg --audit`: empty.
  - Binary `iso-8859-1` secret scan across **4 evidence dirs (`89` files)**: **`SECRET_SCAN_HITS=0`**.

---

## Addendum 22. Native Builds

- **Unchanged full suite (valid from earlier pass today):** Release `-Werror` `119/119`, ASan/UBSan Debug `-Werror` `119/119`, `cppcheck 6/6`, `shellcheck 5/5`.
- **Rebuilt incrementally after `giri-store-native` card metadata edit:** `giri-store-native` Release `-Werror` **`40/40 PASS`** + deployed + `--verify` (`GIRI_STORE_NATIVE_OK featured=15 sources=apt+flatpak single_instance=1`).

---

## Addendum 23. Automated Test Results

- **Unchanged core library suites:** Release CTest **`10/10` (`4.47s`)**, ASan/UBSan CTest **`10/10` (`4.34s`)**, offscreen `--verify` **`15/15`**.
- **Re-verified affected app:** `giri-store-native --verify` **`PASS`** + live X11 click-through (`01`..`03d`).

---

## Addendum 24. Screenshots and Logs (`F:\GiriOS-M1.5-VM\Evidence\M1.10-Gates\`)

| File | Bytes | Verified Content |
| :--- | ---: | :--- |
| `00-grub-menu-after-fix.png` | `36,843` | Live UEFI GRUB menu — fixed `1:1` `"G"` mark (`96×96`) & single-row blue highlight bar |
| `01-store-installed-dark.png` | `63,760` | Store `Installed` tab Dark — `Calculator` (`Flathub • v51.1`) & `Git` (`Debian APT`) |
| `02-store-installed-detail-dark.png` | `90,983` | `Calculator` detail Dark — `51.1`, `Installed`, real `Sandbox Permissions`, `Open`/`Update`/`Uninstall` |
| `03-store-installed-detail-light.png` | `89,950` | `Calculator` detail Light — razor-sharp contrast & badges |
| `03b-store-updates-tab-light.png` | `56,372` | Store `Updates` tab Light — honest no-updates-pending state |
| `03c-store-history-tab-light.png` | `52,404` | Store `History` tab Light — honest empty state |
| `03d-store-installed-after-uninstall.png` | `56,208` | Store `Installed` tab after uninstall — refreshed live to `1` app (`Git`) |
| `04-polkit-gui-auth-dialog.png` | `24,987` | Real GTK Polkit `Authenticate` dialog (`giri-update-helper`) in active `logind` session |
| `05-polkit-gui-wrong-auth.png` | `26,515` | Real **`Authentication Failure`** after wrong dummy string (`RC=126`, zero leak) |
| Logs (4 files) | — | `prep-grub-store-polkit.log`, `store-installed-and-polkit.log`, `store-detail-and-polkit-v2.log`, `final-vm-cleanup.log` |

---

## Addendum 25. Data-Preservation Evidence

- Prior live `ntfs-3g` security update preserved `/home/giritest/m110-userdata-sentinel.txt` SHA-256 (`4bc41faaaef089cb2b53cf94331262a91c3ace7600ac16f8e9461ee582b20633`).
- Flatpak uninstall of `org.gnome.Calculator` preserved shared `org.gnome.Platform/x86_64/51`, `GL.default`, and `codecs-extra` (`final-vm-cleanup.log`).
- Denied/cancelled Polkit actions left `/var/log/giri-update/helper.log` untouched at `4` lines.

---

## Addendum 26. Remaining Blockers

1. Artifact storage hosting decision: Cloudflare R2 **`BLOCKED`** (payment method + 18+ + uncapped metered); **GitHub Releases (+ Pages metadata)** recommended as no-card alternative (`OWNER DECISION REQUIRED`).
2. `F:` free space (**`5.55 GB`**) insufficient for fresh ISO + clean BIOS/UEFI VMs; all 6 ISOs are distinct revisions (not duplicates); ISO build not authorized.
3. Fresh BIOS/UEFI ISO installs & Calamares live UI walkthrough not executed.
4. Debian 12 → 13 major upgrade execution and automatic OS rollback snapshots **`NOT IMPLEMENTED`**.
5. Physical hardware validation (`8086:0102`, Wi-Fi/BT/audio/webcam/printer/scanner/NVIDIA/Secure Boot) untested on metal.
6. Native-speaker review pending for 22 Indian languages (`community-unreviewed`).
7. Minor items: hide `"Update All Flatpaks"` on Store `Updates`/`History` tabs, `tools/giri-r2-publish.sh` `+x` mode, `emptyTrash()` `fdopendir`/`unlinkat`, valid-password Polkit GUI approval test, legacy Python `control_center.py`/`detector.py`.

---

## Addendum 27. Stage J — Complete 28-Item Requirement-by-Requirement Reconciliation

| ID | Requirement | Source Implementation | Test Evidence | Remaining Work | Verdict |
| ---: | :--- | :--- | :--- | :--- | :--- |
| 1 | Native Control Center | `giri-control-native` (17 sections) | `04-control-center-privacy-x11.png`, `--verify` | Physical hardware toggles | `IMPLEMENTED AND VALIDATED` |
| 2 | File Manager | `giri-files-native`, `FileOpsModel.cpp` | `FileOpsModelSecurityTest` Release & ASan | `fdopendir`/`unlinkat` minor TOCTOU | `IMPLEMENTED AND VALIDATED` |
| 3 | Giri Store | `giri-store-native`, `StoreModel.cpp` | `01`..`03d` live X11, `--verify` `40/40` | Minor hide bulk btn on History | `IMPLEMENTED AND VALIDATED` |
| 4 | Giri Updater | `giri-update-native`, `UpdateClient.cpp` | `05-updater-simple-dark.png`, live `ntfs-3g` | Major upgrade + rollback missing | `PARTIALLY IMPLEMENTED` |
| 5 | Flatpak/Flathub integration | `giri-store-native`, `flatpak 1.16.6` | Install/launch/update-check/uninstall/UI `01`..`03d` | — | `IMPLEMENTED AND VALIDATED` |
| 6 | Debian APT integration | `giri-pkg-helper`, `giri-update-helper` | Live `ntfs-3g` + `Git` card + `dpkg --audit` | Next ISO adopts HTTPS mirrors | `IMPLEMENTED AND VALIDATED` |
| 7 | Package lock coordination | `StoreModel::sharedUserLockPath`, `flock` | `StoreUpdaterSharedLockTest`, `RC=75` | — | `IMPLEMENTED AND VALIDATED` |
| 8 | R2 / replaceable storage | `R2UpdateBackend.{hpp,cpp}`, `giri-r2-publish.sh` | Loopback `7/7`, `.env` `0644` `RC=64` | Live R2 blocked; GH Releases decision | `BLOCKED` |
| 9 | Signed repository metadata | `gpgv`, `UpdateClient`, APT GPG | Valid/invalid `gpgv` (`RC=0`/`1`), live APT | Production offline signing key | `IMPLEMENTED — NOT FULLY VALIDATED` |
| 10 | Minor in-place updates | `giri-update-helper apply-safe` | Live `ntfs-3g` + `libntfs-3g89` (`rc=0`) | — | `IMPLEMENTED AND VALIDATED` |
| 11 | Major in-place upgrades (12→13) | Readiness planner only | Code inspection (`UpdateClient.cpp:462`) | Execution engine absent | `NOT IMPLEMENTED` |
| 12 | User-data preservation | `apply-safe`, `shellprocess-giri-cleanup` | Sentinel SHA-256 identical (`PRESERVED=YES`) | Re-verify after fresh ISO | `IMPLEMENTED AND VALIDATED` |
| 13 | Automatic rollback snapshots | Explicitly absent (disclosed in UI) | `giri-update-native/src/main.cpp:478` | Btrfs/Snapper or Timeshift design | `NOT IMPLEMENTED` |
| 14 | Installer configs & safety | `installer/calamares/*` | `CalamaresConfigValidator` `0` errors | Live ISO installer walkthrough | `IMPLEMENTED — NOT FULLY VALIDATED` |
| 15 | Calamares integration | `settings.conf`, branding, cleanup | Config validation | Live UI screenshots (blocked by ISO) | `BLOCKED` |
| 16 | BIOS installation | `isolinux.cfg`, hybrid ISO script | Prior M1.8 only | Fresh M1.10 ISO BIOS install | `BLOCKED` |
| 17 | UEFI installation | `grub-efi`, `efiBootloaderId: "giri"` | Existing VM boot + `00-grub-menu-after-fix.png` | Fresh M1.10 ISO UEFI install | `BLOCKED` |
| 18 | First-boot OOBE / Hello / Welcome | `giri-hello/welcome/firstboot-native` | `--verify` `15/15` + prior X11 shots | Fresh ISO OOBE walkthrough | `IMPLEMENTED AND VALIDATED` |
| 19 | Restart and shutdown behavior | `giri-session`, `systemd` | VM clean reboot/poweroff verified | Fresh ISO cold-boot test | `IMPLEMENTED AND VALIDATED` |
| 20 | Accessibility | `giri-osk-native`, `AccessibilityConfig`, greeter | `--verify` `15/15`, Store card a11y labels | Orca voice on physical audio | `IMPLEMENTED — NOT FULLY VALIDATED` |
| 21 | Screen sharing | Portal + honest X11 note | `04-control-center-privacy-x11.png` | PipeWire live session test | `IMPLEMENTED — NOT FULLY VALIDATED` |
| 22 | Notifications | `dunstrc`, Topbar indicator | Prior X11 shots | — | `IMPLEMENTED AND VALIDATED` |
| 23 | Hardware integration | `DriverCatalogModel`, `libgirihw` | Unit test + VM `vmsvga` only | Physical metal matrix (Stage G) | `EXTERNAL VALIDATION REQUIRED` |
| 24 | Internationalization (23 locales) | `GiriLocale.cpp` (`19/19` keys) | `GiriLocaleTest` + RTL shots | 22 native-speaker reviews | `EXTERNAL VALIDATION REQUIRED` |
| 25 | Security | `giri-lock`, Polkit, `FileOpsModel`, CI, RELRO | Polkit GUI `04`/`05`, `89` files `0` secrets | Valid-pw Polkit, legacy Py, SBOM | `IMPLEMENTED AND VALIDATED` |
| 26 | Desktop functionality | Giri Space, Topbar, Dock, Openbox | `00-grub-menu-after-fix.png`, `01-greeter`, prior | — | `IMPLEMENTED AND VALIDATED` |
| 27 | Performance | C17/C++20 native, Intel HD 2000 fallback | VM `2048 MB` smooth | Real HD 2000 benchmark | `EXTERNAL VALIDATION REQUIRED` |
| 28 | Documentation & release infra | Reports, `build-iso.yml`, `native-build-test.yml` | SHA-pinned workflows, 30-section report | Remote CI push + ISO auth | `IMPLEMENTED — NOT FULLY VALIDATED` |

---

## Addendum 28. Final M1.10 Closure Decision

**`M1.10 = PARTIALLY COMPLETE / OPEN`**

Mandatory gates remain unresolved/blocked: no-card artifact hosting decision (`R2` blocked by payment method), `F:` capacity + unauthorized ISO build (clean BIOS/UEFI + Calamares walkthrough), `NOT IMPLEMENTED` major upgrade execution & automatic OS rollback, physical hardware validation, and native-speaker review of 22 Indian languages.

---

## Addendum 29. M1.11 Readiness Decision

**`M1.11 = NOT READY — M1.10 OPEN`**

`F:\giri-os-m1-11` was **not** created, no M1.11 branch was created, and no M1.11 implementation was started.

---

## Addendum 30. Git Status and Non-Action Confirmation

- **Active worktree:** `F:\giri-os-m1-10` · `feat/m1-10-complete-user-experience` · `702c6b4e9cfbeba6b76ec0e79eaf5e27d203a8a0` · `108 files changed, 10272 insertions(+), 1766 deletions(-)` · `dirty=143` · `STAGED=0`
- **Modified in this addendum:** `boot/grub/logo.png`, `boot/grub/theme.txt`, `boot/grub/generate_theme_assets.py`, `boot/grub/{select_box,menu_box}_*.png` (18 PNGs), `native/cpp/giri-store-native/src/main.cpp`, `M1_10_FINAL_CLOSURE_AND_M1_11_READINESS_REPORT.md`
- **Non-actions confirmed:** **0** commits, **0** pushes, **0** merges/rebases/resets/stashes/tags/releases, **0** ISO builds, **0** deleted ISOs or VMs, **0** payment methods added, **0** paid services activated, **0** `F:\giri-os-m1-11` created, **0** sibling/protected worktrees modified.
- **VM & Host Cleanup:** `VM_POWEROFF=True`, `RUNNING_VMS_COUNT=0`, `NATPF1_DEL_RC=0`, `memory=2048`, `AUTH_KEYS_EXISTS=NO`, `SSH_SVC_ENABLED=disabled`, `SSH_SOCK_ENABLED=disabled`, `VAR_TMP_LEFT=0`, temporary host keys/tarballs/`tmp-grub.png` removed, `SECRET_SCAN_FILES=89 SECRET_SCAN_HITS=0`.

---
*Giri OS 0.1 Genesis — "A new way to experience computing."*

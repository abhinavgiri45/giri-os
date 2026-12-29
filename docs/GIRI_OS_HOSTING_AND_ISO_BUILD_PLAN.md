# Giri OS Artifact Hosting Comparison & Fresh ISO Validation Plan

**Last Updated:** 2026-12-30  
**Canonical Branch:** `main` (`https://github.com/abhinavgiri45/giri-os`)  
**Status:** **`PENDING OWNER APPROVAL — NO HOSTING ACTIVATION OR ISO BUILD EXECUTED`**

---

## 1. Update & Release Artifact Hosting Comparison (Zero-Cost Policy)

Giri OS separates **OS update/release artifact hosting** from **Giri Store third-party Flatpak apps** (Flathub handles third-party apps; Giri OS does not re-host Flatpak packages).

The repository implements a replaceable storage abstraction (`IUpdateStorageBackend`), with `CloudflareR2StorageBackend` implemented and **mock-tested only** (disabled by default on clients).

| Criterion | Option A: GitHub Releases + GitHub Pages Metadata *(Recommended for Private Beta)* | Option B: Guardian-Managed Cloudflare R2 Standard |
| :--- | :--- | :--- |
| **Account / Age Requirement** | Uses existing GitHub account (no new account) | Requires 18+ account owner & adult/guardian administration |
| **Payment Method Required** | **None (no card required)** | **Required even for free tier** (no hard spending cap) |
| **Free Allowance** | Public repo Releases: up to 2 GiB/file; Pages: 1 GB site, 100 GB/mo soft bandwidth | 10 GB-mo storage, 1M Class A, 10M Class B ops/mo, \$0 egress |
| **Overage / Billing Risk** | **Zero surprise bill** (no card attached) | Overage possible if traffic/storage spikes; storage rises \$0.015 → \$0.0185/GB-mo (2027-01-01 new / 2027-03-15 existing) |
| **APT / Signed Metadata Support** | Full static HTTPS hosting for `InRelease`, `Packages`, `manifest.json.sig`, `SHA256SUMS.asc` | Full S3-compatible HTTPS hosting (`region=auto`) |
| **Current Validation Status** | Not yet activated | `MOCK-TESTED` (26-scenario loopback server + `gpgv 2.2.40`); **live R2 `BLOCKED`** |
| **Owner Decision Required** | Approve activating Pages/draft Release workflow for private RC | Guardian account setup + card + spending alerts + GitHub Environment secrets |

**Do not activate either option for public distribution until:**
1. Offline production GPG signing key is provisioned (`docs/GIRI_OS_RELEASE_SIGNING_AND_WORKFLOW.md`).
2. Fresh ISO built from canonical `main` passes BIOS + UEFI + Calamares validation.
3. CVE scan results are reviewed and critical/high issues addressed or explicitly documented.

---

## 2. Fresh ISO Build & Validation Plan (From Canonical `main`)

> **STOP BOUNDARY:** Running `build-iso.yml` produces a new ~2.5–3.5 GiB ISO artifact. No ISO build has been started here because it requires explicit owner approval and **local disk `F:` has only ~5.1 GB free** (local live-build would exhaust `F:`). Use **GitHub Actions `ubuntu-24.04` runner** (`workflow_dispatch` on `build-iso.yml`), and store downloaded test ISO/VM files on a drive with >= 20 GiB free (e.g., `C:` has ~280 GiB free if approved, without relocating/deleting existing `F:` artifacts).

### Prerequisites Before Triggering `build-iso.yml`
1. Confirm `origin/main` is clean and green on **`native-build-test.yml`** and **`codeql.yml`**.
2. Confirm exact `main` commit SHA (do **not** build from a dirty worktree or historical branch).
3. Decide whether to test with unsigned private-RC checksums (`SHA256SUMS`) or wait for the offline GPG signing key (required before **public** release).
4. Owner explicitly authorizes dispatching `build-iso.yml` on `main`.

### Post-Build Validation Matrix (Required for Private RC & Public Release)
- [ ] Download ISO + `SHA256SUMS` and verify exact SHA-256 checksum.
- [ ] Inspect ISO contents, `filesystem.manifest` (generate fresh ISO SBOM and re-run OSV CVE scan), and verify **no** secrets, test keys, or `/etc/sudoers.d/live` leak into installed target.
- [ ] Verify **BIOS** live boot (GRUB `"G"` theme, Plymouth splash, live desktop).
- [ ] Verify **UEFI** live boot (GRUB EFI binary, Plymouth splash, live desktop).
- [ ] Execute full **Calamares** GUI walkthrough: language/keyboard/timezone, disk selection + destructive confirmation dialog, user creation (`doAutologin: false`), install completion.
- [ ] Detach ISO and verify **first boot**, `giri-greeter-native` authentication, `giri-lock`, `giri-space-native` (Topbar, Dock, Launcher, Control Center, Light/Dark themes).
- [ ] Test native apps (`giri-files-native`, `giri-store-native` / Flatpak, `giri-update-native`, `giri-control-native`, `giri-osk-native`), network/DHCP, audio, `dpkg --audit`, `visudo -c`, and `journalctl -p err -b`.
- [ ] Verify `/etc/os-release` preserves `ID=giri`, `DEBIAN_CODENAME=bookworm`.
- [ ] Test Giri Updater dry-run, Polkit `auth_admin` cancel/wrong-auth refusal, and `/etc/giri-update/paused` guard.
- [ ] Document **physical target hardware test** separately (Intel Core i5-2400, 8 GB DDR3, Intel HD 2000 `8086:0102`) — never extrapolate VM VMSVGA results to physical hardware.

### Explicit Non-Destructive Storage Guarantee
- Existing ISOs, `GiriOS-M1.8-Closure-UEFI` (`F:`), `GiriOS-M110-Migration-Clone` (`C:`), and all 9 existing worktrees will **not** be deleted, moved, or overwritten.

# Giri OS — Fresh ISO Readiness, Installation Validation & Physical Hardware Test Plan

**Date:** 2026-12-30  
**ISO Build Status:** **`NOT DISPATCHED — PENDING EXPLICIT OWNER AUTHORIZATION`**  
**Fresh ISO Validation Status:** **`NOT TESTED`**  
**Physical Hardware Validation Status:** **`NOT TESTED` (Intel Core i5-2400 / 8 GB DDR3 / Intel HD 2000 `8086:0102`)**

> Existing historical ISOs (e.g., M1.8 Closure `702c6b4`) are **NOT** accepted as proof that current canonical `main` works. No ISO build was dispatched, no VMs were booted or modified, and no existing files were deleted or moved.

---

## 1. Pre-Authorization ISO Build Checklist

| Field | Exact Value |
| :--- | :--- |
| **Repository** | `abhinavgiri45/giri-os` |
| **Branch** | `main` |
| **Current Committed Baseline SHA** | `318496047bedf049954ae2383d77b582b75463e6` *(code green at `3d58c106475828a4d22b391c51aeba4a7d78c96c`; note uncommitted local release-engineering changes MUST be reviewed, committed, pushed, and CI-green before building!)* |
| **Workflow Name** | `Build Giri OS 0.1 Genesis ISO` (`.github/workflows/build-iso.yml`, manual `workflow_dispatch`) |
| **Expected ISO Output** | `releases/giri-os-0.1-genesis-v6-amd64.iso` (hybrid BIOS ISOLINUX + UEFI x86_64 `BOOTX64.EFI` / `efi.img`), plus `SHA256SUMS.txt`, `giri-os-sbom.tsv`, `giri-os-cyclonedx-1.5.json`, `BUILD-REPORT.md`, QEMU boot smoke-test logs/PNGs |
| **Estimated GitHub Runner Disk & Downloads** | `12 GB` minimum enforced by `scripts/build-iso.sh`; typical Debian Bookworm `live-build` + SquashFS + native Qt6 stage uses ~`10–15 GB` transient runner storage; final artifact zip ~`2.0–3.2 GB` (note: check `< 2 GiB` limit if uploading ISO to GitHub Releases — if `>= 2 GiB`, ISO requires optional Backblaze B2!) |
| **Local Host Disk Space** | `F:` **`5.11 GB` free** (INSUFFICIENT for local `live-build` or downloading an extra ISO + new VM!); `C:` **`280.58 GB` free** (do NOT move/store project data on `C:` without explicit owner authorization) |
| **Estimated Cloud Runtime** | `25–45 minutes` on GitHub Actions `ubuntu-24.04` runner |
| **Impact on Existing Files** | **Zero** impact on existing local worktrees, VMs, or ISOs when built on GitHub Actions runner; `build-iso.yml` uploads workflow artifacts only (`retention-days: 30`), does **not** publish a public Release |
| **Known Risks** | (1) `build-iso.yml` now checks 16 native binaries in SquashFS (including `giri-store-native` and `giri-osk-native`); (2) historical M1.8 ISO was `1.27 GiB` (`1,362,296,832` bytes), so fresh `main` ISO is expected ~`1.3–1.6 GiB` (verify `< 2 GiB` once built); (3) production GPG signing key is not provisioned, so any private RC ISO would be checksum-only (`SHA256SUMS.txt`) unless signed offline later; (4) `abhinavgiri45/giri-os` is `PUBLIC`, so GitHub Releases assets are NOT private |

## 2. Exact Owner Authorization Needed Before Dispatch

1. Approve committing & pushing the local release-engineering changes on `main` (and confirm `native-build-test.yml` + `codeql.yml` go green).
2. Explicitly authorize dispatching `build-iso.yml` on `main`.
3. Explicitly specify where to store the downloaded ISO & disposable test VM (since `F:` has only `5.11 GB` free — requires owner decision on whether to use `C:` temporarily for a disposable test folder).

## 3. Fresh ISO Installation Validation Matrix (Execute After Build)

| # | Validation Step | Status | Notes |
| :---: | :--- | :---: | :--- |
| 1 | SHA-256 checksum & `giri-os-cyclonedx-1.5.json` SBOM + OSV scan | `NOT TESTED` | Pending authorized ISO build |
| 2 | VirtualBox **BIOS** live boot (ISOLINUX, GRUB `"G"`, Plymouth) | `NOT TESTED` | Historical M1.8 passed only |
| 3 | VirtualBox **UEFI** live boot (`BOOTX64.EFI`, Plymouth) | `NOT TESTED` | Historical M1.8 passed only |
| 4 | Installer launch & Calamares GUI walkthrough | `NOT TESTED` | Confirm `doAutologin: false`, no `/etc/sudoers.d/live` |
| 5 | Partitioning & destructive confirmation flow | `NOT TESTED` | Verify clear warning & `ext4` default |
| 6 | First boot after ISO detach | `NOT TESTED` | Verify `/etc/os-release` (`ID=giri`, `DEBIAN_CODENAME=bookworm`) |
| 7 | User account creation & `giri-greeter-native` / `giri-lock` | `NOT TESTED` | Confirm real PAM login/unlock |
| 8 | Real X11 desktop (Topbar, Dock, Launcher, Control Center, Light/Dark, wallpaper) | `NOT TESTED` | Capture real X11 PNGs — no mockups/Tkinter |
| 9 | Core native apps (`Files`, `Store`, `Control`, `OSK`, `Search`, `Hello`) | `NOT TESTED` | Verify `ldd` / zero missing libs |
| 10 | `giri-update-native` presence, `--verify` (`default_storage=github-releases`), Polkit cancel refusal | `NOT TESTED` | Confirm B2 stays optional & disabled |
| 11 | Network & audio detection (where VM exposes hardware) | `NOT TESTED` | Report honestly |
| 12 | Recovery/rollback docs & `giri-migrate-helper` presence (`ext4` only, Btrfs `RC=70`) | `NOT TESTED` | Verify `dpkg --audit` & `visudo -c` |

## 4. Physical Hardware Test Plan (Intel Core i5-2400 · 8 GB DDR3 · Intel HD 2000 `8086:0102`)

**Status:** **`NOT TESTED`** — VirtualBox VMSVGA (`llvmpipe`) results do **not** validate Sandy Bridge hardware. **Do not reboot, partition, or modify the physical machine without explicit owner approval.**

- **Graphics expectation:** Intel HD 2000 (`8086:0102`) has **no hardware Vulkan** and supports legacy OpenGL 3.1/Mesa `crocus` (verify active renderer via `glxinfo -B`). Confirm Picom cleanly uses XRender or software fallback (`Giri Classic` / restrained glass) with zero black boxes or crashes.
- **Checklist (read-only live USB session first — zero disk changes!):**
  1. Legacy BIOS / UEFI USB boot (check Secure Boot status explicitly — unsigned kernel/GRUB will fail if Secure Boot is enabled).
  2. Display output, native resolution, tear-free refresh, Topbar & Dock rendering, window drag/maximize strut clearance.
  3. Ethernet / Wi-Fi, Bluetooth (if present), analog/HDMI audio output, microphone, webcam/printer/scanner (mark N/A if absent).
  4. Storage enumeration, RAM usage under idle/desktop/app load, suspend/resume (`systemctl suspend`).
  5. Launch core apps (`giri-files-native`, `giri-control-native`, `giri-update-native`, `giri-store-native`, Brave Browser if installed).
  6. Capture `lspci -nnk`, `glxinfo -B`, `uname -a`, `journalctl -p err -b`, and real camera/screenshot evidence.

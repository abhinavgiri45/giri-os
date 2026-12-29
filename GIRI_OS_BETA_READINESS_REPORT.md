# Giri OS 0.1 Genesis — January 1, 2027 Beta Readiness Report

**Report Date:** 2026-12-29  
**Target Milestone Date:** 2027-01-01 (Beta)  
**Target Platform:** Debian 12 Bookworm AMD64 (validated in-place upgrade path to Debian 13.8 Trixie)  
**Final Beta Release Decision:** **`NO-GO FOR PUBLIC GA / CONDITIONAL GO FOR PRIVATE TESTER RC ONLY AFTER GIT PUSH + FRESH ISO BUILD`**

> Per §1 and §9, calendar proximity to January 1, 2027 does **not** override open release gates. No ISO was built, tagged, uploaded, or publicly announced.

---

## 1. Beta Readiness Checklist

| Category | Label | Verified Evidence / Open Gate |
|---|---|---|
| Boot & GRUB2 visual/config | `VM-VALIDATED` | GRUB `"G"` logo & thin selection bar fixed & verified; GRUB `2.12` EFI reinstall fix added & verified on Trixie |
| Live installer (Calamares config & security) | `UNIT-TESTED` / `DEFERRED` (new ISO UI) | `CalamaresConfigValidator` `ok=true`, `doAutologin: false`, live `NOPASSWD` removal, `visudo -c` clean; fresh ISO live Calamares test pending |
| BIOS & UEFI historical installed boot | `VM-VALIDATED` (M1.8 ISO) | Prior M1.8 Closure BIOS/UEFI passed; post-M1.10/M1.11 fresh ISO rebuild pending |
| Login, greeter, lock screen & multi-user | `VM-VALIDATED` | `giri-greeter-native` verified live on both Debian 12.15 & Debian 13.8; `giri-lock` pinned `/usr/bin/i3lock`; `explicit_bzero` |
| Desktop shell (Topbar, Dock, Launcher, Control Center) | `VM-VALIDATED` | Verified in M1.10 gates + X11 screenshots; X11 non-isolation noted honestly |
| Giri Store (Flatpak/Flathub + APT separation) | `VM-VALIDATED` | `org.gnome.Calculator` v`51.1` install/launch/update/uninstall verified live (`bwrap`) |
| Giri Updater (ordinary updates + GUI Polkit) | `VM-VALIDATED` | Live `ntfs-3g` security update + GUI Polkit Cancel/Wrong-Auth `RC=126` + `/etc/giri-update/paused` |
| Debian 12 → 13 major migration | `VM-VALIDATED` | Real `12.15 → 13.8` (`6.12.122+deb13-amd64`), `state=SUCCESS`, `missing_libs=0` on all 5 native apps, hands-free reboot after GRUB 2.12 reinstall |
| Automatic failure-triggered OS rollback | `VM-VALIDATED` | Real reboot rollback (`giri-upgrade-recovery.service` `0/SUCCESS`, `ROLLBACK_COMPLETE`, `12.15` restored, 4/4 SHA-256 user-data sentinels intact) |
| Btrfs root rollback | `UNSUPPORTED` | Fail-closed (`btrfs-unsupported`, `RC=70`); only `ext4` OS-archive advertised |
| Signed update backend (`IUpdateStorageBackend` / R2) | `INTEGRATION-TESTED` (mock) / `BLOCKED` (live) | 26-scenario loopback mock + `gpgv 2.2.40` passed; live R2 blocked by 18+ age & payment method |
| Supply-chain SBOM, pinning & secret scans | `VM-VALIDATED` (CVE scan `DEFERRED`) | `1,363` (Deb 12) + `1,686` (Deb 13) SBOMs, `11/11` SHA-pinned workflows, `HIST_SCAN_RC=0`, `125` evidence files / `0` hits |
| Accessibility & 23-language metadata | `UNIT-TESTED` | `GiriLocaleTest` (23 locales, 3 RTL), keyboard/accessible names; native-speaker translations `community-unreviewed` |
| Documentation & release notes | `IMPLEMENTED` | M1.10, M1.11, R2, Migration, Threat Model/SBOM, Git Integration & Beta reports complete |
| Git canonical branch push & remote CI | `BLOCKED` | `refs/heads/main` does not exist on GitHub (default is `feature/genesis-stabilization`); awaiting owner confirmation |
| Physical hardware (i5-2400 / 8 GB / HD 2000 `8086:0102`) | `DEFERRED` | Untested — never described as hardware-validated |
| Wi-Fi / BT / audio / webcam / printer / NVIDIA / Secure Boot | `DEFERRED` | Untested on physical hardware |

## 2. Draft Release Notes (Accurate Distinction)

### Verified Features
- Native C17/C++20 desktop shell (`giri-space-native`, `giri-control-native`, `giri-files-native`, `giri-store-native`, `giri-update-native`, `giri-greeter-native`, `giri-lock`).
- Real in-place Debian 12.15 → 13.8 upgrade path with automatic backup & disabling of third-party `.list`/deb822 `.sources` repos, UEFI/BIOS GRUB 2.12 reinstall, and `/etc/os-release` identity preservation.
- Automatic boot-time OS rollback on `ext4` (`giri-upgrade-recovery.service`, `TimeoutStartSec=0`, staged `/boot` restore) preserving `/home`, `/root`, and account databases.
- Sandboxed third-party app management via Flatpak/Flathub in Giri Store (strictly separated from OS updates).
- Hardened privilege boundary (`auth_admin`, `allow_gui=false`, Full RELRO/NX/PIE/canary, `/etc/giri-update/paused`, zero client write secrets).
- Replaceable `IUpdateStorageBackend` with `CloudflareR2StorageBackend` (disabled by default; free-tier safety ceilings `8 GiB` / `800k` A / `8M` B).

### Partially Supported / Untested / Known Limitations
- **X11 session:** Applications within one user session do not have Wayland-style screen/input isolation.
- **Root filesystem:** Only **`ext4`** OS-archive rollback is supported; **Btrfs** rollback is unsupported (`RC=70`).
- **Rollback timing:** Restoring a `4.4 GB` uncompressed OS archive inside a 2-vCPU VM took `~23 min`; SSD/physical hardware will be faster, and live progress feedback during recovery splash is a post-Beta polish item.
- **Live cloud update hosting:** Cloudflare R2 is inactive (`BLOCKED` by 18+ age & card requirement); no-card **GitHub Releases + Pages metadata** recommended.
- **Translations:** 22 non-English locales are marked `community-unreviewed`.
- **Untested hardware:** Intel Core i5-2400 / HD 2000 (`8086:0102`), physical Wi-Fi, Bluetooth, audio, webcam, printer, NVIDIA GPUs, and UEFI Secure Boot.
- **No zero-vulnerability claim:** Offline CVE scanning (`trivy`/`grype`) has not yet been executed against the captured SBOMs.

## 3. Exact Remaining Gates Before Publishing Beta

1. **Canonical Git branch decision:** Confirm whether to create `main` or merge onto `feature/genesis-stabilization`, commit verified `F:\giri-os-m1-10` changes (+ cherry-pick `128ae90` hardening docs/workflows + set `+x` mode bits on shell scripts), push normally, and verify remote `native-build-test.yml`.
2. **Release signing & hosting:** Approve no-card **GitHub Releases + Pages metadata** (or guardian-managed R2) and provision an offline GPG release signing key.
3. **Authorized fresh ISO build + smoke test:** Dispatch `build-iso.yml` on the pushed commit, verify SHA-256, run fresh BIOS + UEFI Calamares install tests, and run an offline CVE scan on the resulting image package list.
4. **Physical target validation:** Test the fresh Beta ISO on the Intel Core i5-2400 / 8 GB / HD 2000 machine before making any physical-hardware compatibility claims.

## 4. Storage & VM Final Hygiene

- `F:` used `54.84 GB` / free `5.16 GB` · `C:` used `124.62 GB` / free `280.55 GB`
- `GiriOS-M1.8-Closure-UEFI` (`F:`): **`poweroff`**, untouched
- `GiriOS-M110-Migration-Clone` (`C:`): **`poweroff`**, SSH disabled, `authorized_keys` deleted, NAT rule removed, temp files removed
- `RUNNING_VMS_COUNT=0` · `SECRET_SCAN_FILES=125` · `SECRET_SCAN_HITS=0` · `HIST_SCAN_RC=0`

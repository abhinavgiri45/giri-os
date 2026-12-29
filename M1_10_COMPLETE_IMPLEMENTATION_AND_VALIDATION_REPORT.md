# Giri OS 0.1 Genesis — M1.10 Complete Implementation & Validation Report

**Official Tagline:** *"A new way to experience computing."*  
**Founder & Lead Architect:** Abhinav Giri  
**Project Website:** https://giri-os.pages.dev  
**Repository:** https://github.com/abhinavgiri45/giri-os  
**Milestone:** M1.10 — Complete Applications, Installation Experience, Hardware Integration & User Experience  
**Report Date:** 2026-12-28  
**Final Verdict:** **`CONDITIONAL PASS`** *(Source implementation, Release/ASan/UBSan builds, unit/offscreen tests, and live Debian 12 X11 visual validation passed; clean ISO rebuild/install, physical hardware checks, runtime install of optional Bookworm packages, and native-speaker translation review remain deferred to M1.11.)*

---

## 1. Executive Summary

Milestone M1.10 transitioned Giri OS from the uncommitted M1.9 desktop-integration snapshot into an integrated, end-to-end user experience implemented in native C17/C++20 and Qt6 on Debian 12 Bookworm AMD64, validated inside the live `GiriOS-M1.8-Closure-UEFI` VirtualBox VM (Debian 12 kernel `6.1.0-59-amd64`, `vmsvga`, 2048 MB RAM, `1280×720` X11).

Key deliverables completed in `F:\giri-os-m1-10`:
- Centralized official branding loader (`GiriBranding`) eliminating improvised letter tiles across Hello, Welcome, First Boot, Store, Updater, Control Center, Files, Search, Night Light, and Recovery, plus a new `640×320` Calamares `productWelcome.png` built from the untouched official logo.
- Multilingual foundation (`GiriLocale`) covering **English (`en-US`) plus all 22 Eighth Schedule Indian languages (23 locales total)** with BCP-47, POSIX UTF-8, script, RTL mirroring (`ks-IN`, `sd-IN`, `ur-IN`), font stacks, XKB/IBus-m17n metadata, computed core-key coverage (`100%` of 19 core keys), and honest `"community-unreviewed"` review labeling.
- Strict separation between **Giri Store** (ordinary apps via Debian APT + Flatpak/Flathub, `QLocalServer` single-instance guard, atomic `0600` history) and **Giri Updater** (OS packages, security patches, kernel/drivers, in-place upgrade readiness planner, read-only `dpkg --audit` recovery diagnostics, shared transaction lock with Store).
- Upgraded **Calamares installer configuration** (`locale.conf`, `keyboard.conf`, `finished.conf`, `partition.conf`, `welcome.conf`, `productWelcome.png`) validated by `CalamaresConfigValidator` (`0 errors, 0 warnings`).
- **First Boot / OOBE** expanded to **12 steps** (schema v2) adding a dedicated **Accessibility** step, live RTL layout mirroring, Light-mode QSS fix, and `locale.json` synchronization.
- **Live X11 visual polish and bug fixes**: caught and fixed pre-existing `shouldExcludeOwnWindow()` semicolon bug in `giri-space-native` (caught by ASan/UBSan `-Werror`), `giri-store-native` Dock icon alias + 2-row header + `availableGeometry()` clamp, `giri-update-native` `availableGeometry()` clamp + `Recovery && Audit` / `Inspect dpkg && Lock State` mnemonic fixes + `QCheckBox` dark/light contrast fix, `giri-welcome-native` clamp, `giri-space-native` dark `QComboBox` styling, and a condition-driven wait in `test_giriglass.cpp`.
- **Zero unauthorized Git actions:** No commit, push, merge, tag, release, or ISO rebuild/publish was executed. All 8 sibling/protected worktrees remain untouched.

---

## 2. Baseline, Worktree Isolation & Git Safety

M1.10 was bootstrapped using the preserved working-tree snapshot strategy from `F:\giri-os-m1-9` (base commit `702c6b4e9cfbeba6b76ec0e79eaf5e27d203a8a0`), copying all **83 uncommitted M1.9 files** (`81` `git status --short` entries) with SHA-256 verification recorded in `F:\GiriOS-M1.5-VM\Temp\m19_to_m110_manifest.csv` (`COPIED=83 SHA256_VERIFIED=83`).

### Read-Only 9-Worktree Audit

| Worktree Path | Branch | HEAD | Dirty Entries (`--short`) | Status |
| :--- | :--- | :--- | ---: | :--- |
| `C:/Users/abhin/Desktop/giri-os` | `feature/genesis-stabilization` | `1f9675c` | `196` | Protected — untouched |
| `C:/Users/abhin/AppData/Local/Temp/giri-os-ci-m1-2-validation` | `ci/m1-2-native-recovery-validation` | `5e5852a` | `209` | Protected — untouched |
| `C:/Users/abhin/AppData/Local/Temp/giri-os-p2-rec-1796793860` | detached `HEAD` | `ac5d5b3` | `203` | Protected — untouched |
| `C:/Users/abhin/AppData/Local/Temp/giri-os-wallpapers` | `feature/official-wallpaper-collection` | `1f9675c` | `203` | Protected — untouched |
| `F:/giri-os-m1-2-ii` | `feat/m1-2-ii-desktop-completion` | `77028f3` | `1` | Sibling — untouched |
| `F:/giri-os-m1-2-ii-polish` | `feat/m1-7-multi-user-rc` | `d5cf716` | `1` | Sibling — untouched |
| `F:/giri-os-m1-8` | `feat/m1-8-release-closure` | `702c6b4` | `0` | Sibling — untouched |
| `F:/giri-os-m1-9` | `feat/m1-9-desktop-completion` | `702c6b4` | `81` | Baseline — untouched |
| **`F:/giri-os-m1-10`** | **`feat/m1-10-complete-user-experience`** | **`702c6b4`** | **`109` *(pre-report)* / `110` *(incl. report)*** | **Active M1.10 (uncommitted)** |

- **M1.10 `-uall` file accounting:** `83` M1.9-inherited baseline files (`68` unchanged from M1.9 + `15` further modified in M1.10) + `15` newly modified tracked files + `13` brand-new untracked files = **`111` files** (`112` including this report).
- **Host disk usage:** `F:\` has **`7.25 GB` free** (`52.75 GB` used) after cleanup.
- **No destructive Git operations** were run anywhere.

---

## 3. Architecture Summary

- **Native libraries (`native/cpp/`):**
  - `GiriOS::giriglass` — adds `GiriBranding` (`GiriBranding.hpp/.cpp`) centralized PNG brand asset loader.
  - `GiriOS::girishell-core` — adds `GiriLocale`, `StoreModel`, `CalamaresConfigValidator`; upgrades `FirstBootModel` to 12 steps / schema v2.
- **Native Qt6 applications linked to `GiriOS::giriglass`:** `giri-hello-native`, `giri-welcome-native`, `giri-firstboot-native`, `giri-store-native`, `giri-update-native`, `giri-control-native`, `giri-files-native`, `giri-space-native`, `giri-search-native`, `giri-nightlight-native`, `giri-recovery-native`.
- **Shared package transaction lock:** `StoreModel::sharedUserLockPath()` returns `$XDG_RUNTIME_DIR/giri-pkg-tx.lock` (verified live as `/tmp/m110-rt4/giri-pkg-tx.lock` in `13e-updater-recovery-audit.png`), preventing concurrent mutations between Giri Store and Giri Updater.
- **Atomic `0600` symlink-safe config persistence:** `~/.config/giri/locale.json` and `~/.config/giri/store-history.json` use `lstat()` symlink refusal + `mkstemp()` + `fchmod(0600)` + `fsync()` + atomic `rename()`.

---

## 4. M1.10 20-Item Acceptance Matrix

| # | Requirement | Result | Evidence |
| ---: | :--- | :--- | :--- |
| 1 | Preserve M1.9 81-entry baseline in isolated `F:\giri-os-m1-10` | **PASS** | SHA-256 manifest (`83/83`), M1.9 `dirty=81` unchanged |
| 2 | Official Giri OS logo & tagline across boot/greeter/apps | **CONDITIONAL PASS** | Verified repo + live apps + Plymouth; old VM GRUB disk overwritten (unre-booted after overwrite) |
| 3 | Calamares installer configs & branding validated | **PASS (config)** / **NOT RUN (ISO)** | `CalamaresConfigValidator` `ok=true, errors=0, warnings=0`; fresh ISO install deferred to M1.11 |
| 4 | Hello onboarding (`8` slides, official logo, multilingual, Skip) | **PASS** | `02`, `03`, `04` + `--verify` (`slides=8`) |
| 5 | Welcome app (Light/Dark, official logo, clamped, app launch) | **PASS** | `16b-welcome-light-fixed.png` + `--verify` (`greetings=7`) |
| 6 | First Boot / OOBE (`12` steps, Accessibility, RTL, Light QSS) | **PASS** | `05`, `06`, `07b` + `--verify` (`steps=12 locales=23`) |
| 7 | English + 22 Eighth Schedule Indian languages (23 locales) | **CONDITIONAL PASS** | All 23 in `GiriLocale` + Noto fonts verified; marked `"community-unreviewed"` |
| 8 | RTL layout mirroring (`ur-IN`, `ks-IN`, `sd-IN`) | **PASS** | `03-hello-urdu-rtl.png`, `06-oobe-urdu-rtl.png`, `GiriLocaleTest` |
| 9 | Giri Store (APT + Flatpak/Flathub, single-instance, lock, history) | **CONDITIONAL PASS** | `12b-giri-store-fixed.png`, `StoreModelTest`; `flatpak` binary not yet installed in base VM |
| 10 | Giri Updater (3 tabs, R2 policy, lock, recovery audit) | **PASS** | `13b`, `13d`, `13d2`, `13e` + `--verify` |
| 11 | Strict Store vs Updater separation | **PASS** | Header notices, separate policies/models, shared mutex only |
| 12 | Control Center (17 sections, Hardware/Language/Devices/Privacy) | **PASS** | `14b`, `14f`, `14g`, `14h`, `14i` + `--verify` (`sections=17`) |
| 13 | Giri Files (Permissions dialog, Open With, Dock gap) | **CONDITIONAL PASS** | `15-giri-files-dark.png` + build/`--verify`; dialog screenshot not separately captured |
| 14 | Screen Sharing pill vs Screen Recording distinction | **PASS** | `09-desktop-sharing-pill.png` + `14i-control-privacy-sharing.png` |
| 15 | Notifications App filter (`QComboBox` dark/light) | **PASS** | `11b-topbar-notif-dark-fixed.png` |
| 16 | Calendar `QLocale` formatting + `Today` button | **PASS** | `10-topbar-calendar-locale.png` |
| 17 | Debian 12 Bookworm package availability (`23` added pkgs) | **PASS (repo)** / **NOT RUN (install)** | `apt-cache policy` verified all 23; offline VM kept unmodified |
| 18 | Release `-Werror` + ASan/UBSan Debug CTest + static analysis | **PASS** | Release `10/10`, ASan/UBSan `10/10`, `cppcheck` `4/4`, `shellcheck` `5/5` |
| 19 | Security posture (no live NOPASSWD, no autologin, zero secrets) | **PASS** | `14i` live audit + `SECRET_SCAN_HITS=0` (41 files) |
| 20 | VM/host cleanup & no unauthorized Git/ISO actions | **PASS** | VM `poweroff`, SSH disabled, keys deleted, `NATPF1_DEL_RC=0`, no commits |

---

## 5. Calamares Installer Configuration

Files updated/added under `installer/calamares/`:
- **New:** `branding/giri/productWelcome.png` (`640×320`, `75,917 B`, built from untouched official `giri-os-logo.png`, midnight navy + cyan glow, tagline `"A new way to experience computing."`), `modules/locale.conf`, `modules/keyboard.conf`, `modules/finished.conf`.
- **Updated:** `modules/welcome.conf`, `modules/partition.conf` (`efiSystemPartition`, `allowManualPartitioning`, `ext4`/`btrfs`).
- **Existing branding assets verified:** `branding.desc` (`1,102 B`), `productIcon.png` (`9,374 B`), `productLogo.png` (`64,400 B`).
- **`CalamaresConfigValidator` results:**
  - Real repo `installer/calamares/` directory: **`REAL_CALAMARES_OK=true errors=0 warnings=0`**.
  - Checks: required modules present (`welcome`, `locale`, `keyboard`, `partition`, `users`, `summary`, `finished`, `shellprocess@giri-cleanup`, `bootloader`), all 3 branding PNGs exist, `doAutologin: false`, no `autologin` group membership, both `/etc/sudoers.d/giri-live` and `/etc/sudoers.d/live` deleted, `visudo -c` verified, LightDM autologin stripped, `installEFIFallback: true`, and `calamares` post-install cleanup declared.
  - Negative unit test (`CalamaresConfigValidatorTest.RejectsMissingAssetsAndAutologin`) confirmed ≥4 errors on missing assets + `doAutologin: true`.

---

## 6. Hello, Welcome & First Boot (OOBE)

- **`giri-hello-native`:** Official `GiriBranding` logo, **8 slides** including Hindi, Bengali, Tamil, Telugu, and RTL Urdu greetings, explicit `Skip Setup` button, clean handoff to `giri-firstboot-native`. Screenshots: `02-hello-hindi-official-logo.png`, `03-hello-urdu-rtl.png`, `04-hello-tagline-final.png`.
- **`giri-welcome-native`:** Official logo, reads Light/Dark from `ConfigStore`, opens `giri-files-native` and `giri-store-native`, clamped to `availableGeometry()`. Screenshot: `16b-welcome-light-fixed.png` (clean Light Mode with Dock gap).
- **`giri-firstboot-native`:** Upgraded `FirstBootModel` to **12 steps / schema v2** adding `Accessibility` (`a11yHighContrast`, `a11yScreenReader`, `a11yOsk`), official Light/Dark logo, fixed Light Mode QSS, 23-language selector with live RTL `setLayoutDirection`, live network readout, non-destructive `setxkbmap`, `--preview-frame`, and sync to `ConfigStore` + `AccessibilityConfig` + `locale.json`. Screenshots: `05-oobe-hindi-lang.png` (Devanagari `पीछे`/`आगे`, honest `100% (community-unreviewed)`), `06-oobe-urdu-rtl.png` (full mirrored RTL UI), `07b-oobe-accessibility-real.png`.

---

## 7. Official Logo & Branding Audit

- **Centralized API:** `GiriBranding` (`LogoDarkBackground`, `LogoLightBackground`, `SquareMarkIcon`, `officialTagline()` → `"A new way to experience computing."`, `websiteUrl()` → `https://giri-os.pages.dev`).
- **Pre-M1.9 VM GRUB finding:** Booting the existing VM initially showed the old 4-square tile in `/boot/grub/themes/giri/logo.png` (`_boot_grub.png`). Inspection confirmed the **repository** file `boot/grub/themes/giri/logo.png` (`9,374 B`, matching `productIcon.png`) IS the official blue/cyan geometric `"G"` mark. It was overwritten onto the VM during deployment, though the VM was not rebooted specifically to re-photograph GRUB post-copy.
- **Plymouth & Greeter:** Verified live in `_boot_check2.png` (black background + official logo splash) and `01-greeter-live.png` (2-element topbar, `"A new way to experience computing."`, collapsed bottom-right Accessibility toggle).
- **Live-build branding hook:** `build/live-build/config/hooks/live/01-setup-giri-branding.hook.chroot` line 7 updated to `Tagline: A new way to experience computing.` and validated with `shellcheck -S warning`.

---

## 8. Multilingual Support — All 23 Official Locales

Source: `native/cpp/giri-shell-core/src/GiriLocale.cpp` (`kCoreKeyCount = 19` core UI/OOBE keys: `greeting`, `welcome_title`, `welcome_tagline`, `next`, `back`, `finish`, `skip`, `language_title`, `region_title`, `keyboard_title`, `network_title`, `timezone_title`, `account_title`, `appearance_title`, `accessibility_title`, `privacy_title`, `summary_title`, `settings`, `store`, plus `updater` & `files`).

| BCP-47 | POSIX UTF-8 | Language | Script | RTL | XKB / IM | Preferred Fonts | Core Coverage | Review Status |
| :--- | :--- | :--- | :--- | :---: | :--- | :--- | :---: | :--- |
| `en-US` | `en_US.UTF-8` | English | Latin | No | `us` / Direct (XKB) | Inter, Noto Sans, DejaVu Sans | 100% (19/19) | `source` |
| `as-IN` | `as_IN.UTF-8` | Assamese | Bengali-Assamese | No | `in` (`asm-kagapa`) / IBus (m17n) | Noto Sans Bengali, Lohit Assamese | 100% (19/19) | `community-unreviewed` |
| `bn-IN` | `bn_IN.UTF-8` | Bengali | Bengali | No | `in` (`ben`) / IBus (m17n) | Noto Sans Bengali, Lohit Bengali | 100% (19/19) | `community-unreviewed` |
| `brx-IN` | `brx_IN.UTF-8` | Bodo | Devanagari | No | `in` (`deva`) / IBus (m17n) | Noto Sans Devanagari, Lohit Devanagari | 100% (19/19) | `community-unreviewed` |
| `doi-IN` | `doi_IN.UTF-8` | Dogri | Devanagari | No | `in` (`deva`) / IBus (m17n) | Noto Sans Devanagari, Lohit Devanagari | 100% (19/19) | `community-unreviewed` |
| `gu-IN` | `gu_IN.UTF-8` | Gujarati | Gujarati | No | `in` (`guj`) / IBus (m17n) | Noto Sans Gujarati, Lohit Gujarati | 100% (19/19) | `community-unreviewed` |
| `hi-IN` | `hi_IN.UTF-8` | Hindi | Devanagari | No | `in` (`hin-kagapa`) / IBus (m17n) | Noto Sans Devanagari, Lohit Devanagari | 100% (19/19) | `community-unreviewed` |
| `kn-IN` | `kn_IN.UTF-8` | Kannada | Kannada | No | `in` (`kan`) / IBus (m17n) | Noto Sans Kannada, Lohit Kannada | 100% (19/19) | `community-unreviewed` |
| `ks-IN` | `ks_IN.UTF-8` | Kashmiri | Perso-Arabic | **Yes** | `in` (`urd-winkeys`) / IBus (m17n) | Noto Naskh Arabic, Noto Nastaliq Urdu, DejaVu Sans | 100% (19/19) | `community-unreviewed` |
| `kok-IN` | `kok_IN.UTF-8` | Konkani | Devanagari | No | `in` (`deva`) / IBus (m17n) | Noto Sans Devanagari, Lohit Devanagari | 100% (19/19) | `community-unreviewed` |
| `mai-IN` | `mai_IN.UTF-8` | Maithili | Devanagari | No | `in` (`deva`) / IBus (m17n) | Noto Sans Devanagari, Lohit Devanagari | 100% (19/19) | `community-unreviewed` |
| `ml-IN` | `ml_IN.UTF-8` | Malayalam | Malayalam | No | `in` (`mal`) / IBus (m17n) | Noto Sans Malayalam, Lohit Malayalam | 100% (19/19) | `community-unreviewed` |
| `mni-IN` | `mni_IN.UTF-8` | Manipuri (Meitei) | Meetei Mayek | No | `in` (`mni`) / IBus (m17n) | Noto Sans Meetei Mayek, Noto Sans Bengali | 100% (19/19) | `community-unreviewed` |
| `mr-IN` | `mr_IN.UTF-8` | Marathi | Devanagari | No | `in` (`mar-kagapa`) / IBus (m17n) | Noto Sans Devanagari, Lohit Devanagari | 100% (19/19) | `community-unreviewed` |
| `ne-NP` | `ne_NP.UTF-8` | Nepali | Devanagari | No | `np` / IBus (m17n) | Noto Sans Devanagari, Lohit Devanagari | 100% (19/19) | `community-unreviewed` |
| `or-IN` | `or_IN.UTF-8` | Odia | Odia | No | `in` (`ori`) / IBus (m17n) | Noto Sans Oriya, Lohit Odia | 100% (19/19) | `community-unreviewed` |
| `pa-IN` | `pa_IN.UTF-8` | Punjabi | Gurmukhi | No | `in` (`guru`) / IBus (m17n) | Noto Sans Gurmukhi, Lohit Punjabi | 100% (19/19) | `community-unreviewed` |
| `sa-IN` | `sa_IN.UTF-8` | Sanskrit | Devanagari | No | `in` (`san-kagapa`) / IBus (m17n) | Noto Sans Devanagari, Lohit Devanagari | 100% (19/19) | `community-unreviewed` |
| `sat-IN` | `sat_IN.UTF-8` | Santali | Ol Chiki | No | `in` (`olck`) / IBus (m17n) | Noto Sans Ol Chiki, DejaVu Sans | 100% (19/19) | `community-unreviewed` |
| `sd-IN` | `sd_IN.UTF-8` | Sindhi | Perso-Arabic | **Yes** | `in` (`urd-winkeys`) / IBus (m17n) | Noto Naskh Arabic, DejaVu Sans | 100% (19/19) | `community-unreviewed` |
| `ta-IN` | `ta_IN.UTF-8` | Tamil | Tamil | No | `in` (`tam`) / IBus (m17n) | Noto Sans Tamil, Lohit Tamil | 100% (19/19) | `community-unreviewed` |
| `te-IN` | `te_IN.UTF-8` | Telugu | Telugu | No | `in` (`tel`) / IBus (m17n) | Noto Sans Telugu, Lohit Telugu | 100% (19/19) | `community-unreviewed` |
| `ur-IN` | `ur_IN.UTF-8` | Urdu | Perso-Arabic | **Yes** | `in` (`urd-winkeys`) / IBus (m17n) | Noto Nastaliq Urdu, Noto Naskh Arabic, DejaVu Sans | 100% (19/19) | `community-unreviewed` |

> **Honesty Note:** All 22 Indian languages are **machine/community-drafted (`"community-unreviewed"`)** and cover the 19 core shell/OOBE keys (+ `updater` and `files`). Secondary app dialogs still fall back to English. Native-speaker review is required prior to Public Beta. Existing VM `fonts-noto-core` already includes `NotoNastaliqUrdu`, `NotoSansMeeteiMayek`, `NotoSansOlChiki`, and all 9 Indic Noto Sans families.

---

## 9. Giri Store (Ordinary Applications)

- **Scope:** Ordinary desktop applications via **Debian APT** + **Flatpak/Flathub** (`StoreModel::parseFlatpakListOutput()` TSV parser, strict `isValidDebianPackageName()` & `isValidFlatpakAppId()` validators, zero shell-string execution). **No Cloudflare R2 usage.**
- **UI & behavior:** Official square mark, 2-row header (no truncation), clamped to `availableGeometry()`, `Source` filter, 9 categories including `Installed`/`Updates`/`History`, `Update All Flatpaks`, `Retry`, `QLocalServer` single-instance guard, shared lock with Updater, atomic `0600` `~/.config/giri/store-history.json`.
- **Dock integration:** Fixed `giri-store-native` Dock icon alias in `giri-space-native` — renders crisp vector shopping-bag icon live in `12b-giri-store-fixed.png`.
- **Residual note:** `flatpak` (`1.16.6-1~deb12u1`) is verified in Debian 12 repos and added to `giri-desktop.list.chroot` & `debian/control` `Recommends`, but was not installed live in the offline test VM.

---

## 10. Giri Updater (OS Updates & In-Place Upgrades)

- **Scope:** Operating-system updates, security patches, kernel/driver packages, and guided in-place release upgrades. Strictly separate from Giri Store.
- **3-tab UI (`native/cpp/giri-update-native/src/main.cpp`):**
  1. **Updates:** Channel preference (`stable`/`beta`/`nightly`), `Release / Policy Summary`, categorized package tree (`Kernel`, `Drivers`, `Core OS`, `Desktop`, `Security`, `Application`, `System`), `apt-get -s upgrade` simulation, Polkit-bound `/usr/bin/giri-update-refresh` and `/usr/bin/giri-update-apply` actions (`--allow-unauthenticated` rejected).
  2. **System Upgrade:** Honest policy banner — planned remote backend is **replaceable Cloudflare R2 Standard strictly within free-tier allowances (zero unapproved billing)**; active backend is **local signed Debian APT**; **zero private signing keys** exist in repo or installed OS; **automatic Btrfs/Timeshift rollback is NOT integrated**. Interactive backup confirmation checkbox gates readiness check (verified unchecked in `13d-updater-system-upgrade.png` → blocked; checked in `13d2-updater-backup-checked.png` → eligible).
  3. **Recovery & Audit:** Read-only lock check (user shared lock + `/run/lock/giri-update.lock`) and `dpkg --audit` output (`CLEAN` in `13e-updater-recovery-audit.png`).
- **M1.10 final polish applied & visually re-verified:** Added explicit `QCheckBox` & `QCheckBox::indicator` styling for Dark and Light themes (resolving unreadable dark-on-dark checkbox label in earlier `13d`), changed `"Inspect dpkg & Lock State"` → `"Inspect dpkg && Lock State"` (resolving `_Lock` mnemonic in earlier `13e`).

---

## 11. Control Center (`giri-control-native`)

- **17 sections** verified via `--verify`; official logo + tagline/website.
- Live screenshots verified:
  - `14b-control-center-live.png`: Clean Dock gap, official mark, Appearance section.
  - `14f-control-drivers-open.png`: `Hardware & Drivers` — 6-tier status key (`Installed | Available | Firmware Missing | Unsupported | Detected, Not Operational | Reboot Required`), microphone mute toggle, live `libgirihw` scan (`Intel(R) Core(TM) i5-...`, `PCI Display [15ad:0...]` `vmwgfx`, honest `Audio Output` `Detected, Not Operational`, `Virtual1 (1280x720)`, `Network Interface` `10.0.2.15`, `Input Device`).
  - `14g-control-language-open.png`: `Date, Time & Language` — live `timedatectl`, `System Local` timezone selector, and `Language & Regional (English + 22 Indian Languages)` card persisting `locale.json`.
  - `14h-control-devices-open.png`: `Devices` — Keyboard Layout/Repeat (`us`, `350 ms`, `30 /s`), Mouse & Touchpad (`xset`), plus CUPS printer `-p -d` / Test Page hint & SANE `scanimage -L` section below scroll.
  - `14i-control-privacy-sharing.png`: `Privacy & Security` — live audit (`Live NOPASSWD Sudo: Absent (clean)`, `LightDM Autologin: Disabled`, `Usage Telemetry: Disabled`, `Mic/Camera/Recording: Idle`, `Screen Sharing (Portal): Portal unavailable (install xdg-desktop-portal & xdg-desktop-portal-gtk)`, `Firewall (UFW): UFW not installed`, plain-HTTP mirror note with GPG requirement, PAM lock status).

---

## 12. Giri Files (`giri-files-native`)

- Official `GiriBranding::brandIcon()`, `10px` Dock gap verified live in `15-giri-files-dark.png`.
- Upgraded `actionProperties()` to a full **Permissions Editor `QDialog`** (Owner/Group/Other Read/Write/Execute toggles), added `Open With → Other Application...`, and removable `/media` unmount hint.
- Built cleanly in Release `-Werror` and ASan/UBSan and passed `--verify`; the Permissions dialog itself was not separately screenshotted on live X11.

---

## 13. Essential Applications & Branding Consistency

All 11 desktop binaries updated in M1.10 link `GiriOS::giriglass` and use `GiriBranding`:
`giri-hello-native`, `giri-welcome-native`, `giri-firstboot-native`, `giri-store-native`, `giri-update-native`, `giri-control-native`, `giri-files-native`, `giri-space-native`, `giri-search-native`, `giri-nightlight-native`, `giri-recovery-native`.
All 15 `--verify` checks (adding `giri-greeter-native`, `giri-osk-native`, `giri-lock-ui-native`, `giri-account-switcher-native`) passed.

---

## 14. Hardware Compatibility Matrix

| Hardware / Subsystem | Driver / Stack | M1.10 Status | Evidence / Notes |
| :--- | :--- | :--- | :--- |
| VirtualBox `vmsvga` | `vmwgfx` / XRender & GLX | **PASS (VM)** | Live X11 `1280×720` screenshots `01`–`16b`, `14f` |
| Intel HD Graphics 2000 | `i915` legacy fallback | **UNIT TESTED ONLY** | `HardwareCompatAdvisorTest`: `legacyFallback=true`, `vulkanSupported=false`; **physical hardware NOT tested** |
| NVIDIA GPUs | `nouveau` / advisory `nvidia-driver` | **UNIT TESTED ONLY** | `validateDriverInstallSafety()` + `"Never auto-installed"` note; **physical hardware NOT tested** |
| Secure Boot status | `mokutil --sb-state` | **CODE ONLY** | Integrated into Hardware & Drivers; **not tested on physical Secure Boot** |
| Webcams | V4L2 selector (no auto-open) | **CODE ONLY** | Manual user selection only; **no webcam attached in VM** |
| Printers | CUPS (`-p -d`) + Test Page hint | **CODE ONLY** | `cups-client` in `giri-desktop.list.chroot`; **no printer tested** |
| Scanners | SANE (`scanimage -L`) + `simple-scan` | **PACKAGE VERIFIED** | Bookworm `sane-utils 1.2.1-2`, `simple-scan 42.5-2`; **not installed/tested** |
| Wi-Fi / Bluetooth | NetworkManager / BlueZ | **NOT TESTED** | VirtualBox NAT only (`10.0.2.15`, no wireless/BT hardware) |
| Audio (PipeWire) | `pipewire-pulse` | **HONESTLY DEGRADED (VM)** | `14f` honestly displays `Detected, Not Operational` (no host sink in headless session) |

---

## 15. Accessibility

- Dedicated **Step 8 `Accessibility`** in `giri-firstboot-native` (`07b-oobe-accessibility-real.png`) with High Contrast, Screen Reader (`orca`), and On-Screen Keyboard (`giri-osk-native`) toggles persisted via `AccessibilityConfig`.
- `debian/control` `Recommends` and `giri-desktop.list.chroot` include `orca` (`43.1-1`), `speech-dispatcher` (`0.11.4-2`), `speech-dispatcher-espeak-ng`, `espeak-ng` (`1.51+dfsg-10+deb12u2`), `at-spi2-core`, `libatk-adaptor`.
- `giri-greeter-native` keeps the Accessibility panel cleanly collapsed bottom-right (`01-greeter-live.png`).

---

## 16. Screen Sharing vs Screen Recording

- Strictly separated in both Topbar and Privacy & Security:
  - **Screen Sharing** reads `$XDG_RUNTIME_DIR/giri-sharing.state` and displays a **red `Sharing` pill** next to the clock (`09-desktop-sharing-pill.png`) when active.
  - **Privacy & Security** (`14i-control-privacy-sharing.png`) separately reports `Screen Recording: Idle` vs `Screen Sharing (Portal): Portal unavailable (install xdg-desktop-portal & xdg-desktop-portal-gtk)`.
- `xdg-desktop-portal` (`1.16.0-2`) and `xdg-desktop-portal-gtk` (`1.14.1-1`) are verified in Debian 12 Bookworm repos and added to `giri-desktop.list.chroot` & `debian/control` `Recommends`.

---

## 17. Notifications & Calendar

- **Notifications App filter:** Added `QComboBox` app filter inside the Topbar notification popup plus explicit dark-mode `QComboBox` / `QComboBox QAbstractItemView` styling in `giri-space-native`'s `overlayCss` — caught a white dropdown defect in `11-topbar-notif-filter.png` and verified fixed in `11b-topbar-notif-dark-fixed.png`.
- **Calendar:** Uses `QLocale` formatting and includes a `Today` jump button (`10-topbar-calendar-locale.png`, displaying `Locale: en-US`).

---

## 18. Performance & Window Management Reliability

- Pre-existing bug caught by ASan/UBSan Debug `-Werror` in `native/cpp/giri-space-native/src/main.cpp:571-575`: `shouldExcludeOwnWindow()` had a stray `;` instead of `||` after `"Session Actions"`, which failed to exclude `"Giri Space — Desktop Environment"` from the Dock. Fixed.
- Window sizing across `giri-store-native`, `giri-update-native`, and `giri-welcome-native` now clamps to `QScreen::availableGeometry()` to prevent overlapping the Dock on `1280×720` and smaller displays.
- `native/tests/test_giriglass.cpp:299` replaced a flaky fixed `pumpQtEventsMs(220)` wait (which timed out under ASan `-O0`) with a condition-driven `1500ms` loop; `giri_test_giriglass` subsequently passed `3/3` manual repeats (`2271ms`, `1348ms`, `1360ms`) and inside full ASan/UBSan CTest (`2.67s`).

---

## 19. Security Checks

- **Live VM posture (`14i-control-privacy-sharing.png`):** `Live NOPASSWD Sudo: Absent (clean)`, `LightDM Autologin: Disabled (password required)`, `Usage Telemetry: Disabled (default)`, `Lock Authentication: PAM via i3lock / light-locker / giri-lock (fail-closed wrapper)`.
- **No private signing keys** exist anywhere in the repo or installed OS; APT `--allow-unauthenticated` is blocked (`giri-update-native --verify`).
- **Safe package validation:** `StoreModel` rejects shell metacharacters, path traversal, and leading-dash flags in both APT and Flatpak IDs (`StoreModelTest`).
- **Atomic `0600` symlink-safe writes** for `locale.json` and `store-history.json`.
- **Evidence secret scan (`iso-8859-1` binary scan):** Scanned all **`41` files** in `F:\GiriOS-M1.5-VM\Evidence\M1.10-Complete\` against private-key headers, SSH keys, cloud tokens, and test credentials → **`SECRET_SCAN_HITS=0`**.
- **VM SSH teardown:** `ssh.service` and `ssh.socket` disabled (`disabled`/`disabled`) **before** deleting `/root/.ssh/authorized_keys` (`AUTH_KEYS_EXISTS=NO`), `/etc/ssh/sshd_config.d/99-m110-temp.conf` and `/tmp/m110*` removed (`TMP_M110_LEFT=0`), NAT rule `stabssh` removed (`NATPF1_DEL_RC=0`), VM powered off (`VMState="poweroff"`, `RUNNING_VMS_COUNT=0`).
- **Host temp cleanup:** Deleted `.m110_key`, `.m110_key.pub`, `m110_src.tar.gz`, and all `m110_*.sh` scripts from `F:\GiriOS-M1.5-VM\Temp\`.
- **Observed note:** VM `/etc/apt/sources.list` lines 1–3 use plain HTTP Debian mirrors (with GPG signature verification still required), transparently reported in `13d`/`13d2`/`14i`.

---

## 20. Automated Tests & Static Analysis

| Suite / Tool | Scope | Result | Notes |
| :--- | :--- | :--- | :--- |
| Release Ninja `-Werror` (`GCC 12.2.0`, `CMake 3.25.1`, `Ninja 1.11.1`) | Full native build | **`118/118 PASS`** | Incremental rebuild of `giri-update-native` after final 2-line QSS/mnemonic fix also passed |
| Normal CTest (Release) | 10 native test targets | **`10/10 PASS` (13.66s)** | Includes `giri_test_giri_m1_10` (`0.01s`, 6 GTest cases) |
| ASan/UBSan Debug CTest (`detect_leaks=0`, `print_stacktrace=1`) | 10 native test targets | **`10/10 PASS` (3.81s)** | `giri_test_giriglass` `2.67s` (+ `3/3` manual repeats); *not re-run after final 2-line `giri-update-native` QSS/mnemonic edit* |
| Offscreen `--verify` | 15 native binaries | **`15/15 PASS`** | `giri-update-native --verify` re-run after final polish (`GIRI_UPDATE_NATIVE_OK id=giri reboot_required=false`) |
| `cppcheck` | `GiriBranding.cpp`, `CalamaresConfigValidator.cpp`, `GiriLocale.cpp`, `StoreModel.cpp` | **`4/4 CLEAN`** | Zero warnings/errors |
| `shellcheck -S warning` (LF-normalized) | `giri-pkg-helper`, `giri-update-helper`, `giri-update-refresh`, `giri-update-apply`, `01-setup-giri-branding.hook.chroot` | **`5/5 PASS`** | Zero warnings |
| `CalamaresConfigValidator` | Real `installer/calamares/` | **`ok=true`** | `errors=0, warnings=0` |
| Debian 12 Bookworm `apt-cache policy` | All 23 added packages in `giri-desktop.list.chroot` | **`23/23 VALID`** | e.g., `flatpak 1.16.6-1~deb12u1`, `xdg-desktop-portal 1.16.0-2`, `xdg-desktop-portal-gtk 1.14.1-1`, `sane-utils 1.2.1-2`, `simple-scan 42.5-2`, `locales 2.36-9+deb12u15`, `ibus 1.5.27-5`, `ibus-m17n 1.4.19-1`, `fonts-noto-extra 20201225-1`, 10 `fonts-lohit-*`, `orca 43.1-1`, `espeak-ng 1.51+dfsg-10+deb12u2`, `speech-dispatcher 0.11.4-2` |

---

## 21. Real Debian 12 X11 Screenshot Evidence Index

Location: `F:\GiriOS-M1.5-VM\Evidence\M1.10-Complete\` (`41` files total including 8 `_boot_*` diagnostic PNGs; all inspected visually via `read_file`).

| File | Verified Content |
| :--- | :--- |
| `_boot_grub.png` | Confirmed stale pre-M1.9 VM disk GRUB tile (repo logo later overwritten onto VM) |
| `_boot_check2.png` | Plymouth black splash + official blue/cyan `"G"` logo |
| `01-greeter-live.png` | LightDM native greeter, 2-element topbar, official tagline, collapsed Accessibility |
| `02-hello-hindi-official-logo.png` | Hello app Hindi slide + official logo |
| `03-hello-urdu-rtl.png` | Hello app Urdu RTL slide |
| `04-hello-tagline-final.png` | Hello app final tagline slide |
| `05-oobe-hindi-lang.png` | First Boot Hindi (`पीछे`/`आगे`, honest `100% (community-unreviewed)`) |
| `06-oobe-urdu-rtl.png` | First Boot Urdu full mirrored RTL UI |
| `07b-oobe-accessibility-real.png` | First Boot dedicated Step 8 Accessibility |
| `08-desktop-dark-m110.png` | Giri Space dark desktop |
| `09-desktop-sharing-pill.png` | Red `Sharing` pill next to clock |
| `10-topbar-calendar-locale.png` | Calendar popup (`Locale: en-US`, `Today` button) |
| `11-topbar-notif-filter.png` | *Before fix:* white `QComboBox` in dark Notification popup |
| `11b-topbar-notif-dark-fixed.png` | *After fix:* crisp dark `QComboBox` app filter |
| `12-giri-store-dark.png` | *Before fix:* Store header truncation & Dock overlap |
| `12b-giri-store-fixed.png` | *After fix:* 2-row header, clean Dock gap, vector shopping-bag Dock icon |
| `13-giri-updater-dark.png` | *Before fix:* Updater Dock overlap & `Recovery _Audit` |
| `13b-giri-updater-fixed.png` | *After fix:* clamped Updater window + `Recovery & Audit` |
| `13d-updater-system-upgrade.png` | *Final v4 fix:* crisp unchecked `QCheckBox` label + `Blocked` readiness state |
| `13d2-updater-backup-checked.png` | *Final v4 fix:* checked blue `QCheckBox` + `Eligible` readiness state |
| `13e-updater-recovery-audit.png` | *Final v4 fix:* `Inspect dpkg & Lock State` (no underscore) + `CLEAN` `dpkg --audit` |
| `14b-control-center-live.png` | Control Center Appearance, official mark, clean Dock gap |
| `14f-control-drivers-open.png` | *Final v4:* `Hardware & Drivers` 6-tier key, mic mute, live `libgirihw` scan |
| `14g-control-language-open.png` | *Final v4:* `Date, Time & Language` + `timedatectl` + 23-language card |
| `14h-control-devices-open.png` | *Final v4:* `Devices` keyboard/mouse controls |
| `14i-control-privacy-sharing.png` | *Final v4:* `Privacy & Security` live security, Portal, UFW, APT audit |
| `15-giri-files-dark.png` | Giri Files dark mode with `10px` Dock gap |
| `16-welcome-light-desktop.png` | *Before fix:* Welcome Light Mode Dock overlap |
| `16b-welcome-light-fixed.png` | *After fix:* Welcome Light Mode clamped cleanly above Dock |

---

## 22. Installation & Upgrade Validation Status

- **NOT RUN in M1.10 (explicitly out of scope / unauthorized):** Fresh ISO rebuild, clean BIOS VirtualBox installation from ISO, clean UEFI VirtualBox installation from ISO, USB flashing, and live execution of a Debian 12 → 13 major in-place upgrade.
- **What WAS validated:** Calamares config integrity (`0 errors, 0 warnings`), live `dpkg --audit` (`CLEAN`), interactive `evaluateInPlaceUpgrade()` readiness gating (`13d` vs `13d2`), and read-only lock checks inside `GiriOS-M1.8-Closure-UEFI`.

---

## 23. Exact Changed Files (vs M1.9 Baseline)

### A. Brand-New Files Added in M1.10 (`13`)
- `installer/calamares/branding/giri/productWelcome.png`
- `installer/calamares/modules/finished.conf`
- `installer/calamares/modules/keyboard.conf`
- `installer/calamares/modules/locale.conf`
- `native/cpp/giri-glass/include/giriglass/GiriBranding.hpp`
- `native/cpp/giri-glass/src/GiriBranding.cpp`
- `native/cpp/giri-shell-core/include/girishell/CalamaresConfigValidator.hpp`
- `native/cpp/giri-shell-core/include/girishell/GiriLocale.hpp`
- `native/cpp/giri-shell-core/include/girishell/StoreModel.hpp`
- `native/cpp/giri-shell-core/src/CalamaresConfigValidator.cpp`
- `native/cpp/giri-shell-core/src/GiriLocale.cpp`
- `native/cpp/giri-shell-core/src/StoreModel.cpp`
- `native/tests/test_giri_m1_10.cpp`

### B. Newly Modified Tracked Files in M1.10 (`15`)
- `installer/calamares/modules/partition.conf`
- `native/cpp/giri-firstboot-native/CMakeLists.txt`
- `native/cpp/giri-glass/CMakeLists.txt`
- `native/cpp/giri-hello-native/CMakeLists.txt`
- `native/cpp/giri-nightlight-native/CMakeLists.txt`
- `native/cpp/giri-nightlight-native/src/main.cpp`
- `native/cpp/giri-recovery-native/CMakeLists.txt`
- `native/cpp/giri-search-native/CMakeLists.txt`
- `native/cpp/giri-search-native/src/main.cpp`
- `native/cpp/giri-shell-core/include/girishell/FirstBootModel.hpp`
- `native/cpp/giri-shell-core/src/FirstBootModel.cpp`
- `native/cpp/giri-update-native/CMakeLists.txt`
- `native/cpp/giri-welcome-native/CMakeLists.txt`
- `native/cpp/giri-welcome-native/src/main.cpp`
- `native/tests/CMakeLists.txt`

### C. M1.9-Inherited Files Further Modified in M1.10 (`15`)
- `build/live-build/config/hooks/live/01-setup-giri-branding.hook.chroot`
- `build/live-build/config/package-lists/giri-desktop.list.chroot`
- `debian/control`
- `installer/calamares/modules/welcome.conf`
- `native/cpp/giri-control-native/src/main.cpp`
- `native/cpp/giri-files-native/src/main.cpp`
- `native/cpp/giri-firstboot-native/src/main.cpp`
- `native/cpp/giri-hello-native/src/main.cpp`
- `native/cpp/giri-recovery-native/src/main.cpp`
- `native/cpp/giri-shell-core/CMakeLists.txt`
- `native/cpp/giri-space-native/src/main.cpp`
- `native/cpp/giri-update-native/src/main.cpp`
- `native/cpp/giri-store-native/src/main.cpp`
- `native/tests/test_giri_m1_3.cpp`
- `native/tests/test_giriglass.cpp`

*(Plus `68` unchanged M1.9-inherited files carried forward from `F:\giri-os-m1-9`, and this report `M1_10_COMPLETE_IMPLEMENTATION_AND_VALIDATION_REPORT.md`.)*

---

## 24. Build, Deployment & Environment Evidence

- **Build VM:** `GiriOS-M1.8-Closure-UEFI` (`{1da73595-6138-4ee1-b327-dfce6baf8a29}`), Debian 12 Bookworm AMD64, kernel `6.1.0-59-amd64`, `2048 MB` RAM, `128 MB` VRAM, `vmsvga`, `/dev/sda2` `20G` (`~13 GiB` free reported by Updater).
- **Deployed artifacts inside VM:** All 11 updated native binaries under `/usr/bin/`, official branding PNGs under `/usr/share/giri/branding/` and `/usr/share/pixmaps/`, and repo `boot/grub/themes/giri/logo.png` copied to `/boot/grub/themes/giri/logo.png`.
- **Final post-test VM state:** `VMState="poweroff"`, `memory=2048`, zero NAT port-forwarding entries (`NATPF1_DEL_RC=0`), `RUNNING_VMS_COUNT=0`, `SSH_SVC_ENABLED=disabled`, `SSH_SOCK_ENABLED=disabled`, `AUTH_KEYS_EXISTS=NO`, `TMP_M110_LEFT=0`.

---

## 25. Known Defects & Honest Limitations

1. **Minor cosmetic clipping in `14f-control-drivers-open.png`:** The `Safety Policy & Status Key` paragraph clips slightly on the right edge (`... Existing working driver`) and the `Hardware & Drivers` `QTableWidget` `Package / Notes` column overflows horizontally at `1280×720` (requires scrolling right).
2. **Pre-existing VM GRUB logo not re-photographed post-overwrite:** `_boot_grub.png` captured the old 4-square tile from before M1.9. Repo `logo.png` (official `"G"` mark) was deployed to `/boot/grub/themes/giri/logo.png`, but a reboot capture was not re-run.
3. **`Giri-Elegance-Light` Openbox theme missing in temp `/tmp/m110-home`:** Temporary synthetic HOME lacked `~/.themes/Giri-Elegance-Light`, causing Openbox to fall back to `Clearlooks` during X11 test captures (real `/home/giritest` ships the theme).
4. **ASan/UBSan not re-run after final 2-line `giri-update-native` polish:** Only incremental Release build + `giri-update-native --verify` + live X11 recaptures (`13d`, `13d2`, `13e`) ran after the 2-line QSS/mnemonic edit.
5. **Unreviewed translations:** All 22 Indian-language entries carry `"community-unreviewed"` status; secondary app screens still fall back to English.
6. **Optional packages verified in repos, not installed in offline VM:** `flatpak`, `sane-utils`, `simple-scan`, `xdg-desktop-portal`, `xdg-desktop-portal-gtk`, `orca`, `speech-dispatcher`, `ibus-m17n`, `fonts-noto-extra`, and `fonts-lohit-*`.
7. **Screenshots not separately captured:** `giri-files-native` new Permissions Editor `QDialog` and scrolled lower cards of `Date, Time & Language` / `Devices` (verified by compilation, `--verify`, and source inspection).
8. **HTTP APT mirrors in VM `/etc/apt/sources.list`:** Plain HTTP Debian mirrors remain in the test VM (GPG signature checks remain enforced).

---

## 26. M1.11 Handoff Scope (Security Audit & Public Beta Gate)

Before any Public Beta release or tag, M1.11 should execute:
1. Full **CI build & commit review** of the 110 dirty entries in `F:\giri-os-m1-10` (splitting logically or squashing cleanly with explicit owner authorization).
2. Fresh **Debian 12 ISO rebuild** incorporating the 23 new `giri-desktop.list.chroot` packages, `GiriBranding`, `productWelcome.png`, and official GRUB `"G"` mark.
3. Clean **BIOS and UEFI installation runs** in VirtualBox from the fresh ISO, verifying GRUB logo, Plymouth, LightDM, Calamares, First Boot (12 steps), live Flatpak/Portal/Orca/SANE availability, and post-install sudoers cleanliness.
4. **Physical hardware acceptance** on Intel HD Graphics 2000 (plus Wi-Fi, Bluetooth, audio, webcam, printer/scanner, NVIDIA advisory path, and Secure Boot).
5. **Native-speaker review** of all 22 Eighth Schedule Indian languages before upgrading `reviewStatus` from `"community-unreviewed"`.
6. Comprehensive **M1.11 security audit**, HTTPS APT mirror migration (where supported), and final Public Beta readiness decision.
7. Minor UI polish: tighten `Hardware & Drivers` status-key word wrap and table column widths at `1280×720`.

---

## 27. Final Verdict

**`CONDITIONAL PASS`** — Giri OS M1.10 delivers the complete native C17/C++20/Qt6 user-experience architecture, official branding consistency, 23-language foundation with RTL mirroring, Giri Store / Giri Updater separation with shared lock, Calamares config safety validation, Accessibility OOBE step, Release `-Werror` (`118/118`), CTest (`10/10`), ASan/UBSan (`10/10`), static checks (`4/4` `cppcheck`, `5/5` `shellcheck`), and verified live Debian 12 X11 screenshots (`01`–`16b`). Public Beta release remains gated on M1.11 (fresh ISO rebuild, clean BIOS/UEFI installs, physical hardware validation, runtime install of optional packages, and native-speaker translation review).

---

## 28. Official Identity

**Giri OS 0.1 Genesis** — *"A new way to experience computing."*  
Founder & Lead Architect: Abhinav Giri · https://giri-os.pages.dev

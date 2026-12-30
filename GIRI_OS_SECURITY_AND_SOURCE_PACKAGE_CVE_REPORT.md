# Giri OS — Security & Source-Package CVE Report

**Scan Date (UTC):** 2026-12-30  
**Scanner & Version:** `tools/giri-sbom-cve-scan.py` v1.1 (stdlib-only Python 3.15; CycloneDX 1.5 JSON output + built-in schema validator)  
**Database / Source:** `https://api.osv.dev/v1` (live read-only HTTPS OSV.dev Debian ecosystem feed) + official `deb.debian.org` `Packages.gz` indices (`main`, `contrib`, `non-free`, `non-free-firmware`) for binary→source mapping  
**Unit Tests:** `tests/test_sbom_cve_scan.py` — **`7/7 OK` (`0.054s`)** (zero network)  
**Evidence Directory:** `F:\GiriOS-M1.5-VM\Evidence\M1.11-CVE-Scan\`  
**Claim Disclaimer:** **Giri OS is NOT claimed to be vulnerability-free.** Thousands of 2026 upstream advisories carry Debian status `not yet assigned`, third-party packages are outside Debian OSV, and fresh `main` ISO SBOM scanning remains pending.

---

## 1. Why the Old Scan Was Fixed (Positive Controls)

| Control Query (`Debian:12`) | Matched Advisories | Finding |
| :--- | :---: | :--- |
| `libxml2` `2.9.14+dfsg-1.3~deb12u1` (known old vulnerable version) | **`40`** | **PASS** — confirms scanner detects known Debian CVEs |
| `libssl3` `3.0.11-1~deb12u2` (binary package name) | **`0`** | Proves binary-only scans silently miss library CVEs |
| `openssl` `3.0.11-1~deb12u2` (source package name) | **`67`** | Proves Debian source-package mapping is mandatory |

## 2. CycloneDX 1.5 SBOM & Source-Package Scan Summary

Both SBOMs passed built-in CycloneDX 1.5 schema validation (`bomFormat`, `specVersion: "1.5"`, `metadata.timestamp`, unique `bom-ref`, RFC-style `purl`, binary + source properties).

| Metric | Debian 12 (`bookworm`, `Debian:12`) | Debian 13 (`trixie`, `Debian:13`) |
| :--- | :---: | :---: |
| **Output CycloneDX 1.5 SBOM** | `debian12-cyclonedx-1.5.json` (`1.55 MB`) | `debian13-cyclonedx-1.5.json` (`1.92 MB`) |
| **Output OSV Scan JSON** | `debian12-source-osv-scan.json` (`2.23 MB`) | `debian13-source-osv-scan.json` |
| **Binary packages in input TSV** | `1,363` | `1,686` |
| **Mapped via Debian `Packages.gz`** | **`1,358`** (`801` unique source pkgs) | **`1,593`** (`990` unique source pkgs) |
| **Unmapped Debian binary packages** | `3` (superseded `linux-*-6.1.0-59-*`; `linux` `6.1.195-1` **was** still scanned via `linux-libc-dev`/`linux-kbuild-6.1`) | `91` (retained Bookworm/transitional libs left after `12 → 13` upgrade, e.g., `libapt-pkg6.0`, `libglib2.0-0`, `libavcodec59`, `imagemagick-6.q16`, `libfuse2`) |
| **Third-party packages separated** | `2` (`brave-browser 1.101.68`, `brave-keyring 1.20`) | `2` (`brave-browser 1.101.68`, `brave-keyring 1.20`) |
| **Old binary-only advisories matched** | `511` | `510` |
| **New source-package advisories matched** | **`2,837` (5.55× more)** | **`2,642` (5.18× more)** |
| **Advisory details fetched** | `2,837 / 2,837` (`11` transient timeouts → marked `needs_manual_review`) | `2,642 / 2,642` (`0` errors) |
| **Batch errors** | `0` | `0` |
| **`not_applicable` (`unimportant`)** | `490` | `420` |
| **`confirmed_applicable` (raw tool output)** | **`9`** (all **`low`**) | `27` (incl. `21` `libtdb1`/`samba` false positives — see §3!) |
| **`false_positive` (manual evidence triage)** | `0` | **`201` total `libtdb1`/`samba` advisories** (`2 high`, `3 medium`, `16 low`, `4 DSA`, `180` other) |
| **`needs_manual_review`** | `2,338` (`2,326 not yet assigned`, `12 unspecified`; `1,933` from 2026) | `2,195` (`2,190 not yet assigned`, `5 unspecified`; `1,912` from 2026; minus `180` `libtdb1` FPs) |
| **`no_reliable_advisory_mapping`** | `2` (`brave-browser`, `brave-keyring`) | `2` (`brave-browser`, `brave-keyring`) |
| **Real `DLA`/`DSA` security advisories** | **`DLA-5015-1`** (`imagemagick=8:6.9.11.60+dfsg-1.6+deb12u16`) | **`DSA-6738-1`** (`exim4=4.98.2-1+deb13u7`) |

*(Note: `fixed_by_version = 0` under raw OSV query matching because OSV already filters out advisories fixed at the queried version.)*

## 3. Documented False Positive: `libtdb1` → `samba` Version-String Mismatch (Debian 13)

- The legacy 3-column `debian13-sbom.tsv` did **not** record `${source:Version}`.
- Debian builds `libtdb1` from source package **`samba`**, giving `libtdb1` binary version **`2:1.4.13+samba4.22.11+dfsg-0+deb13u3`** (while the actual `samba` source version is **`2:4.22.11+dfsg-0+deb13u3`**).
- OSV compared `2:1.4.13+...` against Samba `3.x`/`4.1.x` fixed versions (`2:3.2.3-1`..`2:4.1.8+dfsg-1`), generating **201 false-positive advisories** — including ALL `2` `high` (`DEBIAN-CVE-2010-0728`, `DEBIAN-CVE-2010-2063`), ALL `3` `medium` (`DEBIAN-CVE-2008-3789`, `DEBIAN-CVE-2009-2948`, `DEBIAN-CVE-2010-0547`), `16` `low`, and **4 of 5 `DSA-*` IDs** (`DSA-6297-1`, `DSA-6401-1`, `DSA-6701-1`, `DSA-6719-1`).
- **Permanent fix already wired in `build-iso.yml` and `tools/giri-sbom-cve-scan.py --from-dpkg`:** Capture `${source:Package}` **and** `${source:Version}` via 6-column `dpkg-query` TSV so `samba` is queried with `2:4.22.11+dfsg-0+deb13u3` instead of `libtdb1`'s `2:1.4.13+...` binary version.

## 4. Real `confirmed_applicable` Advisories (After False-Positive Triage)

### Debian 12 (`9` total — **all `low`**, zero assigned `medium`/`high`/`critical`)
- `DEBIAN-CVE-2016-2568` (`policykit-1=122-3`, `pkexec --user nonpriv`)
- `DEBIAN-CVE-2016-2781` (`coreutils=9.1-1`, `chroot --userspec`)
- `DEBIAN-CVE-2017-7475`, `DEBIAN-CVE-2019-6461`, `DEBIAN-CVE-2019-6462` (`cairo=1.16.0-7`)
- `DEBIAN-CVE-2018-12928` (`linux=6.1.195-1`, `hfs_ext_read_extent`)
- `DEBIAN-CVE-2019-6988` (`openjpeg2=2.5.0-2+deb12u3`)
- `DEBIAN-CVE-2019-9543`, `DEBIAN-CVE-2019-9545` (`poppler=22.12.0-2+deb12u3`)
- **Actionable Debian LTS/Security advisory:** `DLA-5015-1` (`imagemagick`) — refresh via `apt-get upgrade` on next ISO build (do **not** pin/hack core Debian libs).

### Debian 13 (`6` total after excluding 21 `libtdb1`/`samba` FPs — **all `low`**)
- `DEBIAN-CVE-2016-2568` (`policykit-1=122-3` — **residual Bookworm package** left after upgrade; clean up superseded packages carefully after compatibility testing)
- `DEBIAN-CVE-2017-7475` (`cairo=1.18.4-1+b1`)
- `DEBIAN-CVE-2018-12928` (`linux=6.12.122-1`)
- `DEBIAN-CVE-2019-6988` (`openjpeg2=2.5.3-2.1~deb13u2`)
- `DEBIAN-CVE-2019-9543`, `DEBIAN-CVE-2019-9545` (`poppler=25.03.0-5+deb13u4`)
- **Actionable Debian Security advisory:** `DSA-6738-1` (`exim4=4.98.2-1+deb13u7`) — apply normal Debian security update before public release.

### Top Source Packages in `needs_manual_review` (Mostly 2026 `not yet assigned`)
- **Debian 12:** `linux` (`938`), `ffmpeg` (`293`), `openssh` (`70`), `libsoup2.4` (`59`), `sqlite3` (`56`), `pillow` (`53`), `vim` (`49`), `openexr` (`39`), `busybox` (`36`), `curl` (`36`).
- **Debian 13:** `linux` (`942`), `ffmpeg` (`78`), `openssh` (`71`), `sqlite3` (`54`), `pillow` (`50`), `libsoup2.4` (`47`), `curl` (`43`), `mbedtls` (`38`), `busybox` (`36`), `imagemagick` (`30`). *(Excludes `samba: 201` FP.)*

## 5. Scanner Errors, Blind Spots & Other Security Gates

- **11 transient OSV detail-fetch errors on Debian 12** (`DEBIAN-CVE-2026-157820..157835`, `ConnectionResetError` / `TimeoutError`); retained honestly as `needs_manual_review`. Retry with backoff can be added if needed.
- **Third-party packages (`brave-browser 1.101.68`, `brave-keyring 1.20`):** Outside Debian OSV; must be checked via Brave's vendor security release notes & kept updated via Brave's signed APT repo.
- **91 retained Bookworm/transitional libs on Debian 13:** Because legacy TSV only scanned against `Debian:13`, residual Bookworm-versioned packages need a `Debian:12` check (or `apt autoremove` audit after compatibility verification).
- **CodeQL C/C++ coverage:** Upgraded `.github/workflows/codeql.yml` from `build-mode: none` to **`build-mode: manual`** on `ubuntu-24.04` with Qt6/CMake/Ninja + `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` and real compilation. **Not yet executed** — awaits owner-approved commit/push. (`-DGIRI_WARNINGS_AS_ERRORS=OFF` applies only in CodeQL while `-Werror` stays strict in `native-build-test.yml` & `build-iso.yml`.)
- **Release signing:** Implementation complete in `ReleaseSecurity.{hpp,cpp}` + `tools/giri-sign-release.sh`; **production offline GPG key NOT provisioned (`BLOCKED`)**.
- **Inherent residual risks preserved honestly:** X11 lacks app screen/input isolation (`Wayland` deferred post-0.1); `emptyTrash()` `fdopendir`/`unlinkat` refactor deferred; Btrfs rollback unsupported (`RC=70`).

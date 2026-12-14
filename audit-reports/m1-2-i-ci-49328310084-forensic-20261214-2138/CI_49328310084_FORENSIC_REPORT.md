# Giri OS M1.2-I — CI Failure Forensic Investigation Report (Run `49328310084`)

**Mode:** Strictly Read-Only Investigation  
**Date:** 2026-12-14  
**Repository:** `abhinavgiri45/giri-os`  
**Branch:** `ci/m1-2-native-recovery-validation`  
**Commit:** `b90f81c250bb157bcb83aaec0d968094952a842d`  
**GitHub Actions Run:** `49328310084` (`workflow_dispatch`)  
**Run URL:** https://github.com/abhinavgiri45/giri-os/actions/runs/49328310084

---

## 1. Workflow & Commit Identity

- **Workflow:** `Native C/C++20 Phase 2 Build & Verification (Debian 12)` (`.github/workflows/native-build-test.yml`)
- **Container:** `debian:bookworm` on `ubuntu-latest` (`ubuntu-26.04`, kernel `7.0.0-1020-azure`)
- **GitHub CLI Auth:** Authenticated (`abhinavgiri45`, active keyring session)

---

## 2. All Job Results

| Job | Job ID | Result | Duration |
|---|---|---|---|
| `Debian 12 C17/C++20 Build & CTest` | `151790173178` | **FAILED** | `1m23s` |
| `Debian 12 Xvfb + Openbox + Picom Verification` | `151790172502` | **FAILED** | `1m18s` |

### Step Breakdown

- **Job `151790173178` (`Debian 12 C17/C++20 Build & CTest`):**
  - `Install Debian 12 Native Build & Test Dependencies` — **PASS**
  - `Checkout repository` — **PASS**
  - `Configure & Build Release-with-Debug-Info (-Wall -Wextra -Werror)` — **PASS** (`27/27` targets)
  - `Run Native CTest Suite` — **PASS** (`3/3` suites: `giri_test_girihw` `9/9` `0.03s`, `giri_test_girisys` `5/5` `0.06s`, `giri_test_giriglass` `3/3` `0.02s`)
  - `Run ASan/UBSan Build & Pure C17 Library Leak Check` — **FAILED** (exit code `8`)
  - `Execute & Structurally Validate giri-hw-native JSON Output` — **SKIPPED** (due to preceding failure)

- **Job `151790172502` (`Debian 12 Xvfb + Openbox + Picom Verification`):**
  - `Install X11, Openbox, Picom, Dunst & Qt6 Dependencies` — **PASS**
  - `Checkout repository` — **PASS**
  - `Build Native Targets` — **PASS**
  - `Run Xvfb + Openbox + Picom + Dunst + GiriGlassKit Verification` — **FAILED** (exit code `1`)
  - `Upload CI Verification Evidence Artifacts` — **PASS** (`20` files, `153,745` B, Artifact ID `16777160600`)

---

## 3. Relevant Error Excerpts

### Failure 1 — `Run ASan/UBSan Build & Pure C17 Library Leak Check` (Job `151790173178`)

```text
Kernel: 7.0.0-1020-azure | arch: x86_64 | GCC: 12
Host vm.mmap_rnd_bits: 32
setarch -R unavailable under container seccomp; running directly
=== ASan/UBSan CTest iteration 1/3 ===
1/2 Test #1: giri_test_girihw .................***Timeout   5.00 sec
2/2 Test #2: giri_test_girisys ................***Timeout   5.00 sec
...
AddressSanitizer:DEADLYSIGNAL
AddressSanitizer:DEADLYSIGNAL
...
0% tests passed, 2 tests failed out of 2
Total Test time (real) =  10.32 sec
The following tests FAILED:
      1 - giri_test_girihw (Timeout)
      2 - giri_test_girisys (Timeout)
##[error]Process completed with exit code 8.
```

### Failure 2 — `Run Xvfb + Openbox + Picom + Dunst + GiriGlassKit Verification` (Job `151790172502`)

Before failing, the step passed:
- `00-desktop-openbox-root.png`: `PNG_CHECK ... samples=129600 nonblack_pct=100.0 distinct=3`
- `03-compositor-solid-fallback.png` (XRender): `PNG_CHECK ... samples=58275 nonblack_pct=100.0 diff_pct=95.3 mean_luma=25.4 distinct=373`
- `GIRI_REQUIRE_X11_ARGB=1 ./build-ci/native/tests/giri_test_giriglass`: `[  PASSED  ] 3 tests.`
- `demo-glx-dark-x11.txt`: `GIRI_GLASS_WIN_ID=0x800006`, `GIRI_GLASS_WINDOW_ARGB=true`, `GIRI_GLASS_BADGE=FULL GLASS`, `GIRI_GLASS_READY=true`

Then `01-compositor-glx-glass-dark.png` failed pixel validation:
```text
ERROR: visual check failed for artifacts/ci-screenshots/01-compositor-glx-glass-dark.png (nonblack=100.0% < 10.0% or diff=0.0% < 40.0% or luma=96.6 < -1.0 or distinct=3 < 8)
PNG_CHECK file=artifacts/ci-screenshots/01-compositor-glx-glass-dark.png rect=1260x740+330+170 samples=58275 nonblack_pct=100.0 diff_pct=0.0 mean_luma=96.6 distinct=3 bg=#0EA5E9 hdr=#091124 l1=#091124 l4=#2563EB
##[error]Process completed with exit code 1.
```

---

## 4. Root Cause Analysis & Independence

### Failure 1 Root Cause — **CONFIRMED (High Confidence)**
- **Cause:** `ubuntu-26.04` host kernel `7.0.0-1020-azure` runs with `vm.mmap_rnd_bits = 32`, and the `debian:bookworm` container's default `seccomp` profile blocks `personality(ADDR_NO_RANDOMIZE)` (`setarch x86_64 -R unavailable under container seccomp`). As a result, GCC `12` (`libasan8`) binaries run with 32-bit ASLR entropy, colliding with ASan's static shadow mapping at startup and looping `AddressSanitizer:DEADLYSIGNAL` before any GTest test executes.
- **Responsible location:** `.github/workflows/native-build-test.yml` (`build-and-unit-test` container configuration / ASan step).

### Failure 2 Root Cause — **CONFIRMED FAILURE MECHANISM / PARTIAL HYPOTHESIS**
- **Confirmed:** Setting `glx-no-rebind-pixmap = false;` in `picom.conf` and waiting `250ms` in `demo/main.cpp` did **not** make Picom 9.1 `--experimental-backends` (`glx`) render `giri-glass-demo`'s ARGB client surface under `Xvfb` + `Mesa 22.3.6 llvmpipe`: `01-compositor-glx-glass-dark.png` (`38,672` B) shows only the outer geometric drop shadow and `0.0%` interior pixel difference (`diff_pct=0.0`, `distinct=3`) over the checkerboard backdrop. Meanwhile, `giri-glass-demo` itself is healthy (`GIRI_REQUIRE_X11_ARGB=1` passed `3/3`; XRender `03-compositor-solid-fallback.png` rendered `diff_pct=95.3%`, `distinct=373`).
- **Hypothesis (requires targeted diagnostic check):** In Picom 9.1 `--experimental-backends` (`glx`) on `Xvfb` `llvmpipe` (`drisw`, `glx_init ERROR: Failed to enable vsync.`, `Xlib: ignoring invalid extension event 161 / 146`), `use-damage = true` or `fading = true` prevents Picom from uploading/compositing Qt6's initial `ShmPutImage` damage on `glXBindTexImageEXT` when `MapNotify` and initial `Expose` occur without a subsequent XDamage event after Picom finishes binding.
- **Responsible location:** `system/skel/.config/picom/picom.conf` / `picom-modern.conf` (`use-damage` / `fading` interaction with Picom 9.1 `--experimental-backends` on `llvmpipe`) and/or `native/cpp/giri-glass/demo/main.cpp` post-map repaint/damage timing.

### Relationship Between Failures
- **Independent.** Failure 1 is a kernel ASLR / container `seccomp` / GCC 12 `libasan8` startup collision; Failure 2 is a Picom 9.1 GLX + `Xvfb` `llvmpipe` compositing defect.

---

## 5. Artifacts Available & Missing (`Artifact ID 16777160600`, `153,745` B)

- **Available (`20` files):** `00-desktop-openbox-root.png` (`33,158` B), `01-compositor-glx-glass-dark.png` (`38,672` B — shadow-only failure), `03-compositor-solid-fallback.png` (`158,509` B), `backdrop.log`, `compositor-fallback-status.txt`, `compositor-status.txt`, `demo-glx-dark-x11.txt`, `demo-rss.txt`, `demo-solid-x11.txt`, `dunst.log`, `glxinfo.optional.txt`, `openbox.log`, `picom-fallback.log`, `picom-glx.log`, `picom-version.txt`, `xprop-glx-dark.txt`, `xprop-solid.txt`, `xvfb.log`, `xwininfo-glx-dark.txt`, `xwininfo-solid.txt`.
- **Missing (due to exit after `01`):** `02-compositor-glx-glass-light.png`, `04-openbox-decorated-window.png`, `05-compositor-glx-modern-dark.png`, `06-compositor-glx-resize-move.png`, `07-compositor-recovery-fallback.png`, `08-desktop-shell-dock.png`, `09-desktop-shell-launcher.png`, `widget-grab-responsive-*.png`, `giri-session-recovery.log`, `picom-diagnostics.optional.txt`, `picom-glx-modern.log`.

---

## 6. Recommended Minimal Fixes (Not Implemented)

1. **ASan/UBSan (`build-and-unit-test`):** Add `options: --security-opt seccomp=unconfined` on the `debian:bookworm` container in `.github/workflows/native-build-test.yml` so `setarch x86_64 -R` can disable ASLR for GCC 12 `libasan8` (or build ASan binaries with `-no-pie` / newer GCC if `seccomp=unconfined` is undesired).
2. **Picom 9.1 GLX on `Xvfb llvmpipe`:** Test `--no-use-damage` (or `use-damage = false` / `fading = false` diagnostics in CI first, or forcing a post-`MapNotify` Qt `repaint()` + `XSync` after Picom binds the window) to confirm whether `use-damage = true` in Picom 9.1 `--experimental-backends` is skipping the initial `llvmpipe` texture upload.

---

## 7. Required Regression Tests After Fixes

1. Re-run `.github/workflows/native-build-test.yml` and confirm `Run ASan/UBSan Build & Pure C17 Library Leak Check` passes all `3/3` iterations (`14/14` subtests each, `setarch x86_64 -R` active).
2. Confirm `giri-hw-native --json` schema validation passes.
3. Confirm `GIRI_REQUIRE_X11_ARGB=1 ./build-ci/native/tests/giri_test_giriglass` passes `3/3`.
4. Confirm all visual captures `00–09` generate and pass `verify_png_visual` interior pixel-diff and luminance checks.

---

## 8. Read-Only Preservation Confirmation

No source files, configuration files, or Git state were modified during this forensic investigation:
- `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation`: `ci/m1-2-native-recovery-validation` @ `b90f81c250bb157bcb83aaec0d968094952a842d` (`0` staged, `0` modified; only this new report folder added under `audit-reports/`).
- `C:\Users\abhin\Desktop\giri-os`: `feature/genesis-stabilization` @ `1f9675c67584ab87087aa63ac19b59e033d1fc1c` — untouched.
- `C:\Users\abhin\AppData\Local\Temp\giri-os-p2-rec-1796793860`: detached `ac5d5b39ee554cf6145629d4e4455ed6f29aa8bc` (`11` dirty paths) — untouched.
- `C:\Users\abhin\AppData\Local\Temp\giri-os-wallpapers`: `feature/official-wallpaper-collection` @ `1f9675c67584ab87087aa63ac19b59e033d1fc1c` — untouched.

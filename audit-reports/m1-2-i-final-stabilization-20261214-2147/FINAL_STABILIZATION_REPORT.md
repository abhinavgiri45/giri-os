# Giri OS M1.2-I — Final Stabilization Investigation & Experiment Gate Report

**Date:** 2026-12-14  
**Worktree:** `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation`  
**Branch:** `ci/m1-2-native-recovery-validation`  
**HEAD Commit:** `b90f81c250bb157bcb83aaec0d968094952a842d`  
**Baseline CI Run:** `49328310084` (https://github.com/abhinavgiri45/giri-os/actions/runs/49328310084)  

---

## 1. Initial HEAD and Worktree State

- **Worktree Path:** `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation`
- **Branch:** `ci/m1-2-native-recovery-validation`
- **HEAD:** `b90f81c250bb157bcb83aaec0d968094952a842d`
- **Status Before Investigation:** Clean tracked tree (`0` staged, `0` modified tracked files; `?? audit-reports/` containing prior `m1-2-i-ci-49328310084-forensic-20261214-2138/`).
- **Baseline File SHA256 Hashes:**
  - `aa0432c009f30f54cd76d5358c2fba6424f283d4eb2b67c9e8e365b45efc01df` — `CMakeLists.txt`
  - `7726331fe49ff0db2bcfb0304bed919d1586cfb863b780677c79b1a2ae052538` — `native/cmake/CompilerWarnings.cmake`
  - `b8dc9bb75762785de7e146352590c65bb71ce43d54a2d755c899221bb32d3bba` — `native/tests/CMakeLists.txt`
  - `dac65474358d4edd7e54c301a0732aeede278fede93979b6a5ac5d1742f53fb` — `native/cpp/giri-glass/demo/main.cpp`
  - `b643467b8a05f92a53f6744e6a25fd98f49e5ec9fc6c4dc115c3a1757896daaa` — `system/skel/.config/picom/picom.conf`
  - `74b498b9238fb067773a3955411154884e1e2d8f63ba7dc503ed42f2c29eaadf` — `system/skel/.config/picom/picom-modern.conf`
  - `b43ae7a956bf59b7e52637d847f675108d75b881b14a0118b2e8819d3a7b0592` — `.github/workflows/native-build-test.yml`
- **Local Linux / Container Runtime Check:** `docker` unavailable (`False`); `wsl.exe -l -v` has no installed Linux distributions. No local Linux/Debian 12/Xvfb/Picom/GCC-12 ASan execution environment exists on this Windows host.

---

## 2. ASan Baseline & Controlled Experiment Status

- **Baseline Observed in CI Run `49328310084` (Job `151790173178`):**
  - `Kernel: 7.0.0-1020-azure | arch: x86_64 | GCC: 12`
  - `Host vm.mmap_rnd_bits: 32`
  - `setarch -R unavailable under container seccomp; running directly`
  - Both `giri_test_girihw` and `giri_test_girisys` timed out at `5.00 sec` printing `AddressSanitizer:DEADLYSIGNAL` before GTest initialized.
- **PIE Inspection (Static Source Review):**
  - `CMakeLists.txt:24` sets `set(CMAKE_POSITION_INDEPENDENT_CODE ON)` and Debian 12 Bookworm GCC 12 defaults to `--enable-default-pie`, confirming sanitizer test executables are built as PIE (`ET_DYN`).
  - Note: Even with `-no-pie` executables, shared-library mappings (`libc.so.6`, `libasan.so.8`) and heap/stack randomization under `vm.mmap_rnd_bits = 32` remain subject to ASLR shadow collisions until verified experimentally on Linux.
- **Controlled Experiment Execution (Non-PIE vs Baseline vs Repeated Runs):** **NOT RUN** (no local Linux/Docker/WSL environment; remote GitHub Actions commits/pushes/reruns prohibited).
- **Phase 4 Gate:** Because controlled Linux ASan experiments could not be executed locally, no speculative ASan or seccomp workflow changes were applied.

---

## 3. GLX Baseline & Controlled Experiment Status

- **Baseline Observed in CI Run `49328310084` (Job `151790172502`):**
  - `00-desktop-openbox-root.png` (`33,158` B): `distinct=3`, **PASS**.
  - `03-compositor-solid-fallback.png` (XRender): `158,509` B, `diff_pct=95.3`, `distinct=373`, **PASS**.
  - `GIRI_REQUIRE_X11_ARGB=1 ./build-ci/native/tests/giri_test_giriglass`: `3/3` passed.
  - `demo-glx-dark-x11.txt`: `GIRI_GLASS_WINDOW_ARGB=true`, `GIRI_GLASS_BADGE=FULL GLASS`, `GIRI_GLASS_READY=true`.
  - `01-compositor-glx-glass-dark.png` (`38,672` B): `verify_png_visual` **FAILED** (`diff_pct=0.0`, `distinct=3`); shadow visible around window bounds, client interior unrendered.
  - `picom-glx.log`: `[glx_init ERROR] Failed to enable vsync.` plus repeated `Xlib: ignoring invalid extension event 161` / `146`.
- **Controlled GLX Variants (`use-damage = false`, `fading = false`, both, Qt post-map repaint sync):** **NOT RUN** (no local Xvfb, Picom 9.1, or Mesa 22.3.6 `llvmpipe` environment on Windows; remote CI reruns prohibited).
- **Phase 4 Gate:** Because isolated single-variable GLX experiments could not run locally, no speculative `picom.conf`, `picom-modern.conf`, or Qt source edits were applied.

---

## 4. Confirmed Root Causes vs. Remaining Hypotheses

| Item | Status | Evidence Basis |
|---|---|---|
| ASan failure occurs pre-`main` under `Kernel: 7.0.0-1020-azure`, `vm.mmap_rnd_bits=32`, `GCC: 12`, with `setarch -R` blocked by container `seccomp` | **Confirmed** | Direct CI log output in Job `151790173178` (`49328310084`). |
| Whether `-no-pie` suffices without relaxing `seccomp` (`personality(ADDR_NO_RANDOMIZE)`) | **Hypothesis (Untested)** | Requires Linux/container experiment; `libasan.so.8` shared-object `mmap` still uses `mmap_rnd_bits=32`. |
| GLX failure under Picom 9.1 `--experimental-backends` + `Xvfb` + `llvmpipe` occurs after Qt reports `GIRI_GLASS_WINDOW_ARGB=true` and `GIRI_GLASS_READY=true`, while XRender succeeds (`diff_pct=95.3`) | **Confirmed** | Direct CI logs and PNG artifacts (`49328310084`). |
| Whether `use-damage = true`, `fading = true`, or post-map `ShmPutImage` damage timing causes the `diff_pct=0.0` GLX interior capture | **Hypothesis (Untested)** | Requires isolated Picom 9.1 / Xvfb A/B experiments (`use-damage = false`, `fading = false`, both, Qt repaint). |

---

## 5. Exact Files Changed

- **Source, config, workflow, and test files modified:** **None (`0` modified tracked files)**.
- **Report artifact added:**
  - `audit-reports/m1-2-i-final-stabilization-20261214-2147/FINAL_STABILIZATION_REPORT.md`

---

## 6. Exact Regression Tests and Results (Local vs. NOT RUN)

| Check | Result | Notes |
|---|---|---|
| `C:\msys64\usr\bin\sh.exe -n desktop/giri-space/session/giri-session` | **PASS** (`exit=0`) | Verified locally. |
| Python `yaml.safe_load` on `.github/workflows/native-build-test.yml` | **PASS** (`YAML parse OK`) | Verified locally. |
| `py -m unittest tests.test_giri_suite tests.test_graphics_and_boot_stabilization tests.test_phase1_welcome -v` | **PASS (`68/68` in `33.231s`)** | Verified locally on Windows. |
| CMake configure / Debian 12 native `-Werror` build / Normal CTest | **NOT RUN** (locally) | Passed in CI `49328310084` (`27/27`, `3/3` suites), no Debian 12 toolchain locally. |
| ASan/UBSan 3x controlled experiments & `-no-pie` test | **NOT RUN** | Requires Linux/Debian 12 container (`docker` & WSL unavailable locally; remote CI unauthorized). |
| Picom 9.1 GLX/Xvfb/llvmpipe controlled visual experiments (`01..09`) | **NOT RUN** | Requires Linux Xvfb + Picom 9.1 + Mesa `llvmpipe`. |

---

## 7. Existing Baseline Screenshot Evidence Paths (`49328310084`, Artifact ID `16777160600`)

- `C:\Users\abhin\.gemini\antigravity\brain\2c3a2295-0cc9-4bb2-8436-e996fc3279f4\scratch\ci-artifacts-49328310084\giri-os-phase2-bookworm-evidence\00-desktop-openbox-root.png` (`33,158` B — PASS)
- `C:\Users\abhin\.gemini\antigravity\brain\2c3a2295-0cc9-4bb2-8436-e996fc3279f4\scratch\ci-artifacts-49328310084\giri-os-phase2-bookworm-evidence\01-compositor-glx-glass-dark.png` (`38,672` B — FAIL, `diff_pct=0.0`, `distinct=3`, shadow only)
- `C:\Users\abhin\.gemini\antigravity\brain\2c3a2295-0cc9-4bb2-8436-e996fc3279f4\scratch\ci-artifacts-49328310084\giri-os-phase2-bookworm-evidence\03-compositor-solid-fallback.png` (`158,509` B — PASS, `diff_pct=95.3`, `distinct=373`)
- Captures `02`, `04–09`: Not generated in `49328310084` due to exit after `01`.

---

## 8. Security Implications

- Container security (`seccomp`) remains **unchanged**. If `-no-pie` fails controlled testing on kernel `7.0.0-1020-azure` (`vm.mmap_rnd_bits=32`), running `setarch -R` in CI would require explicit approval to use `--security-opt seccomp=unconfined` (which disables Docker's default syscall filter for that CI test job container — acceptable only as an isolated CI sanitizer workaround with explicit sign-off, never as a production default).
- Sanitizers, leak checks (`detect_leaks=1`), UBSan, and `-Werror` remain completely intact.

---

## 9. Remaining Limitations

1. **Blocked local Linux controlled experimentation:** No Docker daemon or WSL distribution exists on this Windows host, and remote CI edits/pushes/reruns are prohibited under the current authorization boundary.
2. **Both CI failures remain unresolved on `b90f81c`:** ASan/UBSan times out at startup (`exit code 8`) and GLX `01-compositor-glx-glass-dark.png` captures blank client interiors (`diff_pct=0.0`).
3. **Physical hardware & VM ISO boot:** Intel HD Graphics 2000 (`crocus`) and VirtualBox ISO boot remain untested.

---

## 10. Final Acceptance Recommendation

**Final Status:** **`NOT READY — FAILURE REMAINS`**

**Next Authorized Step Required:** Authorize either (a) installing/enabling a local Debian 12 Docker/WSL environment on this host to run Phase 2 and Phase 3 controlled experiments locally, or (b) diagnostic CI branches/runs on `ci/m1-2-native-recovery-validation` to execute the isolated ASan (`-no-pie` / `seccomp` comparison) and GLX (`use-damage = false`, `fading = false`, Qt post-map repaint) experiments before committing a verified minimal fix.

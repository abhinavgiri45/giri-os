# GIRI OS M1.2-I — Authorized CI Diagnostic Experiment Report

- **Milestone:** M1.2-I — Authorized CI Diagnostic Experiment Milestone (`DIAGNOSTIC ONLY`)
- **Generated:** 2026-12-14 22:02 IST
- **Repository:** `https://github.com/abhinavgiri45/giri-os`
- **Authorized Worktree:** `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation`
- **Authorized Branch:** `ci/m1-2-native-recovery-validation`
- **Starting HEAD (M1.2-I baseline):** `b90f81c250bb157bcb83aaec0d968094952a842d`
- **Diagnostic Commit #1:** `8d9d259a6be34c559c7a151ef5eb3bbdd6f84adc` (`ci: add isolated ASan and GLX diagnostic experiments`)
- **Ending HEAD (Diagnostic Commit #2):** `29bb792144454455f2b4bc958f5bf86a09a8afbe` (`ci: fix SIGPIPE and run full non-PIE CTest in ASan diagnostic job`, local == `origin/ci/m1-2-native-recovery-validation`)
- **Exact Files Changed Across M1.2-I Diagnostic Milestone:**
  - `.github/workflows/native-build-test.yml` ONLY (diagnostic jobs `diag-asan-experiments` and `diag-glx-experiments` gated on `workflow_dispatch` + `ci/m1-2-native-recovery-validation`)
  - **Zero** production C/C++ files modified.
  - **Zero** permanent `system/skel/.config/picom/*.conf` files modified.

---

## 1. GitHub Actions Diagnostic Runs & Artifact Links

| Run ID | Commit SHA | Trigger / Scope | Run URL | Job Results |
|---|---|---|---|---|
| `49334216854` | `8d9d259a6be34c559c7a151ef5eb3bbdd6f84adc` | `workflow_dispatch` | https://github.com/abhinavgiri45/giri-os/actions/runs/49334216854 | `diag-glx-experiments` completed all 6 GLX variants `A–E2`; `diag-asan-experiments` exited `141` (`SIGPIPE` on `gcc --version \| head -n1` under `set -euo pipefail`) before compiling binaries. |
| `49335112058` | `29bb792144454455f2b4bc958f5bf86a09a8afbe` | `workflow_dispatch` | https://github.com/abhinavgiri45/giri-os/actions/runs/49335112058 | `diag-asan-experiments` (`151814681651`) ran all 26 binary runs across Configs A, B, C + `ctest` on Config B; `diag-glx-experiments` (`151814681927`) re-confirmed all 6 GLX variants `A–E2`; normal baseline jobs (`151814681862`, `151814681235`) reproduced baseline ASan (`giri_test_girisys` `SEGFAULT`) and GLX failures. |

### Retrieved Artifact Bundles

- **Run `49334216854`:**
  - `giri-os-diag-glx-experiments` (Artifact ID `16781260888`, `263,197` B) -> `C:\Users\abhin\.gemini\antigravity\brain\2c3a2295-0cc9-4bb2-8436-e996fc3279f4\scratch\ci-artifacts-49334216854\giri-os-diag-glx-experiments\`
  - `giri-os-phase2-bookworm-evidence` (Artifact ID `16781285893`, `153,717` B)
  - `giri-os-diag-asan-experiments` (Artifact ID `16781105740`, `338` B — partial `env.txt` before SIGPIPE fix)
- **Run `49335112058`:**
  - `giri-os-diag-asan-experiments` (Artifact ID `16781376761`, `25,948` B) -> `C:\Users\abhin\.gemini\antigravity\brain\2c3a2295-0cc9-4bb2-8436-e996fc3279f4\scratch\ci-artifacts-49335112058\giri-os-diag-asan-experiments\`
  - `giri-os-diag-glx-experiments` (Artifact ID `16782016310`, `263,260` B) -> `C:\Users\abhin\.gemini\antigravity\brain\2c3a2295-0cc9-4bb2-8436-e996fc3279f4\scratch\ci-artifacts-49335112058\giri-os-diag-glx-experiments\`
  - `giri-os-phase2-bookworm-evidence` (Artifact ID `16781961245`, `769,708` B) -> `C:\Users\abhin\.gemini\antigravity\brain\2c3a2295-0cc9-4bb2-8436-e996fc3279f4\scratch\ci-artifacts-49335112058\giri-os-phase2-bookworm-evidence\`
  - Job logs downloaded to `C:\Users\abhin\.gemini\antigravity\brain\2c3a2295-0cc9-4bb2-8436-e996fc3279f4\scratch\ci-artifacts-49335112058\{diag-asan-job.log,diag-glx-job.log,normal-ctest-job.log}`.

---

## 2. Failure A — ASan/UBSan PIE vs Non-PIE Diagnostic Matrix (`Run 49335112058`, Job `151814681651`)

### Environment Observed (`env.txt` & `normal-ctest-job.log`)
- **Container OS:** `Debian GNU/Linux 12 (bookworm)`
- **Kernel (diag runner):** `7.0.0-1020-azure #21-Ubuntu SMP` (`x86_64`)
- **Kernel (normal CI runner `151814681862`):** `7.0.0-1018-aws` (`x86_64`)
- **Compiler / Runtime:** `gcc (Debian 12.2.0-14+deb12u1) 12.2.0`, `g++-12 12.2.0-14+deb12u1`, `libasan8 12.2.0-14+deb12u1`, `libc6 2.36-9+deb12u15`
- **ASLR State:** `vm.mmap_rnd_bits=32`, `kernel.randomize_va_space=2`, `setarch -R` unavailable under container `seccomp`.
- **Sanitizer Options Preserved:** `ASAN_OPTIONS=detect_leaks=1:abort_on_error=1:print_stats=0:verbosity=2` (and `:print_stats=1` in full CTest), `UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1`. Container `seccomp` and ASLR were NOT relaxed globally.

### ELF / PIE Inspection (`config-a-pie-elf.txt` vs `config-b-nopie-elf.txt`)
- **`config-a-pie` (`build-san-a`, baseline):**
  - `giri_test_girihw`: `ELF 64-bit LSB pie executable`, `Type: DYN`, `Entry point address: 0x74b90`
  - `giri_test_girisys`: `ELF 64-bit LSB pie executable`, `Type: DYN`, `Entry point address: 0x42c60`
- **`config-b-nopie` (`build-san-b`, `-DCMAKE_POSITION_INDEPENDENT_CODE=OFF -DCMAKE_C_FLAGS="-fno-pie" -DCMAKE_CXX_FLAGS="-fno-pie" -DCMAKE_EXE_LINKER_FLAGS="-no-pie"`):**
  - `giri_test_girihw`: `ELF 64-bit LSB executable`, `Type: EXEC`, `Entry point address: 0x40db80` (`dlpi_addr = 0x000000000000`)
  - `giri_test_girisys`: `ELF 64-bit LSB executable`, `Type: EXEC`, `Entry point address: 0x40dc50` (`dlpi_addr = 0x000000000000`)

### Experiment Matrix (`matrix.tsv`, 26 individual binary runs + CTest)

| Config | Target | Iterations | Pass / Total | Exit Codes | Pre-GTest vs GTest | Elapsed Range | Raw Log Lines Range |
|---|---|---:|---:|---|---|---|---|
| **A: Baseline PIE (`DYN`)** | `giri_test_girihw` | 3 | **3 / 3** | `0` | `gtest_started=yes` (9/9 GTest cases) | `57–60 ms` | `811` |
| **A: Baseline PIE (`DYN`)** | `giri_test_girisys` | 3 | **0 / 3** | **`124` (timeout 4s)** | **`gtest_started=no (failed pre-GTest)`** (`DEADLYSIGNAL` loop) | `4003 ms` | **`1,061,841–1,065,400`** |
| **B: Non-PIE (`EXEC`, `-fno-pie -no-pie`)** | `giri_test_girihw` | 5 | **5 / 5** | **`0`** | **`gtest_started=yes` (9/9 GTest cases)** | `57–64 ms` | `811` |
| **B: Non-PIE (`EXEC`, `-fno-pie -no-pie`)** | `giri_test_girisys` | 5 | **5 / 5** | **`0`** | **`gtest_started=yes` (5/5 GTest cases)** | `31–56 ms` | `351` |
| **C: PIE (`DYN`) + `ulimit -s unlimited`** | `giri_test_girihw` | 5 | **2 / 5** | `0` (x2), **`134` `SIGABRT`** (x3) | 2 yes, **3 pre-GTest** | `57–94 ms` | `311` (failures) / `811` |
| **C: PIE (`DYN`) + `ulimit -s unlimited`** | `giri_test_girisys` | 5 | **3 / 5** | `0` (x3), **`134` `SIGABRT`** (x1), **`124`** (x1) | 3 yes, **2 pre-GTest** | `31–4003 ms` | `466` (`134`) / `1,051,321` (`124`) |

- **Normal CI Baseline Sanity Check (`151814681862` on `7.0.0-1018-aws`):** Confirmed baseline PIE ASan build still failed `2 - giri_test_girisys (SEGFAULT)` with `***Exception: SegFault 0.05 sec` + `AddressSanitizer:DEADLYSIGNAL`.
- **Full CTest Verification on Config B (`config-b-ctest.log`):**
  - `ASAN_OPTIONS="detect_leaks=1:abort_on_error=1:print_stats=1"` / `UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"`
  - `ctest --test-dir build-san-b --output-on-failure --timeout 10`
  - `1/2 Test #1: giri_test_girihw ... Passed 0.06 sec` (9 unit tests)
  - `2/2 Test #2: giri_test_girisys ... Passed 0.03 sec` (5 unit tests)
  - **`100% tests passed, 0 tests failed out of 2` (`14/14` unit tests, `0.09 sec` total, zero memory leaks, zero UBSan errors).**

### Confirmed Root Cause (ASan)
1. **Confirmed NOT an application memory error:** Both C17 targets compile cleanly with `-Wall -Wextra -Wpedantic -Werror`, pass all 14 GTest cases in 31–64 ms with leak detection and UBSan enabled when compiled non-PIE (`EXEC`), and in Config A/C all failures occur **before `main()` / GoogleTest starts** inside `libasan8` early runtime initialization (`dlpi_name`/`RegisterGlobal`/interceptor setup -> infinite `AddressSanitizer:DEADLYSIGNAL` loop).
2. **Confirmed Kernel ASLR (`vm.mmap_rnd_bits=32` on kernel `7.0.0-*`) + PIE (`DYN`) / `libasan8` Shadow Collision:** Under `Type: DYN` (PIE), ASLR maps executable segments high (`0x5660...`, `0x5dbf...`, `0x6031...`), while high-entropy `vm.mmap_rnd_bits=32` collides with GCC 12 `libasan8` shadow memory / dynamic loader initialization (especially in `giri_test_girisys` with `libcap`/`libsystemd`/`libpulse`/`libXrandr`). Disabling stack-limit top-down mmap via `ulimit -s unlimited` (Config C) triggers legacy bottom-up `mmap` (`libasan.so.8` loaded at `0x05de7c29b000` / `0x0b980cf16000` directly inside x86_64 ASan's reserved shadow interval), increasing pre-GTest `SIGABRT` (`rc=134`) failure rate to 6/10.
3. **Confirmed Minimal Remediation Mechanism:** Compiling ONLY the ASan/UBSan CI target binaries as Non-PIE (`-DCMAKE_POSITION_INDEPENDENT_CODE=OFF -DCMAKE_C_FLAGS="-fno-pie" -DCMAKE_CXX_FLAGS="-fno-pie" -DCMAKE_EXE_LINKER_FLAGS="-no-pie"`) anchors the executable at standard `0x40dc50` (`Type: EXEC`, `dlpi_addr = 0x0`) while keeping kernel ASLR active on shared libraries (`0x7879...`/`0x7f89...`) and stack, container `seccomp` untouched, and ASan + LSan + UBSan 100% active. Resolved failures **10/10 runs (`0.03–0.06s`)**.

---

## 3. Failure B — GLX Rendering Isolated Variants (`Runs 49334216854` & `49335112058`)

All 6 isolated variants ran under Debian 12 Xvfb (`1920x1080x24`), `desktop_backdrop` (explicit cyan/blue/navy `64x64` tiles), Picom 9.1 (`picom.conf` with `--experimental-backends` + Dual-Kawase blur unless modified by the variant), and `giri_glass_demo --dark`, capturing `1260x740+330+170` (`58,275` interior pixels).

### Experiment Matrix (Identical Results Across Both Independent CI Runs `49334216854` & `49335112058`)

| Variant | Isolated Modification | `_NET_WM_CM_S0` | `WINDOW_ARGB` / Badge | Capture Size | `verify_png_visual` Result | Client Interior Rendered? |
|---|---|---|---|---|---|---|
| **A: `var-a-baseline`** | Unmodified `picom.conf` + normal show | `0x600004` | `true` (`d=32, alpha=8`) / `FULL GLASS` | `38,672` B | **`vrc=1`**, `diff_pct=0.0`, `distinct=3`, `mean_luma=96.6`, `hdr=#091124`, `l1=#091124` | **NO** (drop shadow drawn outside window, client interior invisible) |
| **B: `var-b-no-damage`** | `use-damage = false` only | `0x600004` | `true` (`d=32, alpha=8`) / `FULL GLASS` | `38,672` B | **`vrc=1`**, `diff_pct=0.0`, `distinct=3`, `mean_luma=96.6`, `hdr=#091124`, `l1=#091124` | **NO** |
| **C: `var-c-no-fading`** | `fading = false` only | `0x600004` | `true` (`d=32, alpha=8`) / `FULL GLASS` | `38,672` B | **`vrc=1`**, `diff_pct=0.0`, `distinct=3`, `mean_luma=96.6`, `hdr=#091124`, `l1=#091124` | **NO** |
| **D: `var-d-no-damage-no-fading`** | `use-damage = false` + `fading = false` | `0x600004` | `true` (`d=32, alpha=8`) / `FULL GLASS` | `38,672` B | **`vrc=1`**, `diff_pct=0.0`, `distinct=3`, `mean_luma=96.6`, `hdr=#091124`, `l1=#091124` | **NO** |
| **E1: `var-e1-baseline-expose`** | Unmodified `picom.conf` + post-map `XClearArea(..., True)` `Expose` | `0x600004` | `true` (`d=32, alpha=8`) / `FULL GLASS` | `38,672` B | **`vrc=1`**, `diff_pct=0.0`, `distinct=3`, `mean_luma=96.6`, `hdr=#091124`, `l1=#091124` | **NO** |
| **E2: `var-e2-baseline-nudge`** | Unmodified `picom.conf` + post-map `XMoveResizeWindow` `1281x780 -> 1280x780` | `0x600004` | `true` (`d=32, alpha=8`) / `FULL GLASS` | `226,617` B (`49334216854`) / `226,693` B (`49335112058`) | **`vrc=0`**, **`diff_pct=92.0`**, **`distinct=754`**, `mean_luma=44.0`, `hdr=#0D1526`, `l1=#0C1423` | **YES — full dark translucent blurred glass + badge** |

### Pixel & Blur Verification on `glx-var-e2-baseline-nudge.png` (`1920x1080`)
- **Outer drop shadow proof (present even in failed baseline `var-a`):** At `(1604, 500)` (4 px right of the `1280x780+320+160` window edge), raw backdrop `00-backdrop.png` is `(9, 17, 36)` while `var-a` and `var-e2` both composite to `(8, 15, 31)`, proving Picom tracks the window geometry and shadow layer before the interior renders.
- **Blur & translucency proof (`49335112058` captures across sharp `64x64` checker boundary at `x=508..516`):**
  - Raw `00-backdrop.png` (`y=180` / `y=880`): sharp 1-pixel step `[(14, 165, 233), (14, 165, 233), (9, 17, 36), (9, 17, 36), (9, 17, 36)]`.
  - `glx-var-e2-baseline-nudge.png` (`y=180` & `y=880` translucent glass border): smooth blurred gradient `[(14, 60, 90), (14, 49, 75), (13, 40, 63), (13, 29, 50), (13, 22, 40)]`.
  - `glx-var-e2-baseline-nudge.png` (`y=915` blue-to-cyan transition): `[(21, 47, 98), (19, 52, 97), (18, 56, 97), (16, 61, 97), (15, 64, 97)]`.
  - Visual inspection of `glx-var-e2-baseline-nudge.png` confirms rendered header text, `FULL GLASS` badge, `Window ARGB: yes (d=32)` telemetry, translucent midnight-navy glass panels, rounded corners, and smooth blurred backdrop bleed-through.
- **Picom log notes:** Both `picom-var-a-baseline.log` and `picom-var-e2-baseline-nudge.log` record `[glx_init ERROR] Failed to enable vsync.` and `Xlib: ignoring invalid extension event 161` under Xvfb/Mesa `llvmpipe` (expected because Xvfb has no hardware vblank/swap-control; `picom.conf` already sets `vsync = false;`).

### Confirmed Root Cause (GLX Rendering) & Disproved Hypotheses
1. **Disproved hypotheses:** Neither `use-damage` (`var-b`), nor Picom `fading` (`var-c` / `var-d`), nor missing X11 `Expose` (`var-e1`) caused the invisible client interior. Disabling `use-damage` and/or `fading` or sending `XClearArea` `Expose` left the client interior **0.0% changed** (`38,672` B shadow-only).
2. **Confirmed root cause:** On Picom 9.1 `--experimental-backends` with GLX + Mesa 22.3.6 `llvmpipe` over Xvfb, Picom binds the initial pre-mapped ARGB window pixmap before Qt6's initial backingstore/GLX-texture upload is synchronized across `XCompositeNameWindowPixmap`, leaving the client texture empty while still rendering the outer drop shadow (`diff_pct=0.0`). Triggering a post-map `ConfigureNotify` / geometry resize (`1281x780 -> 1280x780` in `var-e2`) forces `XCompositeNameWindowPixmap` reallocation and Qt6 backingstore resize repaint without changing any `picom.conf` blur, opacity, shadow, damage, or fading setting (`diff_pct=92.0`, `distinct=754`, Dual-Kawase blur verified).

---

## 4. Remaining Uncertainties

1. **Pre-GTest `giri_test_girisys` PIE difference:** `config-a-pie` failed 3/3 on `giri_test_girisys` while passing 3/3 on `giri_test_girihw` (whereas `config-c` with `ulimit -s unlimited` failed 3/5 on `giri_test_girihw` and 2/5 on `giri_test_girisys`). Exact virtual address threshold inside `libasan8` / `ld-linux` on Azure/AWS `7.0.0-*` kernels (`vm.mmap_rnd_bits=32`) was not single-stepped in `gdb`; however, `-fno-pie -no-pie` (`Type: EXEC`) eliminated the collision 10/10 times across binaries and 2/2 CTest targets (`14/14` unit tests).
2. **Qt-native post-map sync vs WM resize:** `var-e2` triggered the resize via an external X11 `XMoveResizeWindow` (`1281x780 -> 1280x780`). A minimal production fix inside `GlassWindow::showEvent` (e.g., `QTimer::singleShot` 1 px resize-and-restore or backingstore sync on X11 when `!shouldRenderOpaqueFallback()`) must be verified to emit the exact same X11 `ConfigureNotify` / pixmap rebind cleanly across both Dark and Light glass windows, Dock, and Launcher.
3. **Physical Intel HD Graphics 2000 hardware:** Not tested on bare metal; CI used Xvfb + Mesa `llvmpipe` only.

---

## 5. Recommended Minimal Production Fixes (NOT YET IMPLEMENTED)

1. **Sanitizer CI build (`.github/workflows/native-build-test.yml` ONLY):**
   - Pass `-DCMAKE_POSITION_INDEPENDENT_CODE=OFF -DCMAKE_C_FLAGS="-fno-pie" -DCMAKE_CXX_FLAGS="-fno-pie" -DCMAKE_EXE_LINKER_FLAGS="-no-pie"` to the ASan/UBSan `cmake` configure step in `.github/workflows/native-build-test.yml`.
   - Keep `detect_leaks=1:abort_on_error=1`, `UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1`, 3x iterations, `seccomp` intact, and `--timeout 10`. Do NOT disable sanitizers, do NOT weaken assertions, and do NOT modify production C/C++ flags (`RelWithDebInfo` remains default PIE).
2. **GLX Initial Backingstore/Pixmap Sync (`native/cpp/giri-glass/src/GlassWindow.cpp` + verification script if needed):**
   - Preserve `picom.conf`, `picom-modern.conf`, Dual-Kawase blur, fading, shadows, rounded corners, and `intel_legacy` XRender fallback completely intact.
   - Inside `GlassWindow::showEvent` (only once after first show when running on X11 with `compositorActive()` and `!shouldRenderOpaqueFallback()`), schedule a minimal queued post-map resize nudge (`width()+1 -> width()` or Qt backingstore sync verified under X11) OR verify if both `GlassWindow` instances (Dark, Light, Resize) and overlays (Dock/Launcher) render 100% cleanly under `picom.conf`.
3. **Remove temporary diagnostic jobs (`diag-asan-experiments`, `diag-glx-experiments`)** from `.github/workflows/native-build-test.yml` alongside the production fix commit so CI runs cleanly on normal workflows.

---

## 6. Required Regression Tests Before Final M1.2-I Acceptance

1. Release-with-Debug-Info CMake build (`-Wall -Wextra -Werror`, all 27 targets) passing on Debian 12.
2. Normal CTest suite (`17/17` tests) passing on Debian 12.
3. Non-PIE ASan/UBSan build (`detect_leaks=1`, `UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1`) passing `14/14` C17/unit tests across repeated iterations (0 DEADLYSIGNAL, 0 leaks, 0 UBSan errors).
4. Hardware JSON command & schema validation passing.
5. X11 compositor selection & full `00–09` visual capture matrix passing (`diff_pct` & interior checks green for Dark Glass GLX, Light Glass GLX, XRender fallback, Openbox-decorated fallback, modern GLX profile, resize/move repaint, compositor kill+recovery, Giri Space Dock, Launcher overlay) with visual artifact inspection.
6. Local Python unit tests (`tests/test_graphics_and_boot_stabilization.py` 19/19+) + YAML validation.
7. Explicit hardware/VM caveat retained for Intel HD Graphics 2000 & VirtualBox ISO boot if not physically executed.

---

## 7. Worktree Isolation & Preservation Audit (Verified Post-CI)

| Worktree Path | Branch | HEAD Commit | Status Count | Integrity Verdict |
|---|---|---|---|---|
| `C:\Users\abhin\Desktop\giri-os` (Protected Main) | `feature/genesis-stabilization` | `1f9675c67584ab87087aa63ac19b59e033d1fc1c` | `196` | **UNTOUCHED / PRESERVED** |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-p2-rec-1796793860` (Protected Recovery) | detached | `ac5d5b39ee554cf6145629d4e4455ed6f29aa8bc` | `11` (`girihw`, `girisys`, `native/tests/`, `native/c/common/`) | **UNTOUCHED / PRESERVED** |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-wallpapers` (Protected Wallpaper) | `feature/official-wallpaper-collection` | `1f9675c67584ab87087aa63ac19b59e033d1fc1c` | `49` | **UNTOUCHED / PRESERVED** |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation` (Authorized Validation) | `ci/m1-2-native-recovery-validation` | `29bb792144454455f2b4bc958f5bf86a09a8afbe` | `1` (`?? audit-reports/` + clean tracked) | **ISOLATED DIAGNOSTIC ONLY** |

---

## 8. Final Verdict

**`DIAGNOSTIC CAUSE CONFIRMED — READY FOR FIX IMPLEMENTATION`**

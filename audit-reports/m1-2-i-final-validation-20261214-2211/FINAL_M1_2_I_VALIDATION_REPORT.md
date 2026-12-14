# GIRI OS M1.2-I — Final Implementation & Full Regression Validation Report

- **Milestone:** M1.2-I — Final Fix Implementation & Full Regression Validation
- **Generated:** 2026-12-14 22:11 IST
- **Repository:** `https://github.com/abhinavgiri45/giri-os`
- **Authorized Worktree:** `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation`
- **Authorized Branch:** `ci/m1-2-native-recovery-validation`
- **Starting HEAD (pre-fix M1.2-I diagnostic state):** `29bb792144454455f2b4bc958f5bf86a09a8afbe`
- **M1.2-I Pre-Diagnostic Baseline HEAD:** `b90f81c250bb157bcb83aaec0d968094952a842d`
- **Final Implementation Commit & Remote SHA:** `685424c6d39291c48b5039a093fa43e72173b5c9` (`fix: stabilize sanitizer and GLX glass validation`, local == `origin/ci/m1-2-native-recovery-validation`)
- **Final Acceptance Verdict:** **`NOT ACCEPTED — REQUIRED VALIDATION FAILED`** *(Fix A ASan/UBSan and Fix B `GlassWindow` GLX synchronization both passed 100% of their Debian 12 CI gates; permanent CI visual job `151822910201` failed downstream at Step 8 `08-desktop-shell-dock.png` in untouched `giri_space.py`, leaving `09-desktop-shell-launcher.png` and Step 9 `07-compositor-recovery-fallback.png` unexecuted.)*

---

## 1. Preserved Diagnostic Evidence & Git Commit Chain

| Commit / Run | Purpose | Status / Links |
|---|---|---|
| `8d9d259a6be34c559c7a151ef5eb3bbdd6f84adc` | Initial isolated diagnostic jobs | Run [`49334216854`](https://github.com/abhinavgiri45/giri-os/actions/runs/49334216854) (`diag-glx-experiments` Artifact ID `16781260888`; `var-e2` passed `diff_pct=92.0`, `distinct=754`) |
| `29bb792144454455f2b4bc958f5bf86a09a8afbe` | Fixed `SIGPIPE` + added Config B non-PIE CTest | Run [`49335112058`](https://github.com/abhinavgiri45/giri-os/actions/runs/49335112058) (`diag-asan-experiments` ID `16781376761` passed Config B 10/10 + `14/14` CTest; `diag-glx-experiments` ID `16782016310` re-confirmed `var-e2`) |
| `685424c6d39291c48b5039a093fa43e72173b5c9` | Permanent Fix A + Fix B + diagnostic job removal | Run [`49337406517`](https://github.com/abhinavgiri45/giri-os/actions/runs/49337406517) (`giri-os-phase2-bookworm-evidence` Artifact ID `16780074007`, `1,959,748` B) |

- Preserved diagnostic report: `audit-reports/m1-2-i-diagnostic-experiments-20261214-2202/DIAGNOSTIC_EXPERIMENT_REPORT.md`
- Preserved downloaded diagnostic artifacts:
  - `C:\Users\abhin\.gemini\antigravity\brain\2c3a2295-0cc9-4bb2-8436-e996fc3279f4\scratch\ci-artifacts-49334216854\`
  - `C:\Users\abhin\.gemini\antigravity\brain\2c3a2295-0cc9-4bb2-8436-e996fc3279f4\scratch\ci-artifacts-49335112058\`

---

## 2. Exact Implementation Changes (`685424c6d39291c48b5039a093fa43e72173b5c9`)

Net change vs `29bb792144454455f2b4bc958f5bf86a09a8afbe`: **3 files changed, +106 insertions / -463 deletions** (net vs pre-diagnostic `b90f81c250bb157bcb83aaec0d968094952a842d`: **+106 / -10**):

1. **Fix A — Scoped Non-PIE Sanitizer Build & Diagnostic Job Cleanup (`.github/workflows/native-build-test.yml`):**
   - Scoped `-DCMAKE_POSITION_INDEPENDENT_CODE=OFF -DCMAKE_C_FLAGS="-fno-pie" -DCMAKE_CXX_FLAGS="-fno-pie" -DCMAKE_EXE_LINKER_FLAGS="-no-pie"` strictly to the `build-san` ASan/UBSan CMake configure step (leaving `build-native` RelWithDebInfo, `build-ci`, and project CMakeLists defaults unchanged).
   - Added explicit ELF verification (`readelf -h "$tbin" | grep -q 'Type:[[:space:]]*EXEC'`) for `giri_test_girihw` and `giri_test_girisys`.
   - Removed the unavailable `setarch -R` fallback prefix while preserving `ASAN_OPTIONS="detect_leaks=1:abort_on_error=1:print_stats=0"`, `UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"`, strict `--timeout 5`, and 3 repeated CTest iterations.
   - Removed temporary diagnostic jobs `diag-asan-experiments` and `diag-glx-experiments` cleanly.

2. **Fix B — One-Shot Post-Map GLX Synchronization (`native/cpp/giri-glass/include/giriglass/GlassWindow.hpp`, `native/cpp/giri-glass/src/GlassWindow.cpp`):**
   - Added `WId m_glxSyncedWinId{0}`, `bool m_glxSyncScheduled{false}`, `syncX11Connection()`, `scheduleGlxPostMapSync()`, and `changeEvent(QEvent*)` override (resetting tracking if native `WA_WState_Created` is destroyed/recreated).
   - On non-spontaneous `showEvent` when `QX11Application` (`GIRI_HAVE_XCB`) is active and `!shouldRenderOpaqueFallback()`, `scheduleGlxPostMapSync()` schedules a one-shot `QTimer::singleShot(45, this, ...)` resize nudge (`width()+1`, or `-1` if at `maximumWidth()`) + XCB sync (`xcb_flush` + `xcb_get_input_focus_reply`), followed by a one-shot restore (`origSize` if unchanged by WM/user, `+ syncX11Connection()`).
   - Preserves ARGB detection/telemetry, Dual-Kawase blur, glass opacity/corners, and `SolidFallback` / `intel_legacy` XRender paths untouched.

---

## 3. GitHub Actions Run `49337406517` Results

- **Run URL:** https://github.com/abhinavgiri45/giri-os/actions/runs/49337406517
- **Commit:** `685424c6d39291c48b5039a093fa43e72173b5c9`
- **Downloaded Artifacts (`16780074007`, `1,959,748` B):** `C:\Users\abhin\.gemini\antigravity\brain\2c3a2295-0cc9-4bb2-8436-e996fc3279f4\scratch\ci-artifacts-49337406517\giri-os-phase2-bookworm-evidence\`
- **Downloaded Job Logs:** `C:\Users\abhin\.gemini\antigravity\brain\2c3a2295-0cc9-4bb2-8436-e996fc3279f4\scratch\ci-artifacts-49337406517\{ctest-asan-job.log,xvfb-visual-job.log}`

### Job 1: `Debian 12 C17/C++20 Build & CTest` (`ID 151822910798`) — **PASSED (`57s`)**
- **RelWithDebInfo build (`-Wall -Wextra -Werror`, 27 targets):** PASS
- **Normal CTest Suite:** **3/3 targets (`17/17` tests: `giri_test_girihw` 9, `giri_test_girisys` 5, `giri_test_giriglass` 3) PASSED in `0.05 sec`**
- **ASan/UBSan Non-PIE Check (`7.0.0-1020-azure`, `GCC 12`, `vm.mmap_rnd_bits=32`, `detect_leaks=1`):**
  - Confirmed `Type: EXEC` on `giri_test_girihw` and `giri_test_girisys`.
  - Iteration 1/3: `2/2` targets (`14/14` unit tests) **PASSED** (`0.21 sec`)
  - Iteration 2/3: `2/2` targets (`14/14` unit tests) **PASSED** (`0.40 sec`)
  - Iteration 3/3: `2/2` targets (`14/14` unit tests) **PASSED** (`0.30 sec`)
  - Zero `DEADLYSIGNAL`, zero leaks, zero UBSan findings.
- **Hardware JSON Validation (`giri-hw-native --json` + `jq`):** PASS (`"tier": "full"`, `"prefers_classic": false`)

### Job 2: `Debian 12 Xvfb + Openbox + Picom Verification` (`ID 151822910201`) — **FAILED AT STEP 8 (`1m20s`)**

| Check / Capture | Profile / Mode | Metrics & Verification Output | Outcome |
|---|---|---|---|
| `00-desktop-openbox-root.png` | Xvfb + Openbox + backdrop | `rect=1920x1080+0+0`, `nonblack=100.0%`, `distinct=3` | **PASS** |
| `03-compositor-solid-fallback.png` | XRender (`picom-fallback.conf`, PID `8532`, `_NET_WM_CM_S0=0x600004`) | `diff_pct=95.3`, `mean_luma=25.4`, `distinct=373`, `WINDOW_ARGB=false`, `BADGE=SOLID FALLBACK` | **PASS** |
| `GIRI_REQUIRE_X11_ARGB=1 giri_test_giriglass` | GLX (`picom.conf`, PID `8587`, `_NET_WM_CM_S0=0x600004`) | `3/3` tests from `2` suites (`56 ms`) | **PASS** |
| `01-compositor-glx-glass-dark.png` | GLX (`picom.conf`, dark `--tier full`) | `diff_pct=92.0`, `mean_luma=44.0`, `distinct=755`, `hdr=#0D1526`, `l1=#0C1423`, `l4=#111827`, `WINDOW_ARGB=true (d=32)`, `BADGE=FULL GLASS` | **PASS** |
| `06-compositor-glx-resize-move.png` | GLX (`x11_win_ctrl` `120,80,960,640`) | Main `diff_pct=93.5`, `distinct=643`; moved region vs `01`: `diff_pct=86.3`, `distinct=171` | **PASS** |
| `02-compositor-glx-glass-light.png` | GLX (`picom.conf`, light `--tier full`) | `diff_pct=100.0`, `mean_luma=225.0`, `distinct=540`, `hdr=#C8CCD2`, `l1=#E4E7ED`, `l4=#FFFFFF`, `WINDOW_ARGB=true (d=32)` | **PASS** |
| `04-openbox-decorated-window.png` | GLX (`picom.conf`, `--decorated`) | `diff_pct=97.4`, `mean_luma=25.9`, `distinct=403`, `OPAQUE_FALLBACK=true` | **PASS** |
| `widget-grab-responsive-*.png` (5 viewports) | `800x600`, `1024x768`, `1280x720`, `1366x768`, `1920x1080` | All 5 PNG files non-empty & exact dimensions | **PASS** |
| `05-compositor-glx-modern-dark.png` | GLX Modern (`picom-modern.conf`, `blur-strength=4`, PID `8849`) | `diff_pct=99.2`, `mean_luma=44.0`, `distinct=713`, `hdr=#0E2842`, `l1=#0C1D30`, `l4=#111827`, `WINDOW_ARGB=true (d=32)` | **PASS** |
| `08-desktop-shell-dock.png` | `giri_space.py --profile modern` under `picom-modern.conf` | **`verify_png_visual` FAIL (`exit 1`)**: `rect=440x46+740+1014`, `diff_pct=0.0`, `mean_luma=103.6`, `distinct=3`, `hdr=#0EA5E9`, `l1=#0EA5E9`, `l4=#2563EB` (`37,687` B). Visual inspection confirms Openbox frame titlebar (`y=0..21`) rendered while Tkinter client interior (`y=22..1080`) was completely blank/transparent over `desktop_backdrop`. | **FAIL** |
| `09-desktop-shell-launcher.png` | Launcher overlay under `picom-modern.conf` | **NOT RUN** (aborted at `08`) | **NOT RUN** |
| `07-compositor-recovery-fallback.png` | Step 9 `giri-session` GLX-to-XRender recovery | **NOT RUN** (aborted at `08`) | **NOT RUN** |

---

## 4. Local Validation Results (Windows Host)
- `yaml.safe_load` on `.github/workflows/native-build-test.yml`: **PASS** (`YAML_OK`)
- `py -m unittest discover -s tests -v`: **68 / 68 PASSED** in `28.005s` (`test_giri_suite`: 37, `test_graphics_and_boot_stabilization`: 19, `test_phase1_welcome`: 12)
- Local `cmake`, `ninja`, `bash`: not installed on Windows host (**NOT RUN** locally; CMake/CTest/Xvfb/Picom/ASan verified remotely on Debian 12 containers).
- Physical Intel HD Graphics 2000 & VirtualBox ISO boot: **NOT RUN** (Xvfb + Mesa `llvmpipe` only).

---

## 5. Independent Review Findings & Remaining Limitations

1. **ASan & `GlassWindow` Fixes Verified Clean:** Diff contains zero global `-no-pie` leakage, zero sanitizer/LSan/UBSan weakening, zero timer/resize recursion in `GlassWindow` (`WA_WState_Created` & `winId()` guarded), and verified translucent frosted Dark/Light glass + Dual-Kawase blur + resize/move + XRender fallback across all 5 `GlassWindow` captures (`01`–`06`) and all 5 offscreen grabs.
2. **Newly Exposed Blocking Defect Outside Fix A/B Scope (`08-desktop-shell-dock.png`):** Now that `01`–`06` pass and CI reaches Step 8 for the first time, `desktop/giri-space/shell/giri_space.py` (`tk.Tk` root window) exhibits an uncomposited/invisible client interior (`diff_pct=0.0`, `distinct=3`, Openbox frame drawn at `y=0..21`) under `picom --experimental-backends --config picom-modern.conf` in Xvfb/Mesa `llvmpipe`. Because modifying `giri_space.py` is outside the authorized M1.2-I Fix A/Fix B files and lacks isolated diagnostic verification on Tkinter, it was left untouched and reported honestly.
3. **Hardware & Unreached Steps:** `09-desktop-shell-launcher.png`, Step 9 `07-compositor-recovery-fallback.png`, Intel HD 2000 bare-metal GLX/crocus, and VirtualBox ISO boot remain unverified in run `49337406517`.

---

## 6. Protected Worktree Preservation Verification (Post-Push / Post-CI)

| Worktree | Branch | HEAD Commit | Status Count | State |
|---|---|---|---|---|
| `C:\Users\abhin\Desktop\giri-os` (Main) | `feature/genesis-stabilization` | `1f9675c67584ab87087aa63ac19b59e033d1fc1c` | `196` | **UNTOUCHED / PRESERVED** |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-p2-rec-1796793860` (Recovery) | detached | `ac5d5b39ee554cf6145629d4e4455ed6f29aa8bc` | `11` | **UNTOUCHED / PRESERVED** |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-wallpapers` (Wallpapers) | `feature/official-wallpaper-collection` | `1f9675c67584ab87087aa63ac19b59e033d1fc1c` | `49` | **UNTOUCHED / PRESERVED** |
| `C:\Users\abhin\AppData\Local\Temp\giri-os-ci-m1-2-validation` (Validation) | `ci/m1-2-native-recovery-validation` | `685424c6d39291c48b5039a093fa43e72173b5c9` | `1` (`?? audit-reports/`) | **CLEAN TRACKED TREE** |

---

## 7. Final Acceptance Recommendation

**`NOT ACCEPTED — REQUIRED VALIDATION FAILED`**

Fix A (non-PIE ASan/UBSan) and Fix B (`GlassWindow` post-map GLX sync) resolved every previously failing native/Qt6 gate (`Debian 12 C17/C++20 Build & CTest` green, plus `01`–`06` visual captures green). However, permanent workflow job `Debian 12 Xvfb + Openbox + Picom Verification` exited `1` downstream at Step 8 (`08-desktop-shell-dock.png`) on `giri_space.py`, leaving `09-desktop-shell-launcher.png` and Step 9 (`07-compositor-recovery-fallback.png`) unexecuted. Separate authorization is recommended to diagnose and resolve the `giri_space.py` (`tk.Tk`) rendering failure under `picom-modern.conf` (`--experimental-backends`) before M1.2-I acceptance.

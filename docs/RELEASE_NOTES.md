# NoExcuse __TAG__ (`noexcuse-fg`) — Pure Optimization Patch (22× Faster Live Hot-Swap, `pass190` & CPU Hot-Path Polish)

> [!NOTE]
> **Optimization Patch (`__TAG__`):** Pure performance & polish release on top of **`v1.5.5` Stable** — zero new features, **zero shader pack rebuild** when upgrading from `v1.5.4` or `v1.5.5`!
> - **22× Faster First RDNA 2 Live Hot-Swap (`994.5 ms → ~43–45 ms`):** Replaced plain `memcpy` reads from Write-Combined (`UPLOAD`) memory with SSE4.1 `MOVNTDQA` streaming loads (`copyFromWriteCombined`), eliminated the `5.83 MB` WC readback, and added a 256 KB static FP16→FP32 LUT + branchless `quantSymI8()` — dropping INT8 arena quantization from **`~670 ms` → `~32–34 ms`** (`~20×` faster).
> - **Optimized `pass190` (`2×–6×` on RDNA 2/3/4) & `pass152_scaled`:** Hoisted flow-dimension reciprocals to SGPRs, reduced `sampleMaskWeights` live VGPR pressure (`20 → 5`), added coherent softmax dead-branch texture-fetch skipping (`w[i] <= 1e-4f`), and skipped 3 guaranteed no-op odd dispatches (`pass179/181/183`) on RDNA 2 `BALANCED`/`FAST`.
> - **Zero-Hitch CPU / UX Hot Paths:** Replaced per-pass `std::lower_bound` (`191×/frame`) with an `O(1)` 512-slot L1d-resident PSO hash table (`~8 KB`), throttled menu-closed hotkey polling to `60 Hz` (`4×–10×` fewer kernel syscalls), relaxed fast-path CL hook atomics, and debounced `.ini` disk writes (`350 ms`, with guaranteed flush on SwapChain destroy & DLL detach) to eliminate rapid-keypress disk hitches.
> - **HDR 1000-nit Accuracy Verified:** Full DXIL audit of stock AMD `pass0/152/190` vs `pass0_scaled/pass152_scaled/pass190_t50` confirmed 100% identical PQ constants (`0.08 dB` / `0.01 dB` INT8 vs FP16 ceiling) and bit-exact PSNR across all 5 RDNA 2 modes.
> **Upgrading from `v1.5.4` or `v1.5.5`:** **Zero shader rebuild required** — just replace the DLL (or run `install_game.bat`).
> **Upgrading from `v1.5.3` or earlier:** Run **`install_game.bat`** (or `setup_shaders.bat` once) to compile the shader packs automatically.

> [!CAUTION]
> **Single-Player Only — Anti-Cheat Warning:** Do NOT use this project in online or multiplayer games protected by Anti-Cheat (EAC, BattlEye, Ricochet, Vanguard, VAC, etc.).

> [!IMPORTANT]
> **Zero Proprietary Binaries / Local Shader Generation:** No AMD DLLs, neural weights, or derived shaders are included in this repository or its release archives; the wrapper DLL is compiled from source on GitHub Actions and audited via `objdump -p` for zero MinGW/pthread runtime dependencies. On **RDNA 4** *(not yet tested on physical RX 9000 hardware)*, no local shader packs are used. On **RDNA 3/3.5 & RDNA 2**, local shader packs (`rdna3_island.bin`, `rdna2_shaders.bin`, `rdna2_int8_shaders.bin`, `rdna2_int8_static_shaders.bin`) are compiled locally on your PC from your own official AMD FSR 4.0.2 (`4.0.2.4555`, `~28.3 MB`) DLL.

## What's New in __TAG__ (vs `v1.5.4` Stable)

### 1. Zero-Restart Live Profile & Scale Hot-Swapping on RDNA 2
- **Switch Profiles Live In-Game (`0` Restarts):** Press `Home` → `↑` to focus the top-right profile button on RDNA 2:
  - **`←` / `→`** switches live across **`NATIVE` · `QUALITY` · `BALANCED` · `FAST`** on the very next frame and saves immediately to `rdna3_mlfg.ini`.
  - **`Enter` / `Space`** while on **`FAST`** live-toggles between **`FAST 75%`** and **`FAST 50%`** (`NeuralScale=75/50`).
  - **Left-Click** cycles all 5 states (`NATIVE → QUALITY → BALANCED → FAST 75% → FAST 50%`) live.
- **Lazy, Zero-Overhead Architecture:**
  - **Lazy Multi-Profile PSO Cache:** Only the active profile's PSOs are compiled at startup (`0 MB` extra startup RAM). First switch to another profile takes `~5.3–7.0 ms` from the driver shader cache; every subsequent switch is **`0.0 ms`**.
  - **Lazy Weight-Arena GPU Sync:** All RDNA 2 contexts reserve the `16.6 MB` weight arena up front (`0 MB` extra VRAM when starting in INT8; `+5.4 MB` if starting in `NATIVE`). Switching between FP16 and INT8 uploads only the `5.44 MB` INT8 tail via `CopyBufferRegion` (`<0.1 ms` with `NON_PIXEL_SHADER_RESOURCE ↔ COPY_DEST` barrier).
  - **Verified on BOTH Direct & Async Compute Queues (`allowAsyncWorkloads=true`):** 7-step live hot-swap sequence (`NATIVE → QUALITY → BALANCED → FAST 75 → FAST 50 → FAST 75 → NATIVE → FAST 50`) + `ResizeBuffers(1600×900)` passes with **`devRem=0x00000000`**.
  - **Context-Recreate Sync:** Changing in-game resolution/graphics settings preserves the live-selected profile across `ffxDestroyContext` / `ffxCreateContext`.

### 2. New 4-Profile RDNA 2 Ladder + `FAST` Scaled-Neural Engine (`75%` & `50%`)
- **4 Clean Profiles** (`RDNA2Int8=0/1/2/3`):
  - **`NATIVE` (`0`, Default):** FP16 SW-WMMA (`100%` res, stock AMD `pass0/152/190`).
  - **`QUALITY` (`1`):** Dynamic INT8 DP4A (`100%` res, stock AMD `pass0/152/190`).
  - **`BALANCED` (`2`):** Hybrid Static + Dynamic INT8 (`100%` res, stock AMD `pass0/152/190`).
  - **`FAST` (`3`, Recommended):** Hybrid INT8 on a **`75%`** (default ≤1440p) or **`50%`** (default 4K) internal neural grid (`pass0..pass189`) feeding **100% full-resolution `pass190` synthesis** with 100% full-resolution game depth & motion vectors (`splat0/splat1`), reusing `rdna2_int8_static_shaders.bin` with **zero shader pack rebuild**.
- **Sidecar Scaled I/O PSOs (`psoPass0Scaled` / `psoPass152Scaled` / `psoPass190Scaled`):**
  - Scaled I/O shaders are compiled as sidecar PSOs and swapped in **only** when `75%` or `50%` scale is active.
  - All `100%` profiles (`NATIVE`, `QUALITY`, `BALANCED`) execute **100% unmodified stock AMD `pass0`, `pass152`, and `pass190`**, restoring bit-exact `v1.5.4` SDR/Night/HDR PSNR (`49.32 dB` SDR / `49.74 dB` Night / `48.77 dB` HDR 1000-nit).
- **RDNA 3 / RDNA 4 UX Unchanged:** Keeps a single clean **`NATIVE`** button in `[Home]` (power users can still set `NeuralScale=75` or `50` in `rdna3_mlfg.ini` for RDNA 3/3.5 APUs).

## Physical RX 6800 1440p Benchmarks (*Cyberpunk 2077*, `2560×1440 @ 240 Hz`)

*Test setup: AMD Radeon RX 6800, FSR 4 Balanced (`59%`), `RT=OFF`, `Async=ON`, `Anti-Lag 2=0x0C`.*

| Profile | `2×` MLFG GPU (vs `NATIVE`) | `2×` Out FPS & Jitter | `4×` MLFG GPU / Out FPS | `6×` MLFG GPU / Out FPS | `DFG AUTO` @ 240 Hz |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **`NATIVE`** (`0`) | `7.14 ms` (`1.00×`) | `143.3 FPS` (`71.7` base) | `7.30 ms` | `7.55 ms` | `211.2 FPS` (`107.9` 1% Low · `0.34 ms` jitter) |
| **`QUALITY`** (`1`) | **`5.76 ms`** (`-19.7%`, `1.24×`) | `150.3 FPS` | — | — | **`219.2 FPS`** (`137.6` 1% Low · `0.30 ms` jitter) |
| **`BALANCED`** (`2`) | **`4.36 ms`** (`-38.9%`, `1.64×`) | `169.1 FPS` (`84.5` base) | **`4.98 ms`** | **`5.26 ms`** | `218.3 FPS` (`127.7` 1% Low · `0.35 ms` jitter) |
| **`FAST 75%`** (`3`) | **`3.30 ms`** (**`-53.8%`**, `2.16×`) | **`207.4 FPS`** (`103.7` base · **`0.22 ms`**) | **`3.90 ms`** / **`311.2 FPS`** (`0.17 ms`) | **`4.43 ms`** / **`340.7 FPS`** | **`224.5 FPS`** (**`172.5` 1% Low `+59.9%`** · **`0.16 ms`**) |
| **`FAST 50%`** (`3`) | **`2.81 ms`** (**`-60.6%`**, `2.54×`) | **`244.7 FPS`** (`122.4` base · **`0.20 ms`**) | **`3.35 ms`** | **`4.15 ms`** / **`398.1 FPS`** (`241.5` 1% Low) | Visually verified live at `99% GPU` (`2.98–3.01 ms` MLFG) |

*Note: `MLFG_2X` on RX 6800 follows `≈ 2.28 ms (non-scalable dispatch/pass190 floor) + 2.08 ms × scale²` (`4.36 ms @ 100%`, `3.30 ms @ 75%`, `2.81 ms @ 50%`).*

### Live Fixed-Scene 5-Mode Hot-Swap Verification (`v1.5.5` on Physical RX 6800)
*Same stationary camera frame in Cyberpunk 2077 (`2560×1440`, FSR 4 Quality `67%`, `2×`, `VRR=OFF`, `Async=ON`, `HUDLess=YES`, `Anti-Lag 2=0x0C`, `94–99% GPU`):*

| Live Profile (Zero Restart) | Base FPS (`ms`) | Out FPS (`ms`) | `MLFG` GPU (`ms`) | Net Gain vs `NATIVE` |
| :--- | :---: | :---: | :---: | :---: |
| **`NATIVE (SW-WMMA)`** | `62.9` (`15.9 ms`) | `125.8` (`8.0 ms`) | `7.73 ms` | Baseline |
| **`QUALITY (INT8 DYN)`** | `66.7` (`15.0 ms`) | `133.5` (`7.5 ms`) | `6.00 ms` | **`-22.4%` MLFG** · `+6.1%` FPS |
| **`BALANCED (INT8 HYB)`** | `69.0–69.4` (`14.0–14.5 ms`) | `138.0–138.7` (`7.2 ms`) | `5.06–5.78 ms` | **`-25%`–`-35%` MLFG** · `+9.7%` FPS |
| **`FAST (75% INT8)`** | `72.6` (`13.8 ms`) | `145.1` (`6.8 ms`) | `4.28 ms` | **`-44.6%` MLFG** · **`+15.3%` FPS** |
| **`FAST (50% INT8)`** | **`77.0`** (`13.0 ms`) | **`154.0`** (`6.5 ms`) | **`3.06–3.19 ms`** | **`-60.4%` MLFG (`2.53×`)** · **`+22.4%` FPS** |

*Session stress test: **110+ live hot-swaps** (`5.7 / 6.3 ms` first warm PSO compile, `0.0 ms` all subsequent switches), `97,463` total presents, `18,314` MFG bursts, `21,838` Anti-Lag 2 tags, `0` errors, flat `5570–5572 MB` VRAM (`0 MB` drift), `3× = 229.1 FPS` (`0.20 ms` jitter), `4× = 249.8 FPS` (`0.16 ms` jitter).*

## PSNR & Sustained GPU Timing Verification (RX 7800 XT, `2560×1440`, `__TAG__`)

### A) 4-Scene OOD OutRGB PSNR vs RDNA 3 HW-WMMA Reference (`ood_psnr.exe`)
| Profile | Normal SDR | OOD Night | OOD HDR 1000-nit | OOD FastMotion |
| :--- | :---: | :---: | :---: | :---: |
| **`RDNA2 NATIVE`** (`100%`, stock AMD I/O) | **`49.32 dB`** (`52.51` SM) | **`49.74 dB`** (`49.68` SM) | **`48.77 dB`** (`44.05` SM) | `24.49 dB` |
| **`RDNA2 QUALITY`** (`100%`, stock AMD I/O) | **`41.00 dB`** (`39.90` SM) | **`41.54 dB`** (`33.73` SM) | **`38.99 dB`** (`30.74` SM) | `20.16 dB` |
| **`RDNA2 BALANCED`** (`100%`, stock AMD I/O) | **`30.04 dB`** (`24.44` SM) | **`33.20 dB`** (`26.05` SM) | **`33.84 dB`** (`27.10` SM) | `16.40 dB` |
| **`RDNA2 FAST 75%`** (`75%` sidecar + 100% `pass190`) | `25.98 dB` | `26.73 dB` | `19.84 dB` | `8.32 dB` |
| **`RDNA2 FAST 50%`** (`50%` sidecar + 100% `pass190`) | `26.40 dB` | `24.61 dB` | `19.02 dB` | `9.46 dB` |

### B) 3-Scene Ground-Truth PSNR + Sustained 1440p GPU Timing (`bench_scale_vs_fsr31.exe`, RX 7800 XT, `hooks=0`)
| Profile | Sustained `FG_ONLY` (1440p) | Scene 0 (Pan+Fence) | Scene 1 (FastPan) | Scene 2 (Complex) |
| :--- | :---: | :---: | :---: | :---: |
| **`RDNA3 NATIVE`** (`100%`) | `1.36 ms` | `28.46 dB` | `9.97 dB` | `33.55 dB` |
| **`RDNA2 NATIVE`** (`100%`) | `2.24 ms` (`1.00×`) | `28.46 dB` | `9.97 dB` | `33.50 dB` |
| **`RDNA2 QUALITY`** (`100%`) | `2.11 ms` (`-5.8%`) | `28.60 dB` | `9.96 dB` | `33.67 dB` |
| **`RDNA2 BALANCED`** (`100%`) | `2.04 ms` (`-8.9%`) | `28.44 dB` | `10.53 dB` | `34.73 dB` |
| **`RDNA2 FAST 75%`** (`75%`) | **`1.57 ms`** (**`-29.9%`**) | **`32.80 dB`** | `7.52 dB` | **`35.17 dB`** |
| **`RDNA2 FAST 50%`** (`50%`) | **`1.21 ms`** (**`-46.0%`**) | **`32.66 dB`** | **`25.07 dB`** | `29.89 dB` |

*Measured metrics: PSNR, MAE, and `ID3D12QueryHeap` GPU timestamps. SSIM/FLIP, temporal stability, and per-tile PSNR are not yet measured.*

## Quick Installation
1. Extract `__ZIPNAME__` to any folder (e.g. `C:\RDNA-MLFG\`).
2. Double-click **`install_game.bat`** (or drag & drop your game folder onto it):
   - **Step 1 (Automatic once per PC):** Existing `v1.5.4` shader packs are reused automatically with **zero rebuild**. On fresh PCs, skips shader compilation on **RDNA 4**, and auto-scans Steam, Epic Games, GOG, XboxGames, and Downloads/Desktop (`.dll` & AMD SDK `.zip`) on **RDNA 3/3.5 & RDNA 2**.
   - **Step 2:** Select your game folder to install the proxy DLL and `rdna3_mlfg.ini`.
3. Launch the game, enable FSR Frame Generation, and press **`Home`** to configure `DFG / 2×–6×`, `VRR CAP`, or switch **`NATIVE / QUALITY / BALANCED / FAST [75% ↔ 50%]`** live on RDNA 2 with zero restart!

## Checksums (SHA-256) & VirusTotal
```text
__ZIPHASH__  __ZIPNAME__
__DLLHASH__  amd_fidelityfx_framegeneration_dx12.dll
```
- **VirusTotal (`__ZIPNAME__`)**: https://www.virustotal.com/gui/file/__ZIPHASH__
- **VirusTotal (`amd_fidelityfx_framegeneration_dx12.dll`)**: https://www.virustotal.com/gui/file/__DLLHASH__
*(Automatically populated and submitted during the GitHub Actions release build.)*

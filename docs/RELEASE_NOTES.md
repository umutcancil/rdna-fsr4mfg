# __TAG__ — RDNA 2 DP4A INT8 Profiles (`NATIVE / BALANCED / FAST`), RDNA 3 `pass145` Fix, Interactive Profile Switcher & DFG Backoff Preview

> [!NOTE]
> **Preview Pre-Release (`__TAG__`)**: Builds on `v1.5.4-preview.2` with a **2-stage guided `install_game.bat` flow** (runs global FSR 4.0.2 & shader setup automatically first when needed, expands auto-scan to Steam / Epic / GOG / XboxGames / Downloads `.zip`, shows a clear popup warning with direct official AMD FidelityFX SDK link & `.zip` support if 4.0.2 isn't found, and skips shader compilation on RDNA 4), plus all `preview.2` fixes (**RDNA 2 `NATIVE / BALANCED / FAST`**, **hybrid `FAST` HDR/FastMotion fix**, **RDNA 3 `pass115/117/145` Wave32 fix**, `[Home]` profile switcher, rewritten 8ch `pass154`, and DFG `dvfs-probe` backoff).
> **Upgrading from `v1.5.4-preview.2`:** No shader rebuild needed — your existing `v1.5.4-preview.2` shader packs are reused automatically!
> **Help us finalize `v1.5.4` Stable:** Please test on **RX 6000 / RX 7000 / RX 9000**, press **`Home -> COLLECT LOG [ENTER]`** (writes `mlfg_log_*.txt`) or **`[F7]`** (writes `rdna_mlfg_bench_YYYYMMDD_HHMMSS.csv` + `_report.txt`, and `rdna_mlfg_benchmark_report.txt` on exit), and attach logs in [Issues](https://github.com/versodv/rdna-fsr4mfg/issues).

> [!CAUTION]
> **Single-Player Only — Anti-Cheat Warning**: Do NOT use this project in online or multiplayer games protected by Anti-Cheat (EAC, BattlEye, Ricochet, Vanguard, VAC, etc.).

> [!IMPORTANT]
> **Zero Proprietary Binaries / Local Shader Generation**: No AMD DLLs, neural weights, or derived shaders are included in this repository or its release archives; the wrapper DLL is compiled from source on GitHub Actions and audited via `objdump -p` for zero MinGW/pthread runtime dependencies. On **RDNA 4** *(not yet tested on physical RX 9000 hardware)*, no local shader packs are used. On **RDNA 3/3.5 & RDNA 2**, local shader packs (`rdna3_island.bin`, `rdna2_shaders.bin`, `rdna2_int8_shaders.bin`, `rdna2_int8_static_shaders.bin`) are compiled locally on your PC by `setup_shaders.bat` from your own official AMD FSR 4.0.2 (`4.0.2.4555`, `~28.3 MB`) DLL.
> **Upgrading from `v1.5.4-preview` (v1) or `v1.5.3`:** Re-run **`setup_shaders.bat`** once (or let `install_game.bat` trigger it automatically) to compile the updated **`__TAG__`** shader packs.

## What's New in __TAG__

### 1. RDNA 2 (RX 6000) DP4A INT8 Profiles — `NATIVE` · `BALANCED` · `FAST`
- **Three Opt-In RDNA 2 Profiles** (switchable in-game via the top-right `[Home]` button or `RDNA2Int8=0/1/2` in `rdna3_mlfg.ini`; default remains **`NATIVE`** FP16):
  - **`NATIVE` (`RDNA2Int8=0`, Default):** Deterministic FP16 SW-WMMA (`0` INT8 / `93` FP16 passes). Includes rewritten 8ch `pass154` and 32-wide `pass61/90/145`.
  - **`BALANCED` (`RDNA2Int8=1`):** Dynamic INT8 DP4A (`19` dynamic INT8 / `74` FP16 passes) with per-row/per-pixel live scaling. Measured on RX 7800 XT vs `NATIVE`: `41.28 dB` SDR, `42.15 dB` Night, `39.05 dB` HDR 1000-nit, `21.04 dB` FastMotion OutRGB.
  - **`FAST` (`RDNA2Int8=2`):** Hybrid Static + Dynamic INT8 DP4A (`49` static INT8 + `6` dynamic INT8 / `35` FP16 / `3` no-op odd passes). Keeps `pass22/24`, `FN48-down (158..164)`, and `pass166` in FP16 and runs `FN64 (168..176)` + `pass186` in Dynamic INT8 to eliminate HDR/FastMotion clipping, while running the pyramid (`Res192/128/96/48`, upsamples, planar convs) and `FN48-up (178..184)` in Pure-`int32` Static INT8 with 0-BC LDS.
- **Performance Measurements (Clear Baseline vs Preview Separation):**
  - **Earlier `int8b` Baseline — Measured on RX 6800 (1440p, Cyberpunk 2077, FSR 4 Balanced, Async=ON, Anti-Lag 2):** MLFG GPU time `7.46 ms` (`NATIVE`) → `6.25 ms` (`BALANCED`, `-16.2%`) → `4.87 ms` (`FAST` 4×, `-34.7%`) / `4.20 ms` (`FAST` 2×); 4× Base FPS `53.9 → 60.1 FPS` (`215.5 → 240.5 Out FPS`).
  - **`__TAG__` on RX 6800 (1440p, Cyberpunk 2077, FSR 4 Balanced, Async=ON, Anti-Lag 2, `VRR=OFF`, `FAST`):** Measured MLFG GPU time `4.36 ms` (`2×`, jitter `0.63 ms`) · `4.82 ms` (`3×`, jitter `0.43 ms`) · `4.98 ms` (`4×`, jitter `0.34 ms`, `69.5 → 278.5 FPS` session avg) · `5.11 ms` (`5×`, jitter `0.51 ms`) · `5.26 ms` (`6×`, jitter `0.56 ms`, `55.4 → 330.2 FPS` session avg); `145,104` presents, `0` errors. *(Note: `__TAG__` RX 6800 measurements for `NATIVE`, `BALANCED`, and `VRR=AUTO` `DFG` are still pending.)*
  - **`__TAG__` Synthetic 1440p Dispatch — Measured on RX 7800 XT (`profile_rdna2`, median of 3 runs):** `RDNA 3 HW-WMMA`: `1.59 ms` (`1.24–1.65 ms`) | `RDNA 2 NATIVE`: `2.08 ms` | `RDNA 2 BALANCED`: `2.00 ms` | `RDNA 2 FAST`: `1.98 ms`. *(Note: RDNA 3 dual-issue FP16 narrows FP16-vs-INT8 delta on RX 7800 XT compared to RDNA 2 hardware.)*
- **Hybrid `FAST` Quality Fixes (Measured on RX 7800 XT, `2560×1440`):**
  - Fixed `FN48_BCF` `QuantClamp` NaN bug on Night scenes (`0` NaNs).
  - Moved `pass22/24`, `FN48-down (158..164)`, and `pass166` to FP16 and `FN64 (168..176)` to Dynamic INT8 → HDR 1000-nit Softmax improved **`9.27 → 27.45 dB`** (`+18.18 dB`, MAE `-93%`) and FastMotion OutRGB improved **`11.08 → 16.49 dB`** (`+5.41 dB`, MAE `-53%`).
- **RAM-Cached INT8 Weight Arena:** Quantized INT8 weights are cached in system RAM after first context creation so menu/resolution recreations drop from `~635 ms → ~1.5 ms`.

### 2. RDNA 3 / 3.5 (`RX 7000`) `pass115/117/145` Wave32 Lane-Padding Fix
- Fixed an RDNA 3 Wave32 lane-layout mismatch in `pass145` (and padding-channel zeroing in `pass115/117/145`) where 4 real output channels were inadvertently zeroed on GFX11.
- Measured on RX 7800 XT (`2560×1440`, RDNA 3 HW-WMMA vs RDNA 2 FP16 NATIVE): OutRGB improved from `29.82 → 49.32 dB` (SDR, `+19.5 dB`), `30.69 → 49.74 dB` (Night, `+19.1 dB`), `26.65 → 48.77 dB` (HDR 1000-nit, `+22.1 dB`), and `12.22 → 24.49 dB` (FastMotion, `+12.3 dB`), with no GPU-time regression (`1.59 ms` median).

### 3. New Interactive Top-Right Profile Button in `[Home]` Overlay
- Replaces the static header arch text with a right-aligned interactive profile button:
  - **RDNA 4 / RDNA 3:** Displays **`NATIVE`** (focusing or clicking reveals **`NATIVE (RDNA4 FP8)`** / **`NATIVE (RDNA3 FP16)`**).
  - **RDNA 2:** Displays **`NATIVE`**, **`BALANCED`**, or **`FAST`**. Press **`↑`** from `MODE` (or left-click when cursor is free) to reveal the technical backend (**`NATIVE (SW-WMMA)`** / **`BALANCED (INT8 DYN)`** / **`FAST (INT8 STATIC)`**) and cycle profiles with `Enter` / `Space` / `←` / `→` or click.
- Switching profiles on RDNA 2 saves `RDNA2Int8` immediately to `rdna3_mlfg.ini` and displays an amber **`! RESTART GAME TO APPLY: ... !`** notice until you restart the game or switch back.

### 4. DFG (`2×–6×`) `dvfs-probe` Backoff Update
- Added asymmetric probe backoff (`12s → 36s → 90s`), a `25s` bounce window, `2.5s` sustained light-scene backoff reset, `downMargin = 1.06`, and removed optimistic GPU utilization subtraction to address multiplier oscillation observed on RX 6800 under VRR-capped / GPU-heavy scenes.
- **Status:** Fix implemented; before/after verification on physical RX 6800 hardware is pending.

### 5. RDNA 2 FP16 Core Optimizations (Benefits All Profiles `0 / 1 / 2`)
- **`pass154`:** Rewritten as a 2-wave parallel-IC, 5-barrier, 0-BC LDS kernel skipping zero-weighted padding channels → **`-21.7%` GPU dispatch time** (`~1.28×` speedup, measured on RX 7800 XT; isolated pass accuracy `64.77 dB` SDR / `58.93 dB` FastMotion).
- **`pass61`, `pass90`, `pass145`:** Replaced the last 3 heavy 16-wide `decomp_swm` passes with 32-wide Scalar-SMEM FP16 (`NATIVE/BALANCED`) and Pure-INT32 Static INT8 (`FAST`) kernels.
- **Note on `NATIVE` Output vs `v1.5.3`:** Due to FP32 accumulation-order changes in the rewritten `pass154` and `pass61/90/145`, `NATIVE` output is deterministic (bit-exact run-to-run) but not bit-exact to `v1.5.3` (measured on RX 7800 XT: `57.99 dB` SDR, `59.31 dB` Night, `56.83 dB` HDR 1000-nit, `37.20 dB` FastMotion OutRGB vs `v1.5.3`).

## 4-Scene Quality Verification (RX 7800 XT, `2560×1440`, `__TAG__`)

*Measured metrics: PSNR, MAE, and max absolute error (`ood_psnr.exe`). SSIM/FLIP, temporal stability, and per-tile PSNR: not measured.*

### A) vs RDNA 2 FP16 `NATIVE` (`RDNA2Int8=0`, bit-exact deterministic)
| Scene | `BALANCED` (`RDNA2Int8=1`) OutRGB / Softmax | `FAST` (`RDNA2Int8=2`) OutRGB / Softmax |
| :--- | :---: | :---: |
| **Normal SDR** | `41.28 dB` (MAE `0.0005`) / `39.92 dB` | `30.07 dB` (MAE `0.0036`) / `24.44 dB` |
| **OOD Night** | `42.15 dB` (MAE `0.0002`) / `33.83 dB` | `33.15 dB` (MAE `0.0010`) / `26.06 dB` *(0 NaN)* |
| **OOD HDR 1000-nit** | `39.05 dB` (MAE `0.0051`) / `31.46 dB` | `33.83 dB` (MAE `0.0130`) / `27.45 dB` |
| **OOD FastMotion** | `21.04 dB` (MAE `0.0441`) / `22.14 dB` | `16.49 dB` (MAE `0.0884`) / `17.22 dB` |

### B) vs Fixed RDNA 3 HW-WMMA Reference (RX 7800 XT)
| Scene | `NATIVE` (`0`) OutRGB / Softmax | `BALANCED` (`1`) OutRGB / Softmax | `FAST` (`2`) OutRGB / Softmax |
| :--- | :---: | :---: | :---: |
| **Normal SDR** | `49.32 dB` / `52.51 dB` | `41.00 dB` / `39.90 dB` | `30.04 dB` / `24.44 dB` |
| **OOD Night** | `49.74 dB` / `49.68 dB` | `41.54 dB` / `33.73 dB` | `33.20 dB` / `26.05 dB` |
| **OOD HDR 1000-nit** | `48.77 dB` / `44.05 dB` | `38.99 dB` / `30.74 dB` | `33.84 dB` / `27.10 dB` |
| **OOD FastMotion** | `24.49 dB` / `25.43 dB` | `20.16 dB` / `21.10 dB` | `16.40 dB` / `17.10 dB` |

*(OutRGB max absolute error on HDR 1000-nit is `11.33–11.34` on isolated highlight pixels across `NATIVE`, `BALANCED`, and `FAST`, independent of INT8 quantization.)*

## Quick Installation
1. Extract `__ZIPNAME__` to any folder (e.g. `C:\RDNA-MLFG\`).
2. Double-click **`install_game.bat`** (or drag & drop your game folder onto it):
   - **Step 1 (Automatic once per PC):** Checks your GPU and `%LOCALAPPDATA%\RDNA3-MLFG\` cache. On **RDNA 4 (`RX 9000`, untested on physical hardware)**, shader compilation is skipped automatically. On **RDNA 3/3.5 & RDNA 2**, it auto-scans Steam, Epic Games, GOG, XboxGames, and Downloads/Desktop (`.dll` & AMD SDK `.zip`) for your official **AMD FSR 4.0.2 (`~28.3 MB`)** DLL — if not found, a clear popup lets you select a local `.dll` / AMD SDK `.zip` or open AMD's official FidelityFX SDK page in your browser.
   - **Step 2:** Select your game folder to install the proxy DLL and `rdna3_mlfg.ini`.
3. Launch the game, enable FSR Frame Generation, press **`Home`**, and press **`↑`** from `MODE` to inspect or switch **`NATIVE / BALANCED / FAST`** on RDNA 2.

## Checksums (SHA-256) & VirusTotal
```text
__ZIPHASH__  __ZIPNAME__
__DLLHASH__  amd_fidelityfx_framegeneration_dx12.dll
```
- **VirusTotal (`__ZIPNAME__`)**: https://www.virustotal.com/gui/file/__ZIPHASH__
- **VirusTotal (`amd_fidelityfx_framegeneration_dx12.dll`)**: https://www.virustotal.com/gui/file/__DLLHASH__
*(Automatically populated and submitted during the GitHub Actions release build.)*

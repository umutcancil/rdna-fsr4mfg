# __TAG__ — RDNA 2 DP4A INT8 Profiles (`NATIVE / BALANCED / FAST`), Interactive Profile Switcher & DFG Stability Preview

> [!NOTE]
> **Preview Pre-Release (`__TAG__`)**: This preview build introduces our **RDNA 2 INT8 DP4A (`dot4add_i8packed`)** speed profiles (**`NATIVE` / `BALANCED` / `FAST`**), an interactive top-right profile switcher in the `[Home]` overlay, **16B-contiguous PreQ FasterNet**, lossless **8-channel `pass154`**, and the **DFG `dvfs-probe` ping-pong fix**.
> **Help us finalize `v1.5.4` Stable:** Please test on **RX 6000 / RX 7000 / RX 9000**, press **`Home -> COLLECT LOG [ENTER]`** (or **`[F7]`** benchmark), and attach your `mlfg_log_*.txt` / `rdna_mlfg_benchmark_report.txt` in [Issues](https://github.com/umutcancil/rdna-fsr4mfg/issues) so we can fix any edge cases for the full `v1.5.4` release!

> [!CAUTION]
> **Single-Player Only — Anti-Cheat Warning**: Do NOT use this project in online or multiplayer games protected by Anti-Cheat (EAC, BattlEye, Ricochet, Vanguard, VAC, etc.).

> [!IMPORTANT]
> **Zero Proprietary Binaries / Zero Derived Shaders**: Built directly from source on GitHub Actions with **zero AMD dependencies** and audited via `objdump -p` for zero MinGW/pthread runtime DLLs. On **RDNA 4**, zero local shader packs are needed. On **RDNA 3/3.5 & RDNA 2**, local shader packs (`rdna3_island.bin`, `rdna2_shaders.bin`, `rdna2_int8_shaders.bin`, `rdna2_int8_static_shaders.bin`) are generated locally on your PC via `setup_shaders.bat` from your own official AMD FSR 4.0.2 (`4.0.2.4555`, `~28.3 MB`) DLL.
> **Upgrading from `v1.5.3` or earlier:** Re-run **`setup_shaders.bat`** once (or let `install_game.bat` trigger it automatically) to compile the new **`v1.5.4-preview`** shader packs!

## What's New in __TAG__

### 1. RDNA 2 (RX 6000) DP4A INT8 Speed Profiles — `NATIVE` · `BALANCED` · `FAST`
- **Three Opt-In RDNA 2 Profiles** (switchable in-game via the top-right `[Home]` button or `RDNA2Int8=0/1/2` in `rdna3_mlfg.ini`; default remains **`NATIVE`** lossless FP16):
  - **`NATIVE` (`RDNA2Int8=0`, Default):** 100% lossless FP16 SW-WMMA (`0` INT8 / `93` FP16 passes). Faster too thanks to lossless 8ch `pass154` & 32-wide `pass61/90/145`.
  - **`BALANCED` (`RDNA2Int8=1`):** Safe Dynamic INT8 DP4A (`18` dynamic INT8 / `75` FP16 passes). Per-row/per-pixel live scaling → **0% HDR / Night clipping** (`41.28 dB` SDR, `42.15 dB` Night, `39.05 dB` 1000-nit HDR). **Recommended for HDR users on RDNA 2.**
  - **`FAST` (`RDNA2Int8=2`):** Aggressive Static INT8 DP4A (`59` INT8 / `24` FP16 / `10` no-op odd passes). Pure-`int32` inner loops (`~24` VGPRs), **16B-contiguous PreQ `FN48/FN64`** (true **2× L2/VRAM bandwidth cut** + 10 bypassed border-zeroer dispatches), and **0-Bank-Conflict LDS** across all major conv & FasterNet blocks.
- **Verified RX 6800 1440p Impact (Cyberpunk 2077, FSR 4 Balanced, Async=ON, Anti-Lag 2):**
  - Earlier `int8b` baseline already cut 1440p MLFG GPU time from **`7.46 ms` (`NATIVE`) → `6.25 ms` (`BALANCED`, -16.2%) → `4.87 ms` (`FAST` 4× / `4.20 ms` 2×, -34.7%)**, lifting 4× Base FPS `53.9 → 60.1 FPS` (`215.5 → 240.5 Out FPS`).
  - `v1.5.4-preview` adds **16B-contiguous `FN48/64`**, **0-BC LDS**, **lossless -22% `pass154`**, **32-wide `pass61/90/145`**, and **11 additional Pure-INT32 static conv passes** on top — targeting **`~3.6–4.1 ms`** on RX 6800 (`FAST`) and **`~6.7–6.9 ms`** on `NATIVE`.
- **Fixed `FN48_BCF` `QuantClamp` NaN Bug & Tightened `Res192` Scale:** Eliminated Night-scene NaNs (`4.97 dB → 21.41 dB` Softmax / `32.05 dB` OutRGB, `0` NaNs).
- **RAM-Cached INT8 Weight Arena:** Quantized INT8 weights are cached in system RAM after first context creation so menu/resolution recreations drop from `~635 ms → ~1.5 ms`.

### 2. New Interactive Top-Right Profile Button in `[Home]` Overlay
- Replaces the static header arch text with a right-aligned interactive profile button:
  - **RDNA 4 / RDNA 3:** Displays **`NATIVE`** (focusing or clicking reveals **`NATIVE (RDNA4 FP8)`** / **`NATIVE (RDNA3 FP16)`**).
  - **RDNA 2:** Displays **`NATIVE`**, **`BALANCED`**, or **`FAST`**. Press **`↑`** from `MODE` (or left-click when cursor is free) to reveal the technical backend (**`NATIVE (SW-WMMA)`** / **`BALANCED (INT8 DYN)`** / **`FAST (INT8 STATIC)`**) and cycle profiles with `Enter` / `Space` / `←` / `→` or click.
- Switching profiles on RDNA 2 saves `RDNA2Int8` immediately to `rdna3_mlfg.ini` and displays an amber **`! RESTART GAME TO APPLY: ... !`** notice (plus a compact toast when closing the menu) until you restart the game or switch back.

### 3. DFG (`2×–6×`) `dvfs-probe` Ping-Pong Fix
- Fixed multiplier oscillation loops observed on RX 6800 under VRR-capped / GPU-heavy scenes by adding asymmetric probe backoff (`12s → 36s → 90s`), a `25s` bounce window, `2.5s` sustained light-scene backoff reset, `downMargin = 1.06`, and removing optimistic GPU utilization subtraction.

### 4. Lossless RDNA 2 Core Optimizations (Benefits All Profiles `0 / 1 / 2`)
- **`pass154` (heaviest pass in network):** Rewritten as a lossless 2-wave parallel-IC, 5-barrier, 0-BC LDS kernel skipping zero-weighted `ch 24..31` (`Gemm16Scalar_8ch`) → **-21.7% faster** (`60.3 dB` FP16 bit-equivalent).
- **`pass61`, `pass90`, `pass145`:** Replaced the last 3 heavy 16-wide `decomp_swm` passes with 32-wide Scalar-SMEM FP16 (`NATIVE/BALANCED`) and Pure-INT32 Static INT8 (`FAST`) kernels.

## 4-Scene OOD Quality Verification (`__TAG__` vs RDNA 2 FP16 `NATIVE = 100%`)
| Scene | `BALANCED` (`RDNA2Int8=1`) OutRGB / Softmax | `FAST` (`RDNA2Int8=2`) OutRGB / Softmax |
| :--- | :---: | :---: |
| **Normal SDR** | `41.28 dB` / `39.92 dB` | `29.33 dB` / `21.50 dB` |
| **OOD Night** | `42.15 dB` / `33.83 dB` | `32.05 dB` / `21.41 dB` *(0 NaN)* |
| **OOD HDR 1000-nit** | `39.05 dB` / `31.46 dB` | `30.87 dB` / `9.27 dB` *(use `BALANCED` for HDR)* |
| **OOD FastMotion** | `21.04 dB` / `22.14 dB` | `11.08 dB` / `11.87 dB` |

## Quick Installation
1. Extract `__ZIPNAME__` to any folder (e.g. `C:\RDNA-MLFG\`).
2. **RDNA 4 (`RX 9000`)**: Skip `setup_shaders.bat` — drag & drop your game folder directly onto **`install_game.bat`**!
3. **RDNA 3 / 3.5 & RDNA 2**:
   - **Once per PC (required for `__TAG__`):** Double-click **`setup_shaders.bat`** with your official **AMD FSR 4.0.2 (`4.0.2.4555`)** DLL (~25 seconds — builds RDNA 3 + all 3 RDNA 2 `NATIVE/BALANCED/FAST` shader packs in `%LOCALAPPDATA%\RDNA3-MLFG\`).
   - **For each game:** Drag & drop the game folder onto **`install_game.bat`**.
4. Launch the game, enable FSR Frame Generation, press **`Home`**, and press **`↑`** from `MODE` to inspect or switch **`NATIVE / BALANCED / FAST`** on RDNA 2.

## Checksums (SHA-256) & VirusTotal
```text
__ZIPHASH__  __ZIPNAME__
__DLLHASH__  amd_fidelityfx_framegeneration_dx12.dll
```
- **VirusTotal (`__ZIPNAME__`)**: https://www.virustotal.com/gui/file/__ZIPHASH__
- **VirusTotal (`amd_fidelityfx_framegeneration_dx12.dll`)**: https://www.virustotal.com/gui/file/__DLLHASH__
*(Automatically submitted during release build via `VT_API_KEY`.)*

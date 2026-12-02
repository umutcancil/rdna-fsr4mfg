# __TAG__ — RDNA 2 DP4A INT8 Profiles (`NATIVE / BALANCED / FAST`), 2-Stage Guided Installer, RDNA 3 `pass145` Fix, Uncapped `5×/6×` Pacer & DFG Fixes

> [!NOTE]
> **Stable Release (`__TAG__`)**: Promotes all `v1.5.4-preview.1`–`preview.3` features plus final **uncapped `5×/6×` pacer jitter** and **DFG fixed-target (`TGT`) / `VRR=OFF` scaling** fixes into the official stable release.
> **Upgrading from `v1.5.4-preview.2` or `preview.3`:** No shader rebuild needed — your existing shader packs are reused automatically!
> **Upgrading from `v1.5.3` or `v1.5.4-preview` (v1):** Run **`install_game.bat`** (or `setup_shaders.bat` once) to compile the updated **`__TAG__`** shader packs automatically.

> [!CAUTION]
> **Single-Player Only — Anti-Cheat Warning**: Do NOT use this project in online or multiplayer games protected by Anti-Cheat (EAC, BattlEye, Ricochet, Vanguard, VAC, etc.).

> [!IMPORTANT]
> **Zero Proprietary Binaries / Local Shader Generation**: No AMD DLLs, neural weights, or derived shaders are included in this repository or its release archives; the wrapper DLL is compiled from source on GitHub Actions and audited via `objdump -p` for zero MinGW/pthread runtime dependencies. On **RDNA 4** *(not yet tested on physical RX 9000 hardware)*, no local shader packs are used. On **RDNA 3/3.5 & RDNA 2**, local shader packs (`rdna3_island.bin`, `rdna2_shaders.bin`, `rdna2_int8_shaders.bin`, `rdna2_int8_static_shaders.bin`) are compiled locally on your PC from your own official AMD FSR 4.0.2 (`4.0.2.4555`, `~28.3 MB`) DLL.

## What's New in __TAG__ (vs `v1.5.3` Stable)

### 1. Guided 2-Stage Installer (`install_game.bat`)
- **Automatic Step 1/2 (Global FSR 4.0.2 & Shader Setup First):** Before prompting for your game folder, checks your GPU and `%LOCALAPPDATA%\RDNA3-MLFG\` cache.
  - **RDNA 4 (`RX 9000`):** Automatically skips shader compilation (`MFG-only` native FP8 path).
  - **RDNA 3/3.5 & RDNA 2:** Automatically scans **Steam, Epic Games, GOG, `XboxGames`, and Downloads/Desktop (`.dll` & AMD SDK `.zip`)** for an official AMD FSR 4.0.2 (`~28.3 MB`) DLL. If not found automatically, shows a clear guided popup with a direct browser link to AMD's official FidelityFX SDK GitHub Releases, `.zip` auto-extraction, and a wrong-DLL retry loop.
- **Step 2/2 (Game Install):** Backs up original DLLs to `.dll.old` and installs the proxy DLL + `rdna3_mlfg.ini` (supports modular, monolithic `amd_fidelityfx_dx12.dll`, and FFX Loader layouts).

### 2. Uncapped `5×/6×` Pacer Spike Fix & DFG Fixed-Target / `VRR=OFF` Fixes
- **Uncapped / High-Refresh (`360 Hz` / `VRR=OFF`) `5×` & `6×` Pacer Fix:**
  - Fixed overly aggressive `pacerDecayStreak` (`< 0.993 × 4` → `-12%` slam) that falsely triggered on normal `±3 ms` GPU render variance and caused `6–9 ms` `dtR2G0` spikes in uncapped `5×/6×`. Now requires genuine sustained speedups (`< 0.965 × 6`, gentle `-5%` unwind), blends early post-switch frames with game EMA, and raises uncapped `effBaseT` from `98.2% → 99.0%`.
  - Fixed asymmetric `emaGameBaseDtMs` smoothing (`0.35 / 0.10` → symmetric `0.15`) that previously biased base frametime downward by `~11%`.
  - **Measured on RX 7800 XT (Crimson Desert, `2560×1440 @ 240 Hz`, FSR Quality, Anti-Lag 2 active):** Jitter dropped across every mode — **`2×`: `0.33 ms`** (`1.59 ms` MLFG) · **`3×`: `0.36 ms`** (`1.87 ms`) · **`4×`: `0.19 ms`** (`2.09 ms`) · **`5×`: `0.19 ms`** (`259.8 FPS` avg, `0.1% Low: 66.4 → 93.2 FPS`) · **`6×`: `0.20 ms`** (`2.66 ms`) · **`DFG AUTO`: `0.22 ms`** (`222.9 FPS` avg).
- **Dynamic MFG (`DFG`) Scaling Fixes:**
  - Fixed **`VRR=OFF` + `DFG AUTO`** freezing at `2×` (`targetOutFps = 0`): now scales dynamically toward active monitor refresh (`AUTO SCALE <Hz> FPS`) without engaging the VRR cap.
  - Removed the `basePreservedForUp` (`0.88×`) mathematical dead-zone that trapped `DFG` at `2×` for fixed targets (e.g., `TGT 180 FPS` at `68–77` Base FPS); replaced with a clean `[0.92 .. 1.06]` hysteresis band (`+14%` anti-ping-pong margin), `28 FPS` minimum base floor, and direct multi-step jump when far below target.
  - Includes `dvfs-probe` asymmetric backoff (`12s → 36s → 90s`), `25s` bounce lockout, and `2.5s` sustained light-scene reset.

### 3. RDNA 2 (RX 6000) DP4A INT8 Profiles — `NATIVE` · `BALANCED` · `FAST`
- **Three Opt-In RDNA 2 Profiles** (switchable in-game via the top-right `[Home]` button or `RDNA2Int8=0/1/2` in `rdna3_mlfg.ini`; default remains **`NATIVE`** FP16):
  - **`NATIVE` (`RDNA2Int8=0`, Default):** Deterministic FP16 SW-WMMA (`0` INT8 / `93` FP16 passes), including rewritten 8ch `pass154` (`-21.7%` GPU time) and 32-wide `pass61/90/145`.
  - **`BALANCED` (`RDNA2Int8=1`, Recommended):** Dynamic INT8 DP4A (`19` dynamic INT8 / `74` FP16 passes). Best everyday quality/speed sweet spot — measured vs `NATIVE`: `41.28 dB` SDR, `42.15 dB` Night, `39.05 dB` HDR 1000-nit, `21.04 dB` FastMotion OutRGB, with `-19.7%` MLFG cost and the highest `1% Low` / lowest `0.30 ms` jitter on RX 6800.
  - **`FAST` (`RDNA2Int8=2`):** Hybrid Static + Dynamic INT8 DP4A (`49` static + `6` dynamic INT8 / `35` FP16 / `3` no-op odd passes). Best for maximum GPU headroom (`-38.6%` / `1.63×` faster) on high-Hz (`180–240 Hz`), `4×–6×`, or RX 6600–6700 XT GPUs. Keeps `pass22/24`, `FN48-down`, `pass166` in FP16 and `FN64` + `pass186` in Dynamic INT8 to prevent HDR/FastMotion clipping (`+18.18 dB` HDR Softmax, `+5.41 dB` FastMotion OutRGB, `0` Night NaNs).
- **RX 6800 1440p Measurements (Cyberpunk 2077, `2560×1440 @ 240 Hz`, FSR 4 Balanced, `Async=ON`, `Anti-Lag 2=0x0C`):**
  - **3-Profile Comparison (`v1.5.4-preview` first preview, `160,877` presents, `0` errors):**
    - **`NATIVE` (`0`):** `7.17 ms` MLFG (`2×`, `150.0` avg / `84.7` 1% Low) · `DFG AUTO`: `211.2 FPS` (`107.9` 1% Low · `0.34 ms` jitter · `6.96 ms` MLFG).
    - **`BALANCED` (`1`):** **`5.76 ms` (`-19.7%`, `1.24×`)** (`2×`, `150.3` avg / `85.5` 1% Low) · `DFG AUTO`: **`219.2 FPS`** (**`137.6` 1% Low `+27.5%`** · **`0.30 ms`** jitter · `5.80 ms` MLFG).
    - **`FAST` (`2`):** **`4.40 ms` (`-38.6%`, `1.63×`)** (`2×`, `156.2` avg / `88.1` 1% Low) · `DFG AUTO`: **`218.3 FPS`** (`127.7` 1% Low · `0.35 ms` jitter · `4.90 ms` MLFG; `4.50–4.56 ms` @ `4×`).
  - **`FAST` Quality Upgrade in `__TAG__` Stable:** While the 3-profile comparison above was recorded on `v1.5.4-preview` (v1), **`__TAG__` Stable** upgrades `FAST` to Hybrid Static + Dynamic INT8 (`+18.18 dB` HDR Softmax, `+5.41 dB` FastMotion, `0` Night NaNs) while keeping virtually identical speed (`4.36 ms` `2×` · `4.82 ms` `3×` · `4.98 ms` `4×` · `5.11 ms` `5×` · `5.26 ms` `6×` on RX 6800, `145,104` presents, `0` errors).
  - *Updated `__TAG__` Stable 3-profile RX 6800 benchmark logs will be shared soon.*
- **RAM-Cached INT8 Weight Arena:** Context recreations drop from `~635 ms → ~1.5 ms`.

### 4. RDNA 3 / 3.5 (`RX 7000`) `pass115/117/145` Wave32 Lane-Padding Fix
- Fixed an RDNA 3 Wave32 lane-layout mismatch in `pass145` (and padding-channel zeroing in `pass115/117/145`) where 4 real output channels were inadvertently zeroed on GFX11.
- Measured on RX 7800 XT (`2560×1440`, RDNA 3 HW-WMMA vs RDNA 2 FP16 NATIVE): OutRGB improved `29.82 → 49.32 dB` (SDR, `+19.5 dB`), `30.69 → 49.74 dB` (Night, `+19.1 dB`), `26.65 → 48.77 dB` (HDR 1000-nit, `+22.1 dB`), and `12.22 → 24.49 dB` (FastMotion, `+12.3 dB`), with zero GPU-time regression (`1.20 ms` isolated 1440p sustained boost / `1.56–1.59 ms` in-game).

### 5. Interactive `[Home]` Top-Right Profile Switcher
- **RDNA 4 / RDNA 3:** Displays **`NATIVE`** (focusing/clicking reveals **`NATIVE (RDNA4 FP8)`** / **`NATIVE (RDNA3 FP16)`**).
- **RDNA 2:** Press **`↑`** from `MODE` (or left-click) to cycle **`NATIVE` / `BALANCED` / `FAST`**, save `RDNA2Int8` immediately to `rdna3_mlfg.ini`, and show an amber restart notice.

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

## Quick Installation
1. Extract `__ZIPNAME__` to any folder (e.g. `C:\RDNA-MLFG\`).
2. Double-click **`install_game.bat`** (or drag & drop your game folder onto it):
   - **Step 1 (Automatic once per PC):** Checks your GPU and `%LOCALAPPDATA%\RDNA3-MLFG\` cache. Skips shader compilation on **RDNA 4**, and auto-scans Steam, Epic Games, GOG, XboxGames, and Downloads/Desktop (`.dll` & AMD SDK `.zip`) on **RDNA 3/3.5 & RDNA 2** — or prompts you to pick a local `.dll`/`.zip` or open AMD's official FidelityFX SDK Releases page.
   - **Step 2:** Select your game folder to install the proxy DLL and `rdna3_mlfg.ini`.
3. Launch the game, enable FSR Frame Generation, and press **`Home`** to configure `DFG / 2×–6×`, `VRR CAP`, or **`NATIVE / BALANCED / FAST`** on RDNA 2.

## Checksums (SHA-256) & VirusTotal
```text
__ZIPHASH__  __ZIPNAME__
__DLLHASH__  amd_fidelityfx_framegeneration_dx12.dll
```
- **VirusTotal (`__ZIPNAME__`)**: https://www.virustotal.com/gui/file/__ZIPHASH__
- **VirusTotal (`amd_fidelityfx_framegeneration_dx12.dll`)**: https://www.virustotal.com/gui/file/__DLLHASH__
*(Automatically populated and submitted during the GitHub Actions release build.)*

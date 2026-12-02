# RDNA MLFG + Multi-Frame Generation

[![Latest Release](https://img.shields.io/github/v/release/versodv/rdna-fsr4mfg?label=Release&color=c266fa)](https://github.com/versodv/rdna-fsr4mfg/releases/latest)
[![CI Build & Audit](https://github.com/versodv/rdna-fsr4mfg/actions/workflows/ci.yml/badge.svg)](https://github.com/versodv/rdna-fsr4mfg/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11%20DX12-0078D6)](README.md)

This project is an open-source DirectX 12 wrapper and Multi-Frame Generation engine (`DFG`, `2×`–`6×`) for AMD FidelityFX FSR 4.0.2 MLFG, built without requiring OptiScaler. It targets single-player PC gamers using AMD RDNA 4, RDNA 3/3.5, and RDNA 2 GPUs on Windows 10 or Windows 11. To use it, you need the release archive (`amd_fidelityfx_framegeneration_dx12.dll`, `~2.2 MB`) and your own user-supplied official AMD FSR 4.0.2 DLL.

> [!NOTE]
> **`v1.5.4` Stable Released:** Adds a guided 2-stage `install_game.bat` flow (auto-runs shader setup first if needed, scans Steam/Epic/GOG/XboxGames/Downloads `.zip`, guides you to AMD's official FidelityFX SDK if 4.0.2 isn't found), opt-in **RDNA 2 DP4A INT8 profiles (`NATIVE / BALANCED / FAST`)**, **RDNA 3 `pass115/117/145` Wave32 fix**, hybrid `FAST` HDR/FastMotion fixes (`+18.2 dB` HDR Softmax, `+5.4 dB` FastMotion), interactive `[Home]` profile switcher, rewritten 8ch `pass154`, **uncapped `5×/6×` pacer spike fix (`0.19–0.20 ms` jitter)**, and **DFG fixed-target (`TGT`) + `VRR=OFF` scaling fixes**. Download from [Releases](https://github.com/versodv/rdna-fsr4mfg/releases).

> [!CAUTION]
> **Single-Player Only — Anti-Cheat Warning:** This project uses DLL proxying, DirectX 12 PSO/SwapChain hooking, and runtime in-memory patching. Do not use it in online or multiplayer games protected by anti-cheat software (Easy Anti-Cheat, BattlEye, Ricochet, Vanguard, VAC, etc.), as it may trigger detection and result in a permanent account ban.

> [!IMPORTANT]
> **Source-Only & Zero AMD Binaries:** Neither this repository nor its binary releases contain any AMD DLLs, neural weights, or derived DXIL shaders. On RDNA 3/3.5 and RDNA 2, local shader packs (`rdna3_island.bin`, `rdna2_shaders.bin`, `rdna2_int8_shaders.bin`, `rdna2_int8_static_shaders.bin`) are compiled on your PC by `setup_shaders.bat` from your own official AMD FSR 4.0.2 DLL.

---

## Highlights

| Feature | Summary |
| :--- | :--- |
| RDNA 4 Native Backend | Detects hardware FP8 WMMA GPUs and runs native AMD MLFG with our `DFG / 2×–6×` MFG layer using no shader packs (untested on hardware). |
| RDNA 3 / 3.5 Backend | Converts FP8 island weights to FP16 on a shadow buffer and replaces hot passes with hardware FP16 WMMA kernels. |
| RDNA 2 Backend & INT8 Profiles | Compiles DXIL MLFG passes into Pure SM 6.6 `NATIVE` (FP16 SW-WMMA) plus opt-in DP4A INT8 `BALANCED` (Dynamic) and `FAST` (Hybrid Static + Dynamic) profiles. |
| Multi-Frame Generation (`DFG / 2×–6×`) | Inserts interpolated sub-frames dynamically (`DFG`, with anti-oscillation probe backoff) or at fixed `2×` through `6×` multipliers with lazy VRAM ring allocation. |
| Uniform `1/N` Early-G0 Pacer | Patches all 5 FSR 4.0.2 SwapChain pacer copies with 12 DXGI backbuffers and Early-G0 deadline pacing to keep frame delivery even. |
| Auto / Off / Manual VRR Cap | Cycles live between monitor refresh auto-tracking (`AUTO`), uncapped output (`OFF`), and a manual `30–600 Hz` ceiling (`MAN`). |
| AMD Anti-Lag 2 Interop | Marks extra interpolated presents via AMD's SwapChain PrivateData interface so Anti-Lag 2 keeps 1:1 real-frame pacing balance. |
| In-Game DX12 Overlay (`Home`) | Interactive top-right profile button (`NATIVE / BALANCED / FAST` with technical backend reveal & restart notice), multiplier pills, frame timings, HDR transfer handling, GPU timestamps, and `COLLECT LOG [ENTER]`. |
| DX12 Game Hook & OS Support | Intercepts standard and monolithic FidelityFX DX12 layouts, unlocks Windows 10, verifies `_orig.dll`, and includes a `>4K` safety guard. |

### Live In-Game Showcase (RX 7800 XT @ 1440p — Crimson Desert)

<p align="center">
  <img src="docs/images/crimson_desert_mfg_preview.webp" alt="Crimson Desert live 2x to 6x Multi-Frame Generation preview on RX 7800 XT 1440p" width="800">
</p>

*Live `2× → 4× → 5× → 6×` Multi-Frame Generation switching in Crimson Desert (`2560×1440`, RX 7800 XT, `RDNA3 FP16 NATIVE`) with the interactive `[Home]` DX12 overlay.*

<p align="center">
  <img src="docs/images/crimson_desert_2x_4x_5x_6x_grid.jpg" alt="Crimson Desert 2x, 4x, 5x, and 6x live HUD comparison grid on RX 7800 XT 1440p" width="880">
</p>

*Side-by-side live `[Home]` overlay captures on RX 7800 XT (`2560×1440`, FSR Quality, Anti-Lag 2 active): **`2×` (`133.2 FPS`, `1.54 ms` MLFG)** · **`4×` (`223.5 FPS`, `1.97 ms` MLFG)** · **`5×` (`281.5 FPS`, `2.23 ms` MLFG)** · **`6×` (`287.4 FPS`, `2.63 ms` MLFG)**.*

> [!NOTE]
> The animated preview and screenshots above were recorded live via **AMD Radeon ReLive (`1440p @ 120 FPS AV1`)**; real in-game FPS and frame pacing without screen recording overhead are higher, and the embedded WebP preview is compressed to `20 FPS` for GitHub README size limits.

---

## Architecture Overview

```mermaid
flowchart TB
    Game["Game Engine (DX12)"]

    Game -- "FFX API" --> Wrap["src/wrapper.cpp\nFFX Proxy & GPU Detect (only 1 active):\nRDNA 4 Native · RDNA 3 FP16 WMMA · RDNA 2 FP16/INT8"]
    Wrap -- "Patch / hook PSOs" --> Orig["Official AMD FSR 4.0.2 (.dll.old / _orig.dll)\n+ Parametric pass190(t) (11 unique k/N for N=2..6)"]

    Game -- "DXGI Present()" --> MFG["src/mfg_swapchain.h\nDFG / 2x-6x · All 5 AMD Pacer Copies Patched · Anti-Lag 2"]
    Orig -- "MLFG + extra sub-frames" --> MFG

    MFG -- "Uniform 1/N Present()" --> DXGI["Real DXGI SwapChain4\n12 Backbuffers · VRR-Safe"]
    MFG --> Tele["src/mfg_telemetry.h\nGPU Timestamps · F7 Bench CSV · Logs"]
    MFG --> UI["src/mfg_overlay.h\nDX12 Compute [Home] UI"]
```

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for memory layouts, pass/kernel counts, DXIL-to-HLSL lowering, SwapChain hook paths, `bcrypt.dll` verification, and Anti-Lag 2 protocol details.  
See [docs/BENCHMARKS.md](docs/BENCHMARKS.md) for RX 7800 XT 1440p measurements comparing FSR 4.0.2 MLFG vs FSR 3.1.6 and the hardware input-latency template.

---

## Quick Installation (No Compiler Required)

1. Download the latest release archive (`rdna-fsr4-mfg-v1.5.4-release.zip`) from [Releases](https://github.com/versodv/rdna-fsr4mfg/releases) and extract it to a folder such as `C:\RDNA-MLFG\`.
2. Double-click `install_game.bat` (or drag your game folder onto it):
   - **Step 1 (Automatic once per PC):** Checks your GPU and `%LOCALAPPDATA%\RDNA3-MLFG\` cache. On **RDNA 4 (RX 9000)**, shader compilation is skipped automatically. On **RDNA 3/3.5 & RDNA 2**, it automatically scans Steam, Epic Games, GOG, XboxGames, and Downloads/Desktop (`.dll` & AMD SDK `.zip`) for your official AMD FSR 4.0.2 (`~28.3 MB`) DLL, or shows a guided prompt to select a local `.dll` / AMD SDK `.zip` or open AMD's official FidelityFX SDK page in your browser, then builds the local shader packs automatically. *(You can also run `setup_shaders.bat` manually at any time.)*
   - **Step 2:** Select your game folder. The installer backs up original DLLs to `.dll.old` and installs the proxy DLL plus `rdna3_mlfg.ini`. Run `install_game.ps1 -Uninstall` to restore.
3. Launch the game, enable FSR Frame Generation in settings, and press `Home` to choose `DFG`, `2×`–`6×`, cycle `VRR CAP` (`AUTO / OFF / MAN`), or press `↑` on RDNA 2 to switch **`NATIVE` / `BALANCED` / `FAST`** (takes effect on game restart).

> Türkçe kurulum rehberi için: [docs/INSTALL_TR.md](docs/INSTALL_TR.md)

### RDNA 2 Precision / Speed Profiles (`v1.5.4`)

RDNA 4 *(untested on hardware)* and RDNA 3/3.5 always run in **`NATIVE`** hardware mode. On **RDNA 2 (RX 6000)**, you can switch between three profiles directly from the top-right button in the `[Home]` overlay (or `RDNA2Int8=0/1/2` in `rdna3_mlfg.ini`):

| Profile (`RDNA2Int8`) | Backend | OutRGB PSNR vs. `NATIVE` (`v1.5.4` Stable, 1440p) | RX 6800 1440p — `2×` MLFG GPU (`v1.5.4-preview` v1) | RX 6800 1440p — `DFG AUTO` @ 240 Hz (`v1.5.4-preview` v1) |
| :--- | :--- | :---: | :---: | :---: |
| **`NATIVE`** (`0`, Default) | FP16 SW-WMMA (`0` INT8 / `93` FP16) | Reference (`49.3 dB` SDR vs RDNA 3 HW) | `7.17 ms` (`150.0` avg / `84.7` 1% Low) | `211.2 FPS` (`107.9` 1% Low · `0.34 ms` jitter · `6.96 ms` MLFG) |
| **`BALANCED`** (`1`, **Recommended**) | Dynamic INT8 (`19` Dyn INT8 / `74` FP16) | `41.3 dB` SDR · `42.2 dB` Night · `39.1 dB` HDR · `21.0 dB` FastMotion | **`5.76 ms` (`-19.7%`, `1.24×`)** (`150.3` avg / `85.5` 1% Low) | **`219.2 FPS`** (**`137.6` 1% Low `+27.5%`** · **`0.30 ms`** jitter · `5.80 ms` MLFG) |
| **`FAST`** (`2`) | Hybrid INT8 (`49` Static + `6` Dyn / `35` FP16 / `3` no-op) | `30.1 dB` SDR · `33.2 dB` Night · `33.8 dB` HDR · `16.5 dB` FastMotion | **`4.40 ms` (`-38.6%`, `1.63×`)** (`156.2` avg / `88.1` 1% Low) | **`218.3 FPS`** (`127.7` 1% Low · `0.35 ms` jitter · `4.90 ms` MLFG; `4.50–4.56 ms` @ `4×`) |

**Recommended RDNA 2 profile:** Start with **`BALANCED`** for the best everyday quality/speed sweet spot (near-native `39–42 dB` quality, `-20%` MLFG cost, highest `1% Low`, and lowest `0.30 ms` jitter). Switch to **`FAST`** for maximum GPU headroom (`-39%` cost, `1.63×` faster) on high-Hz (`180–240 Hz`), `4×–6×` modes, or RX 6600–6700 XT GPUs; keep **`NATIVE`** for exact FP16 reference fidelity.

> [!NOTE]
> - **Test Version Note (`v1.5.4-preview`):** The 3-profile RX 6800 measurements above (*Cyberpunk 2077*, `2560×1440 @ 240 Hz`, FSR 4 Balanced, `RT=OFF`, `Async=ON`, `Anti-Lag 2=0x0C`, `160,877` total presents, `0` errors) were recorded on the **first preview build (`v1.5.4-preview`)**.
> - **`FAST` Mode Visual Quality Upgrade in `v1.5.4` Stable:** Compared to `v1.5.4-preview` (v1), **`v1.5.4` Stable** upgrades `FAST` to a Hybrid Static + Dynamic INT8 architecture (moving `pass22/24`, `FN48-down`, `pass166` to FP16 and `FN64`/`pass186` to Dynamic INT8 + rewritten 8ch `pass154`), delivering **`+18.2 dB` HDR Softmax** and **`+5.4 dB` FastMotion** visual quality gains (`0` Night NaNs) while preserving virtually the same speed (`4.36 ms` `2×` · `4.82 ms` `3×` · `4.98 ms` `4×` · `5.11 ms` `5×` · `5.26 ms` `6×` on RX 6800).
> - **Updated `v1.5.4` Stable RX 6800 Logs:** Full 3-profile RX 6800 benchmark logs on `v1.5.4` Stable will be shared soon.

*Quality metrics above report PSNR on 4 synthetic `2560×1440` scenes (`ood_psnr.exe` on RX 7800 XT). SSIM/FLIP, temporal stability, and per-tile PSNR are not yet measured.*

---

## Tested Hardware

Only configurations backed by evidence in this repository and its benchmark/verification logs are marked `Tested`.

| GPU Generation | Card | Game / Suite | Version | Status |
| :--- | :--- | :--- | :--- | :--- |
| RDNA 3 | AMD Radeon RX 7800 XT | Cyberpunk 2077 (1440p), Crimson Desert (1440p, `2×–6×` + `DFG`) & DX12 Verification Suite | v1.0.0–v1.5.4 | Tested |
| RDNA 3 / 3.5 | Other RX 7000 GPUs & 780M / 890M / 8060S APUs | — | — | Untested (`TODO` — reports welcome) |
| RDNA 2 | AMD Radeon RX 6800 | Cyberpunk 2077 (1440p, `NATIVE / BALANCED / FAST`, `2×–6×` & `DFG AUTO` @ 240 Hz) | v1.5.2–v1.5.4 | Tested (3-profile + `DFG` verified on `v1.5.4-preview`; `v1.5.4` Stable logs coming soon) |
| RDNA 2 | AMD Radeon RX 6700 XT | Cyberpunk 2077 | v1.5.3 | Tested |
| RDNA 4 | RX 9060 / 9070 / 9070 XT | Native FP8 + MFG-Only hook path | v1.4.8–v1.5.4 | Untested — [submit RDNA 4 report](.github/ISSUE_TEMPLATE/rdna4_test_report.yml) |

- **VRR-Capped Jitter (`RX 7800 XT`):** `0.03 ms` measured sub-frame jitter in `4×` (`57.9 Base → 231.6 Out FPS` @ 240 Hz).
- **Uncapped Throughput (`RX 7800 XT`, `VRR: OFF`):** `92.14` avg base FPS reaching `277–325 FPS` in `3×` and `335–412.6 FPS` in `4×` (up to `722.5 FPS` in menus).
- **DX12 Verification Harness (`tests/test_mfg_swapchain.cpp`):** Passes `ResizeBuffers` (`hr=0x00000000`, `devRem=0x00000000`), SwapChain presentation (`bufCount=3→12`) across `2×–6×`, and static `objdump -p` zero-MinGW-DLL audit.

### Compatible Games

| Game | API / FSR Layout | Tested GPU | Working Modes | Notes |
| :--- | :--- | :--- | :--- | :--- |
| Cyberpunk 2077 | DX12 (`WRAP_DX12`) | RX 7800 XT, RX 6800, RX 6700 XT (`v1.5.3`) | DFG / 2×–6× | Primary test title at 1440p; `Home` overlay, Anti-Lag 2 (`0x0C`) and VRR cap verified |
| Crimson Desert | DX12 (`Modular FG`) | RX 7800 XT | DFG / 2×–6× | 1440p FSR Quality (`Async=OFF`, `HUDLess=YES`, `Anti-Lag 2`), `fifo=2` verified across `2×–6×` |
| *Game Name (Template)* | DX12 (`Modular` / `Monolithic`) | `TODO` | `TODO` | Add via PR or [Bug Report](.github/ISSUE_TEMPLATE/bug_report.yml) |

### Known Issues

- **RDNA 4 Unverified on Silicon:** RDNA 4 Native FP8 + MFG-Only detection and `pass190` hooking have not yet been tested on physical RX 9000 hardware.
- **Resolutions Above 4K (`>3840×2160`):** RDNA 3/3.5 and RDNA 2 shadow islands cover up to 4K; when `AllowAbove4K=0` (default), higher resolutions fall back cleanly for safety.
- **Anti-Lag 2 Input Latency Numbers:** Hardware click-to-photon measurements (`Anti-Lag 2 ON vs. OFF`) are `TODO` in [docs/BENCHMARKS.md](docs/BENCHMARKS.md#7-input-latency-hardware-measurement-template--anti-lag-2-on-vs-off).
- *Report Template:* Use **Home -> COLLECT LOG [ENTER]** in-game and attach the generated `mlfg_log_*.txt` via `.github/ISSUE_TEMPLATE/`.

---

## In-Game Controls

| Key | Action |
| :--- | :--- |
| `Home` | Show or hide the overlay menu |
| `↑` / `↓` | Select menu row (`MODE`, `VRR CAP`, `DFG TARGET`, bottom-right `COLLECT LOG`, or top-right `NATIVE / BALANCED / FAST` profile button) |
| `←` / `→` | Switch mode (`DFG / 2×–6×`), switch RDNA 2 profile (`NATIVE / BALANCED / FAST`), or adjust manual Hz / target FPS (`Shift` for coarse step) |
| `Space` / `Enter` / Left-Click | Cycle `VRR CAP`, toggle `DFG TARGET`, run `COLLECT LOG [ENTER]` (disabled if `Telemetry=0`), or inspect/switch the top-right profile button (saves `RDNA2Int8` & shows restart notice on RDNA 2) |
| `1–6` / `0–9` / `Backspace` | Pick `DFG / 2×–6×` on `MODE`, or type exact manual Hz (`30–600`) / DFG target FPS (`40–600`) |
| `F12` / `F9–F11` / `Shift+F10–F11` | Global mode shortcuts (`F12`=DFG, `F9`=2×, `F10`=3×, `F11`=4×, `Shift+F10`=5×, `Shift+F11`=6×) |
| `F8` | Toggle compact status badge |
| `F7` | Start/stop benchmark capture (`FG=OFF`, `2×–6×`, `DFG`); writes `rdna_mlfg_bench_<YYYYMMDD_HHMMSS>.csv` & `_report.txt` next to the game `.exe` and in `%LOCALAPPDATA%\RDNA3-MLFG\` (plus `rdna_mlfg_benchmark_report.txt` on exit) |

> When reporting an issue, attach the file generated via **Home -> COLLECT LOG** (*Sorun bildirirken Home -> COLLECT LOG ile oluşan dosyayı ekleyin*).

### Overlay Mode Colors

| Mode | Accent Color | Hex |
| :--- | :--- | :--- |
| `DFG` | Purple / Violet | `#C266FA` |
| `2×` | Cyan / Sky Blue | `#33B8FA` |
| `3×` | Emerald Green | `#2EE694` |
| `4×` | Amber / Orange | `#FAAD2E` |
| `5×` | Coral Red | `#FA5C3D` |
| `6×` | Magenta / Pink | `#FA389E` |

> Color is only a visual helper hint; the active mode and profile (`NATIVE (RDNA4 FP8)` / `NATIVE (RDNA3 FP16)` / `NATIVE (SW-WMMA)` / `BALANCED (INT8 DYN)` / `FAST (INT8 STATIC)`) are always shown in text *(Renk yardımcı ipucudur, asıl bilgi yazıdır)*.

---

## Building From Source (Developers)

Requires Windows 10/11 (x64), MinGW-w64 / w64devkit (`g++` C++17, `windres`), and `dxc.exe` from the Windows SDK or [DirectXShaderCompiler releases](https://github.com/microsoft/DirectXShaderCompiler/releases).

Build `amd_fidelityfx_framegeneration_dx12.dll` and `tools_bin\` without any AMD DLL:
```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1
```

To also run the 720p DX12 SwapChain verification suite (`DFG / 2×–6×` + `ResizeBuffers`):
```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1 `
    -OrigDll "C:\path\to\official\amd_fidelityfx_framegeneration_dx12.dll" `
    -RunTests
```

Optional flags: `-DxcPath <path>`, `-MingwBin <dir>`, `-SkipShaders`, `-Jobs <N>` (default `8`).

---

## Repository Layout

```text
├── src/                      # Wrapper DLL, MFG SwapChain engine, overlay, and telemetry
│   ├── wrapper.cpp           # FFX API proxy, FP8->FP16 converter, D3D12 PSO/buffer hooks
│   ├── mfg_swapchain.h       # DFG / 2x-6x engine, 5/5 pacer hook, Anti-Lag 2 0x0C tagger
│   ├── mfg_overlay.h         # DX12 CS 6.6 overlay renderer & hotkey controller
│   ├── mfg_telemetry.h       # GPU timestamps, VRAM polling, CSV/report & COLLECT LOG writer
│   ├── exports.def           # Official FFX API exports
│   └── version.rc            # DLL version metadata (zero embedded shader packs)
├── tools/                    # Source shader transpilers, HLSL generators & packers
├── tests/                    # 720p DX12 SwapChain (2x-6x) & overlay verification harness
├── third_party/ffx_sdk/      # Official MIT-licensed AMD FidelityFX SDK API headers
├── config/                   # Documented sample rdna3_mlfg.ini
├── scripts/                  # build.ps1, setup_shaders.bat/.ps1, install_game.bat/.ps1
└── docs/                     # Architecture, RX 7800 XT benchmarks, TR install guide, images/
```

---

## Privacy, Telemetry & VirusTotal Verification

- **Local metrics collected:** FPS (`Base` / `Out`), frametime, jitter, D3DKMT GPU usage %, optional `ID3D12QueryHeap` MLFG GPU ms, VRAM usage/budget, GPU name and vendor/device ID, backend path, driver/OS/CPU/RAM info, display/render/HDR resolution, and read-only game config summaries.
- **Zero network calls:** Logs (`rdna_mlfg.log`), benchmark reports (`rdna_mlfg_benchmark_report.txt`), `[F7]` CSVs, and `COLLECT LOG` snapshots (`mlfg_log_*.txt` with `%USERPROFILE%` masked) stay strictly on local storage.
- **Opt-out in `rdna3_mlfg.ini`:** Set `Telemetry=0` to disable metric collection, reports, CSV export, and `COLLECT LOG`; set `GpuTimestamps=0` to disable `ID3D12QueryHeap` / `ResolveQueryData` calls; set `DisableLog=1` to disable `rdna_mlfg.log`.
- **Binary Checksums & VirusTotal:** Releases are compiled on GitHub Actions from public source, audited with `objdump -p`, and published with per-release `SHA256SUMS.txt` and automatic VirusTotal scan links in [Releases](https://github.com/versodv/rdna-fsr4mfg/releases) ([`v1.5.4` Stable](https://github.com/versodv/rdna-fsr4mfg/releases/tag/v1.5.4) · [`v1.5.3`](https://github.com/versodv/rdna-fsr4mfg/releases/tag/v1.5.3)). Compare local hashes via `Get-FileHash -Algorithm SHA256 .\amd_fidelityfx_framegeneration_dx12.dll`.
  - *Note:* Unsigned Windows proxy DLLs and setup executables bundled in archives can trigger isolated generic heuristic flags; compiling from source via `scripts/build.ps1` produces a verifiable local binary.

---

## Disclaimer & License

This project is an independent open-source project under the [MIT License](LICENSE) and has **no affiliation with or endorsement from AMD**. You must provide your own copy of the official AMD FSR DLLs, and using them remains subject to their applicable AMD EULAs.  
"AMD", "Radeon", "RDNA", and "FidelityFX" are trademarks of Advanced Micro Devices, Inc. `third_party/ffx_sdk/` redistributes official AMD FidelityFX SDK C headers under their original MIT License.

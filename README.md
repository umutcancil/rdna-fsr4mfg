# RDNA MLFG + Multi-Frame Generation (FSR 4.0.2 on RDNA 4, RDNA 3/3.5 & RDNA 2)

[![Latest Release](https://img.shields.io/github/v/release/umutcancil/rdna-fsr4mfg?label=Release&color=c266fa)](https://github.com/umutcancil/rdna-fsr4mfg/releases/latest)
[![CI Build & Audit](https://github.com/umutcancil/rdna-fsr4mfg/actions/workflows/ci.yml/badge.svg)](https://github.com/umutcancil/rdna-fsr4mfg/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11%20DX12-0078D6)](README.md)

An open-source DirectX 12 runtime wrapper, local shader transpilation pipeline, and **Multi-Frame Generation (`DFG / 2× / 3× / 4× / 5× / 6×`)** engine for **AMD FidelityFX™ FSR 4.0.2 Machine-Learning Frame Generation (MLFG)** across **AMD RDNA 4** (100% Native FP8 WMMA — zero emulation, MFG-only!), **AMD RDNA 3 / 3.5** (Hardware FP16 WMMA — RX 7000, ROG Ally 780M, 890M, 8060S), and **AMD RDNA 2** (Pure SM 6.6 Software-WMMA — RX 6000) — with an in-game DX12 compute overlay (`Home`), uniform `1/N` frame pacing, and **AMD Anti-Lag 2** compatibility, **without requiring OptiScaler**.

> [!CAUTION]
> **Single-Player Only — Anti-Cheat Warning**: This project uses DLL proxying, DirectX 12 PSO/SwapChain hooking, and runtime in-memory patching. **Do NOT use it in online or multiplayer games protected by Anti-Cheat** (Easy Anti-Cheat, BattlEye, Ricochet, Vanguard, VAC, etc.). Doing so may trigger anti-cheat detection and result in a permanent account ban.

> [!IMPORTANT]
> **Zero Proprietary Binaries / Zero Derived Shaders**: Neither this repository nor its binary releases contain **any AMD DLLs, model weights, or derived DXIL shaders**. The prebuilt `amd_fidelityfx_framegeneration_dx12.dll` (`~1.5 MB`) contains **only original C++ and HLSL code** and builds with zero AMD dependencies. The local shader packs (`rdna3_island.bin` and `rdna2_shaders.bin`) are generated **locally on your own PC** by double-clicking `setup_shaders.bat` against your own official AMD FSR 4.0.2 DLL.

---

## Highlights

| Capability | Details |
| :--- | :--- |
| **RDNA 4 Native FP8 (MFG-Only)** | Auto-detects hardware `16×16×16 FP8 E4M3FN WMMA` (`RX 9060 / 9070 / 9070 XT` — *Untested — community testers wanted*): skips **all** FP8→FP16 emulation, buffer expansion, and local shader packs — runs 100% native AMD FP8 MLFG (including `>4K` `mlfi_8k`) with our **`DFG / 2× / 3× / 4× / 5× / 6×`** MFG layer! |
| **RDNA 3 / 3.5 Hardware FP16 WMMA** | Lossless OCP FP8 E4M3FN → IEEE 754 FP16 shadow island (`pass156..186`), **45** hand-optimized zero-`alloca` Multi-Wave/Split-K HW-WMMA kernels, and Multi-Wave LDS Zero-Duplicate-Residual FasterNet (`~1.38–1.40 ms` @ 1440p on RX 7800 XT, `100% bit-exact`; works on RX 7000 & ROG Ally / 780M / 890M / 8060S APUs). |
| **RDNA 2 Pure SM 6.6 Backend** | Automated DXIL→HLSL Software-WMMA transpiler + 32-wide Scalar-SMEM `dot2add` kernels (`93` compressed shaders via native Windows XPRESS-HUFF, `1.43×` faster in `v1.4.5+`) for RX 6000 GPUs. |
| **Dynamic MFG (`DFG`) & Fixed `2×–6×`** | 11 parametric optical-flow `pass190(t)` kernels (`t = 1/6, 1/5, 1/4, 1/3, 2/5, 1/2, 3/5, 2/3, 3/4, 4/5, 5/6`) with **Dynamic MFG (`DFG`)** scaling `2× ↔ 3× ↔ 4× ↔ 5× ↔ 6×` to fill your VRR ceiling (or custom target FPS up to `600`) at `~0.00 ms` jitter, plus lazy per-mode VRAM ring allocation. |
| **Auto / Off / Manual VRR Cap** | Live `[Home]` menu 3-state cycle: **`AUTO`** (syncs to active monitor Hz every second), **`OFF (UNCAPPED MAX)`** (disables VRR limiter for maximum uncapped FPS / benchmarking), and **`MAN <Hz>`** (`30–600 Hz`). |
| **Uniform `1/N` & Absolute Pacer** | Runtime patch across all **5/5** compiled SwapChain pacer copies in FSR 4.0.2 (`2×..6×`: exact `1/N` spacing with 12-backbuffer DXGI depth) using an **Early-G0 + Absolute-Deadline Pacer** so RDNA 2 sustains full GPU utilization (`3×–6×`) alongside `0.00 ms` jitter and zero-stall reset on mode changes. |
| **AMD Anti-Lag 2 Interop** | Tags extra `G1`/`G2` interpolated presents using AMD's SwapChain PrivateData interface (`INTERPOLATED 0x0C`) so Anti-Lag 2 maintains exact `1:1` real-frame accounting in `3×/4×` modes. |
| **Zero-Dependency DX12 Overlay** | Built-in CS 6.6 compute overlay (`Home` key) showing the active backend mode (`RDNA4 MODE (NATIVE FP8)` / `RDNA3 MODE (FP16)` / `RDNA2 MODE (SW-WMMA)`), live FPS, base/output frametime, jitter, GPU/MLFG timings, SDR/HDR10/scRGB transfer encoding, and instant INI auto-save. |
| **Universal Game Compatibility (v1.4.3)** | Works with games shipping FSR `4.0.1` / `3.1.x` FG DLLs (auto-upgrades via global `fsr402_core.dll` cache & legacy `OVERRIDE_VERSION` fallback), single-DLL monolithic `amd_fidelityfx_dx12.dll` games, and all DX12 SwapChain creation paths (`WRAP_DX12` e.g. Cyberpunk 2077, `NEW_DX12`, `FOR_HWND_DX12`), with 1-click `install_game.bat`. |
| **Windows 10 & 11 + Safe Guards** | Unlocks Windows 10 support, verifies `_orig.dll` via `bcrypt.dll` SHA-256, and includes a clean `>4K` fallback guard and safe SwapChain teardown. |

---

## Architecture Overview

```mermaid
flowchart LR
    Game["Game Engine (DX12 + FFX API)"] --> Wrapper["src/wrapper.cpp\n(FFX Proxy & D3D12 Hooks)"]
    Wrapper --> Orig["Official AMD FSR 4.0.2\n(..._orig.dll, user-supplied)"]
    Wrapper --> R4["RDNA 4 Backend\n100% Native FP8 (Zero Emulation)"]
    Wrapper --> R3["RDNA 3/3.5 Backend\nFP8->FP16 Island + 45 HW-WMMA"]
    Wrapper --> R2["RDNA 2 Backend\n93 Pure SM 6.6 SWM Shaders"]
    Wrapper --> MFG["src/mfg_swapchain.h\nDFG / 2x-6x Burst + 5/5 Pacer Hook + Anti-Lag 2"]
    MFG --> Pass190["Parametric pass190(t)\nt = 1/6, 1/5, 1/4, 1/3, 2/5, 1/2, 3/5, 2/3, 3/4, 4/5, 5/6"]
    MFG --> Overlay["src/mfg_overlay.h\nDX12 Compute [Home] UI"]
    MFG --> DXGI["Real DXGI SwapChain4\n(12 Backbuffers, VRR-Safe)"]
```

For full technical details (memory layouts, DXIL→HLSL lowering, pacer hook ABI, and Anti-Lag 2 protocol), see [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
For benchmarks comparing FSR 4.0.2 MLFG vs FSR 3.1.6 *(measured exclusively on RX 7800 XT — 1440p)*, see [docs/BENCHMARKS.md](docs/BENCHMARKS.md).

---

## In-Game Controls

| Key | Action |
| :--- | :--- |
| **`Home`** | Show / hide the interactive Dynamic MFG overlay menu |
| **`↑` / `↓`** | Select menu row (`MODE` / `VRR CAP` / `DFG TARGET` / `COLLECT LOG`) |
| **`←` / `→`** | Switch mode (`DFG / 2× / 3× / 4× / 5× / 6×`) or adjust manual Hz / target FPS (`Shift` for fast/fine step) |
| **`Space` / `Enter`** | Cycle **`VRR CAP`**, toggle **`DFG TARGET`**, or run **`COLLECT LOG [ENTER]`** when selected (writes a diagnostic `mlfg_log_YYYYMMDD_HHMMSS.txt` with system/GPU/driver info, backend, INI settings, and the last 10–30s frametime/jitter snapshot in the game/DLL folder; disabled/dimmed if `Telemetry=0`) |
| **`1–6` / `0–9` / `Backspace`** | Press `1–6` on `MODE` for `DFG / 2×–6×`, or type exact manual Hz (`30–600`) / DFG target FPS (`40–600`) |
| **`F12` / `F9–F11` / `Shift+F10–F11`** | Direct global hotkeys: **`F12`**=`DFG`, **`F9`**=`2×`, **`F10`**=`3×`, **`F11`**=`4×`, **`Shift+F10`**=`5×`, **`Shift+F11`**=`6×` (auto-saved) |
| **`F8`** | Toggle compact status badge |
| **`F7`** | Start/stop live multi-mode benchmark recording (`FG=OFF`, `2×–6×`, `DFG`); saves `rdna_mlfg_bench_<YYYYMMDD_HHMMSS>.csv` & `_report.txt` both next to the game `.exe` and in `%LOCALAPPDATA%\RDNA3-MLFG\` (plus automatic exit summary in `rdna_mlfg_benchmark_report.txt`) |

> When reporting an issue, attach the file generated via **Home → COLLECT LOG** (*Sorun bildirirken Home -> COLLECT LOG ile oluşan dosyayı ekleyin*).

### `[Home]` Overlay Mode Colors

| Mode | Accent Color | Hex |
| :--- | :--- | :--- |
| **`DFG`** | Purple / Violet | `#C266FA` |
| **`2×`** | Cyan / Sky Blue | `#33B8FA` |
| **`3×`** | Emerald Green | `#2EE694` |
| **`4×`** | Amber / Orange | `#FAAD2E` |
| **`5×`** | Coral Red | `#FA5C3D` |
| **`6×`** | Magenta / Pink | `#FA389E` |

> Color is only a visual helper hint; the actual mode and active architecture (`RDNA4 MODE (NATIVE FP8)` / `RDNA3 MODE (FP16)` / `RDNA2 MODE (SW-WMMA)`) are always displayed in text *(Renk yardımcı ipucudur, asıl bilgi yazıdır)*.

---

## Quick Installation (Players — No Compiler Required!)

1. Download **`rdna-fsr4-mfg-v1.5.1.1-release.zip`** and extract it to any folder (e.g. `C:\RDNA-MLFG\`).
2. **GPU-Automatic Setup:**
   - **RDNA 4 (`RX 9060 / 9070 / 9070 XT`):** **No shader packs or `setup_shaders.bat` needed!** Because RDNA 4 runs 100% Native AMD FP8 MLFG with zero emulation, simply drag & drop your game folder directly onto **`install_game.bat`** (only requires an official FSR 4.0.2 DLL if the game shipped with an older FSR `3.1.x / 4.0.1` DLL).
   - **RDNA 3 / 3.5 (`RX 7000`, ROG Ally `780M / 890M / 8060S`) & RDNA 2 (`RX 6000`) — One-time global setup:** Double-click **`setup_shaders.bat`** once:
     - Automatically scans Steam libraries, Downloads, and Desktop for your official AMD FSR **4.0.2** `amd_fidelityfx_framegeneration_dx12.dll` (`~28.3 MB` — **not** this project's `~2 MB` proxy DLL!), or opens a native Windows File Picker if not found automatically.
     - Locates/downloads Microsoft's open-source `dxc.exe`, builds `rdna3_island.bin` + `rdna2_shaders.bin` locally in ~15 seconds, and caches everything in `%LOCALAPPDATA%\RDNA3-MLFG\` (once per PC for all games).
3. **Install into any game — double-click `install_game.bat`** (opens a Windows Folder Picker) or drag & drop the game folder onto `install_game.bat`:
   - Auto-detects your GPU generation, plus modular FG DLLs (`4.0.2`, `4.0.1`, `3.1.x`), single monolithic `amd_fidelityfx_dx12.dll` games, and `amd_fidelityfx_loader_dx12.dll` layouts (searching up to 3 levels deep).
   - Backs up the original DLL to `.dll.old` and installs the Universal proxy DLL + `rdna3_mlfg.ini`. (Supports `-Uninstall` to restore cleanly.)
4. Launch the game, enable **FSR Frame Generation** in-game, and press **`Home`** to switch between `DFG`, `2×`, `3×`, `4×`, `5×`, and `6×` (and toggle `VRR CAP`: `AUTO / OFF / MAN`).

> Türkçe kurulum rehberi için: [docs/INSTALL_TR.md](docs/INSTALL_TR.md)

---

## Building From Source (Developers — Zero AMD Dependency)

### Prerequisites
- **Windows 10 / 11 (x64)**
- **MinGW-w64 / w64devkit** (`g++` with C++17 support and `windres`)
- **DirectX Shader Compiler (`dxc.exe`)** (from Windows SDK or [DirectXShaderCompiler releases](https://github.com/microsoft/DirectXShaderCompiler/releases))

### One-Command Build
Building the distributable `amd_fidelityfx_framegeneration_dx12.dll` and `tools_bin\` requires **no AMD DLL at all**:
```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1
```

To also run the end-to-end 720p live DX12 SwapChain verification suite (`DFG / 2×–6×` + `ResizeBuffers`), pass your local official AMD FSR 4.0.2 DLL:
```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1 `
    -OrigDll "C:\path\to\official\amd_fidelityfx_framegeneration_dx12.dll" `
    -RunTests
```

Optional flags:
- `-DxcPath <path>`: Explicitly specify `dxc.exe` if not on `PATH` or in Windows SDK.
- `-MingwBin <dir>`: Explicitly specify the MinGW-w64 `bin` folder.
- `-SkipShaders`: Fast incremental C++ rebuild when `build/generated/` is already populated.
- `-Jobs <N>`: Parallel DXC worker count (default `8`).

---

## Repository Layout

```text
├── src/                      # Runtime thin wrapper, MFG SwapChain engine, DX12 overlay
│   ├── wrapper.cpp           # FFX API proxy, FP8->FP16 converter, D3D12 PSO/buffer hooks
│   ├── mfg_swapchain.h       # 2x/3x/4x burst engine, 5/5 pacer hook, Anti-Lag 2 0x0C tagger
│   ├── mfg_overlay.h         # DX12 CS 6.6 overlay renderer & hotkey controller
│   ├── exports.def           # Official FFX API exports
│   └── version.rc            # DLL version metadata (zero embedded derived shader packs)
├── tools/                    # Source shader transpilers, HLSL generators & packers
├── tests/                    # Lightweight 720p DX12 SwapChain 2x/3x/4x verification harness
├── third_party/ffx_sdk/      # Official MIT-licensed AMD FidelityFX SDK API headers
├── config/                   # Documented sample rdna3_mlfg.ini
├── scripts/                  # build.ps1 (zero-AMD DLL build) & setup_shaders.bat/.ps1 (1-click local setup)
└── docs/                     # Architecture deep dive, RX 7800 XT benchmarks, TR install guide
```

---

## Verification Status

- **720p DX12 SwapChain Harness (`tests/test_mfg_swapchain.cpp`)**: Passes `2×` (`48` presents), `3×` (`71`), `4×` (`94`), `5×` (`117`), `6×` (`140`), `ResizeBuffers`, and `devRem=0x00000000` (`bufCount=3→12`) with `5/5` SwapChain pacer copies patched and zero forbidden runtime DLL imports (`objdump -p` static audit).
- **RX 7800 XT Only — 1440p Synthetic & Real-Game Testing (Cyberpunk 2077)** *(all benchmark numbers in this repository were captured solely on an RX 7800 XT; other GPUs, including RDNA 4, have not yet been formally benchmarked)*:
  - **Accuracy**: `100%` bit-exact (`PSNR = 999.00 dB`, `0 diffPx`, `0 NaN / 0 Inf`) across both RDNA 3 (`v1.4.6` `-11.7%` / `1.276 ms` dispatch sum) and RDNA 2 (`v1.4.5` `-29.9%` / `2.227 ms` dispatch sum) kernel pipelines.
  - **VRR-Capped Pacing**: `0.03 ms` sub-frame jitter in `4×` (`57.9 Base → 231.6 Out FPS` @ 240 Hz).
  - **Uncapped (`VRR: OFF`) Throughput**: `Avg 92.14 Base FPS` (`Min 81.23 / Max 109.50`) delivering **`277–325 FPS` in `3×`** and **`335–412.6 FPS` in `4×`** (menus up to `722.5 FPS`) with zero stalls or device removals.

---

## Privacy & Telemetry (Gizlilik ve Telemetri)

- **What is measured locally:** FPS (`Base` / `Out`), frametime, jitter, D3DKMT GPU utilization %, optional hardware DX12 `ID3D12QueryHeap` MLFG GPU ms, VRAM usage/budget, GPU name & vendor/device ID, selected backend path, driver/OS/CPU/RAM info, display/render/HDR resolution, and read-only game graphics config summaries.
- **Zero network activity:** All logs (`rdna_mlfg.log`), benchmark reports (`rdna_mlfg_benchmark_report.txt`), and `[F7]` CSV exports remain **exclusively on your local disk** (game folder and `%LOCALAPPDATA%\RDNA3-MLFG\`). The wrapper contains **zero network calls** and never transmits any data.
- **Full opt-out via `rdna3_mlfg.ini`:** Set `Telemetry=0` to disable metric collection, session reports, and `[F7]` CSV recording, and set `GpuTimestamps=0` to completely disable `ID3D12QueryHeap` GPU timestamp queries and `ResolveQueryData` (or `DisableLog=1` to disable `rdna_mlfg.log`).

---

## Disclaimer & License

This project is an independent open-source research and compatibility wrapper licensed under the [MIT License](LICENSE).
"AMD", "Radeon", "RDNA", and "FidelityFX" are trademarks of Advanced Micro Devices, Inc. This project is not affiliated with or endorsed by AMD.
`third_party/ffx_sdk/` contains official AMD FidelityFX SDK C headers redistributed under their original MIT License.

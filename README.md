# RDNA MLFG + Multi-Frame Generation

[![Latest Release](https://img.shields.io/github/v/release/umutcancil/rdna-fsr4mfg?label=Release&color=c266fa)](https://github.com/umutcancil/rdna-fsr4mfg/releases/latest)
[![CI Build & Audit](https://github.com/umutcancil/rdna-fsr4mfg/actions/workflows/ci.yml/badge.svg)](https://github.com/umutcancil/rdna-fsr4mfg/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11%20DX12-0078D6)](README.md)

DirectX 12 wrapper and Multi-Frame Generation engine (`DFG`, `2×`–`6×`) for AMD FidelityFX FSR 4.0.2 MLFG across RDNA 4, RDNA 3/3.5, and RDNA 2 GPUs, without requiring OptiScaler.

> [!CAUTION]
> **Single-Player Only:** This project uses DLL proxying, DX12 PSO/SwapChain hooks, and runtime memory patches. Do not use it in multiplayer or anti-cheat protected games (EAC, BattlEye, Ricochet, Vanguard, VAC, etc.).

> [!IMPORTANT]
> **Source-Only & Zero AMD Binaries:** This repository and its releases contain only original C++, HLSL, and PowerShell scripts (`amd_fidelityfx_framegeneration_dx12.dll`, `~2.2 MB`), with zero proprietary AMD DLLs, weights, or derived DXIL blobs. On RDNA 3/3.5 and RDNA 2, local shader packs (`rdna3_island.bin`, `rdna2_shaders.bin`) are compiled on your PC by `setup_shaders.bat` using your own official AMD FSR 4.0.2 DLL.

---

## Supported GPUs & Test Coverage

| Architecture | GPUs | Execution Backend | Test Status |
| :--- | :--- | :--- | :--- |
| RDNA 4 | RX 9060 / 9070 / 9070 XT | Native hardware FP8 WMMA + `DFG / 2×–6×` MFG hook (`no shader pack`) | **Untested on hardware** — community testers wanted ([submit RDNA 4 report](.github/ISSUE_TEMPLATE/rdna4_test_report.yml)) |
| RDNA 3 / 3.5 | RX 7000, ROG Ally 780M / 890M / 8060S | FP8→FP16 shadow island + 45 HW-WMMA kernels (`1.38–1.40 ms` @ 1440p) | Benchmarked on **RX 7800 XT** (synthetic DX12 + **Cyberpunk 2077** 1440p) |
| RDNA 2 | RX 6000 | 93 SM 6.6 Software-WMMA (`dot2add`) shaders (`rdna2_shaders.bin`) | Transpiler numerical check verified (`0 NaN/Inf`); **no formal multi-game hardware benchmark yet** |

<p align="center">
  <img src="docs/assets/overlay_preview.png" alt="RDNA MLFG [Home] DX12 compute overlay showing active backend mode, metrics, and controls" width="640">
</p>

*Built-in DX12 compute overlay (`Home` key): displays the active architecture (`RDNA4 MODE`, `RDNA3 MODE`, or `RDNA2 MODE`), multiplier (`DFG / 2×–6×`), VRR cap, live frame times, jitter, GPU/MLFG timings, and `COLLECT LOG [ENTER]`.*

---

## Quick Installation (No Compiler Required)

1. Download **`rdna-fsr4-mfg-v1.5.1.1-release.zip`** from [Releases](https://github.com/umutcancil/rdna-fsr4mfg/releases/latest) and extract it (for example, `C:\RDNA-MLFG\`).
2. **Prepare Shaders (by GPU architecture):**
   - **RDNA 4 (RX 9000):** Skip `setup_shaders.bat` — RDNA 4 uses native AMD FP8 MLFG with zero emulation.
   - **RDNA 3 / 3.5 & RDNA 2:** Double-click **`setup_shaders.bat`** once per PC. It locates your official AMD FSR 4.0.2 `amd_fidelityfx_framegeneration_dx12.dll` (`~28.3 MB`, not the `~2.2 MB` proxy DLL), runs Microsoft `dxc.exe`, and caches `rdna3_island.bin`, `rdna2_shaders.bin`, and `fsr402_core.dll` in `%LOCALAPPDATA%\RDNA3-MLFG\`.
3. **Install into a Game:** Double-click **`install_game.bat`** (or drag and drop the game folder onto it). It detects modular FG (`4.0.2 / 4.0.1 / 3.1.x`) and monolithic `amd_fidelityfx_dx12.dll` layouts, backs up originals to `.dll.old`, and copies the proxy DLL + `rdna3_mlfg.ini`. Use `-Uninstall` to revert cleanly.
4. Launch the game, enable **FSR Frame Generation**, and press **`Home`** to switch between `DFG`, `2×`, `3×`, `4×`, `5×`, and `6×` or cycle `VRR CAP` (`AUTO / OFF / MAN`).

> Türkçe kurulum rehberi için: [docs/INSTALL_TR.md](docs/INSTALL_TR.md)

---

## Core Capabilities

- **Multi-Frame Generation (`DFG / 2×–6×`):** 11 parametric optical-flow `pass190(t)` kernels (`t = 1/6, 1/5, 1/4, 1/3, 2/5, 1/2, 3/5, 2/3, 3/4, 4/5, 5/6`) with dynamic scaling (`DFG`, `2×` through `6×`) targeting your VRR ceiling or custom FPS (`40–600`), plus lazy per-mode VRAM ring allocation.
- **Uniform `1/N` Early-G0 Pacer:** Patches all 5 compiled SwapChain pacer copies in FSR 4.0.2 with a 12-backbuffer DXGI depth and Early-G0 + Absolute-Deadline pacing so RDNA 2 maintains GPU utilization across `3×–6×` while keeping measured sub-frame jitter down to `0.03 ms` (observed on RX 7800 XT at 240 Hz VRR-capped `4×`).
- **Auto / Off / Manual VRR Limiter:** Cycle `AUTO` (tracks active monitor refresh rate), `OFF (UNCAPPED MAX)` for uncapped benchmarking, or `MAN <Hz>` (`30–600 Hz`).
- **AMD Anti-Lag 2 Interop:** Tags extra interpolated presents (`G1–G4`) via `INTERPOLATED (0x0C)` PrivateData in `3×–6×` modes to maintain 1:1 real-frame pacing balance.
- **In-Game DX12 Compute Overlay:** Displays the detected backend (`RDNA4 MODE (NATIVE FP8)`, `RDNA3 MODE (FP16)`, or `RDNA2 MODE (SW-WMMA)`), SDR/HDR10/scRGB transfer handling, hardware GPU timestamps (`ID3D12QueryHeap`), and auto-saves changes to `rdna3_mlfg.ini`.
- **Broad DX12 Game Hook Coverage & Windows 10 Support:** Handles `WRAP_DX12` (e.g., Cyberpunk 2077), `NEW_DX12`, and `FOR_HWND_DX12` SwapChain paths, unlocks Windows 10 support, verifies `_orig.dll` via `bcrypt.dll` SHA-256, and includes a `>4K` safety fallback.

---

## Architecture Overview

```mermaid
flowchart LR
    Game["Game Engine (DX12 + FFX API)"] --> Wrapper["src/wrapper.cpp\n(FFX Proxy & D3D12 Hooks)"]
    Wrapper --> Orig["Official AMD FSR 4.0.2\n(..._orig.dll, user-supplied)"]
    Wrapper --> R4["RDNA 4 Backend\nNative FP8 (Zero Emulation)"]
    Wrapper --> R3["RDNA 3/3.5 Backend\nFP8->FP16 Island + 45 HW-WMMA"]
    Wrapper --> R2["RDNA 2 Backend\n93 SM 6.6 SWM Shaders"]
    Wrapper --> MFG["src/mfg_swapchain.h\nDFG / 2x-6x + 5/5 Pacer Hook + Anti-Lag 2"]
    MFG --> Pass190["Parametric pass190(t)\nt = 1/6, 1/5, 1/4, 1/3, 2/5, 1/2, 3/5, 2/3, 3/4, 4/5, 5/6"]
    MFG --> Overlay["src/mfg_overlay.h\nDX12 Compute [Home] UI"]
    MFG --> DXGI["Real DXGI SwapChain4\n(12 Backbuffers, VRR-Safe)"]
```

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for memory layouts, DXIL-to-HLSL lowering, pacer ABI details, and Anti-Lag 2 interop. See [docs/BENCHMARKS.md](docs/BENCHMARKS.md) for RX 7800 XT 1440p measurements comparing FSR 4.0.2 MLFG vs FSR 3.1.6.

---

## In-Game Controls

| Key | Action |
| :--- | :--- |
| `Home` | Show or hide the overlay menu |
| `↑` / `↓` | Select row (`MODE`, `VRR CAP`, `DFG TARGET`, or bottom-right `COLLECT LOG`) |
| `←` / `→` | Change mode (`DFG / 2×–6×`) or adjust manual Hz / target FPS (`Shift` for coarse step) |
| `Space` / `Enter` | Cycle `VRR CAP`, toggle `DFG TARGET`, or run `COLLECT LOG [ENTER]` when selected (writes `mlfg_log_YYYYMMDD_HHMMSS.txt` next to the game/DLL with GPU/driver/backend/INI info and the last 10–30s frametime/jitter snapshot; disabled when `Telemetry=0`) |
| `1–6` / `0–9` / `Backspace` | Select `DFG / 2×–6×` on `MODE`, or type manual Hz (`30–600`) / DFG target FPS (`40–600`) |
| `F12` / `F9–F11` / `Shift+F10–F11` | Global mode shortcuts (`F12`=DFG, `F9`=2×, `F10`=3×, `F11`=4×, `Shift+F10`=5×, `Shift+F11`=6×) |
| `F8` | Toggle compact status badge |
| `F7` | Start/stop multi-mode benchmark capture (`FG=OFF`, `2×–6×`, `DFG`); writes `rdna_mlfg_bench_<YYYYMMDD_HHMMSS>.csv` & `_report.txt` both next to the game `.exe` and in `%LOCALAPPDATA%\RDNA3-MLFG\` (plus `rdna_mlfg_benchmark_report.txt` on exit) |

> When reporting an issue, attach the file generated via **Home -> COLLECT LOG** (*Sorun bildirirken Home -> COLLECT LOG ile oluşan dosyayı ekleyin*).

### `[Home]` Overlay Mode Colors

| Mode | Accent Color | Hex |
| :--- | :--- | :--- |
| `DFG` | Purple / Violet | `#C266FA` |
| `2×` | Cyan / Sky Blue | `#33B8FA` |
| `3×` | Emerald Green | `#2EE694` |
| `4×` | Amber / Orange | `#FAAD2E` |
| `5×` | Coral Red | `#FA5C3D` |
| `6×` | Magenta / Pink | `#FA389E` |

> Color is only a visual helper hint; the actual mode and active architecture (`RDNA4 MODE (NATIVE FP8)` / `RDNA3 MODE (FP16)` / `RDNA2 MODE (SW-WMMA)`) are always displayed in text *(Renk yardımcı ipucudur, asıl bilgi yazıdır)*.

---

## Building From Source (Zero AMD Dependency)

### Prerequisites
- Windows 10 / 11 (x64)
- MinGW-w64 / w64devkit (`g++` C++17 and `windres`)
- DirectX Shader Compiler (`dxc.exe`) from the Windows SDK or [DirectXShaderCompiler releases](https://github.com/microsoft/DirectXShaderCompiler/releases)

### Build Commands
Build `amd_fidelityfx_framegeneration_dx12.dll` and `tools_bin\` without any proprietary DLL:
```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1
```

To also run the 720p DX12 SwapChain verification suite (`DFG / 2×–6×` + `ResizeBuffers`), pass your official AMD FSR 4.0.2 DLL:
```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1 `
    -OrigDll "C:\path\to\official\amd_fidelityfx_framegeneration_dx12.dll" `
    -RunTests
```

Optional flags: `-DxcPath <path>`, `-MingwBin <dir>`, `-SkipShaders`, `-Jobs <N>` (default `8`).

---

## Repository Layout

```text
├── src/                      # Runtime thin wrapper, MFG SwapChain engine, DX12 overlay
│   ├── wrapper.cpp           # FFX API proxy, FP8->FP16 converter, D3D12 PSO/buffer hooks
│   ├── mfg_swapchain.h       # DFG / 2x-6x engine, 5/5 pacer hook, Anti-Lag 2 0x0C tagger
│   ├── mfg_overlay.h         # DX12 CS 6.6 overlay renderer & hotkey controller
│   ├── mfg_telemetry.h       # GPU timestamps, VRAM polling, CSV/report & COLLECT LOG writer
│   ├── exports.def           # Official FFX API exports
│   └── version.rc            # DLL version metadata (zero embedded shader packs)
├── tools/                    # Source shader transpilers, HLSL generators & packers
├── tests/                    # 720p DX12 SwapChain verification & overlay render test harness
├── third_party/ffx_sdk/      # Official MIT-licensed AMD FidelityFX SDK API headers
├── config/                   # Documented sample rdna3_mlfg.ini
├── scripts/                  # build.ps1, setup_shaders.bat/.ps1, install_game.bat/.ps1
└── docs/                     # Architecture deep dive, RX 7800 XT benchmarks, TR install guide
```

---

## Verification & Known Scope

- **Static & DX12 Harness Checks:** `tests/test_mfg_swapchain.cpp` passes `ResizeBuffers` (`hr=0x00000000`, `devRem=0x00000000`) and live SwapChain presentation (`bufCount=3→12`) across `2×–6×` with `5/5` pacer hooks patched and zero forbidden runtime DLL imports (`objdump -p`).
- **Real-Hardware Scope (RX 7800 XT + Cyberpunk 2077 Only):**
  - **Shader Output:** Both RDNA 3 (`1.276 ms` offline kernel sum) and RDNA 2 (`2.227 ms` offline kernel sum) pass offline numerical verification (`0 NaN / 0 Inf`) against stock FSR 4.0.2 reference tensors on RX 7800 XT.
  - **Pacing & Frame Rates (Cyberpunk 2077 1440p, RX 7800 XT):** `0.03 ms` measured sub-frame jitter in VRR-capped `4×` (`57.9 Base → 231.6 Out FPS` @ 240 Hz); uncapped (`VRR: OFF`) `92.14` avg base FPS scaled to `277–325 FPS` (`3×`) and `335–412.6 FPS` (`4×`).
  - **Untested / Pending Hardware Reports:** RDNA 4 (`RX 9060 / 9070 / 9070 XT`) is untested on physical silicon, and RDNA 2 (`RX 6000`) has no formal multi-game benchmark suite yet. Multi-game real-world compatibility beyond Cyberpunk 2077 relies on community reports.

---

## Privacy & Telemetry (Gizlilik ve Telemetri)

- **What is measured locally:** FPS (`Base` / `Out`), frametime, jitter, D3DKMT GPU utilization %, optional `ID3D12QueryHeap` MLFG GPU ms, VRAM usage/budget, GPU name & vendor/device ID, selected backend path, driver/OS/CPU/RAM info, display/render/HDR resolution, and read-only game graphics config summaries.
- **Zero network activity:** All logs (`rdna_mlfg.log`), benchmark reports (`rdna_mlfg_benchmark_report.txt`), `[F7]` CSV exports, and `COLLECT LOG` snapshots (`mlfg_log_*.txt` with `%USERPROFILE%` path masking) stay on your local disk. The wrapper performs zero network calls.
- **Opt-out via `rdna3_mlfg.ini`:** Set `Telemetry=0` to disable metric collection, reports, CSV export, and `COLLECT LOG`; set `GpuTimestamps=0` to disable `ID3D12QueryHeap` / `ResolveQueryData` calls; set `DisableLog=1` to stop writing `rdna_mlfg.log`.

---

## Disclaimer & License

Open-source research and compatibility wrapper licensed under the [MIT License](LICENSE).  
"AMD", "Radeon", "RDNA", and "FidelityFX" are trademarks of Advanced Micro Devices, Inc. This project is not affiliated with or endorsed by AMD. `third_party/ffx_sdk/` redistributes official AMD FidelityFX SDK C headers under their original MIT License.

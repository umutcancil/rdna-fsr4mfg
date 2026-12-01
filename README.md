# RDNA MLFG + Multi-Frame Generation

[![Latest Release](https://img.shields.io/github/v/release/umutcancil/rdna-fsr4mfg?label=Release&color=c266fa)](https://github.com/umutcancil/rdna-fsr4mfg/releases/latest)
[![CI Build & Audit](https://github.com/umutcancil/rdna-fsr4mfg/actions/workflows/ci.yml/badge.svg)](https://github.com/umutcancil/rdna-fsr4mfg/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11%20DX12-0078D6)](README.md)

This project is an open-source DirectX 12 wrapper and Multi-Frame Generation engine (`DFG`, `2×`–`6×`) for AMD FidelityFX FSR 4.0.2 MLFG, built without requiring OptiScaler. It targets single-player PC gamers using AMD RDNA 4, RDNA 3/3.5, and RDNA 2 GPUs on Windows 10 or Windows 11. To use it, you need the release archive (`amd_fidelityfx_framegeneration_dx12.dll`, `~2.2 MB`) and your own user-supplied official AMD FSR 4.0.2 DLL.

> [!CAUTION]
> **Single-Player Only — Anti-Cheat Warning:** This project uses DLL proxying, DirectX 12 PSO/SwapChain hooking, and runtime in-memory patching. Do not use it in online or multiplayer games protected by anti-cheat software (Easy Anti-Cheat, BattlEye, Ricochet, Vanguard, VAC, etc.), as it may trigger detection and result in a permanent account ban.

> [!IMPORTANT]
> **Source-Only & Zero AMD Binaries:** Neither this repository nor its binary releases contain any AMD DLLs, neural weights, or derived DXIL shaders. On RDNA 3/3.5 and RDNA 2, local shader packs (`rdna3_island.bin` and `rdna2_shaders.bin`) are compiled on your PC by `setup_shaders.bat` from your own official AMD FSR 4.0.2 DLL.

---

## Highlights

| Feature | Summary |
| :--- | :--- |
| RDNA 4 Native Backend | Detects hardware FP8 WMMA GPUs and runs native AMD MLFG with our `DFG / 2×–6×` MFG layer using no shader packs (untested on hardware). |
| RDNA 3 / 3.5 Backend | Converts FP8 island weights to FP16 on a shadow buffer and replaces hot passes with hardware FP16 WMMA kernels. |
| RDNA 2 Backend | Compiles DXIL MLFG passes into standard SM 6.6 Software-WMMA shaders loaded from `rdna2_shaders.bin`. |
| Multi-Frame Generation (`DFG / 2×–6×`) | Inserts interpolated sub-frames dynamically (`DFG`) or at fixed `2×` through `6×` multipliers with lazy VRAM ring allocation. |
| Uniform `1/N` Early-G0 Pacer | Patches all 5 FSR 4.0.2 SwapChain pacer copies with 12 DXGI backbuffers and Early-G0 deadline pacing to keep frame delivery even. |
| Auto / Off / Manual VRR Cap | Cycles live between monitor refresh auto-tracking (`AUTO`), uncapped output (`OFF`), and a manual `30–600 Hz` ceiling (`MAN`). |
| AMD Anti-Lag 2 Interop | Marks extra interpolated presents via AMD's SwapChain PrivateData interface so Anti-Lag 2 keeps 1:1 real-frame pacing balance. |
| In-Game DX12 Overlay (`Home`) | Shows the active backend label, multiplier, frame timings, HDR transfer handling, GPU timestamps, and `COLLECT LOG [ENTER]`. |
| DX12 Game Hook & OS Support | Intercepts standard and monolithic FidelityFX DX12 layouts, unlocks Windows 10, verifies `_orig.dll`, and includes a `>4K` safety guard. |

<p align="center">
  <img src="docs/images/overlay.png" alt="RDNA MLFG [Home] DX12 overlay screenshot" width="640">
</p>

*In-game `[Home]` DX12 compute overlay (`docs/images/overlay.png`; animated GIFs or updated UI previews can be added under `docs/images/`).*

---

## Architecture Overview

```mermaid
flowchart LR
    Game["Game Engine (DX12 + FFX API)"] --> Wrapper["src/wrapper.cpp\n(FFX Proxy & D3D12 Hooks)"]
    Wrapper --> Orig["Official AMD FSR 4.0.2\n(..._orig.dll, user-supplied)"]
    Wrapper --> R4["RDNA 4 Backend\nNative FP8 (Zero Emulation)"]
    Wrapper --> R3["RDNA 3/3.5 Backend\nFP8->FP16 Island + HW-WMMA"]
    Wrapper --> R2["RDNA 2 Backend\nSM 6.6 Software-WMMA"]
    Wrapper --> MFG["src/mfg_swapchain.h\nDFG / 2x-6x + 5/5 Pacer Hook + Anti-Lag 2"]
    MFG --> Pass190["Parametric pass190(t)\n11 variants: t = 1/6..5/6"]
    MFG --> Overlay["src/mfg_overlay.h\nDX12 Compute [Home] UI"]
    MFG --> DXGI["Real DXGI SwapChain4\n(12 Backbuffers, VRR-Safe)"]
```

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for memory layouts, pass/kernel counts, DXIL-to-HLSL lowering, SwapChain hook paths, `bcrypt.dll` verification, and Anti-Lag 2 protocol details.  
See [docs/BENCHMARKS.md](docs/BENCHMARKS.md) for RX 7800 XT 1440p measurements comparing FSR 4.0.2 MLFG vs FSR 3.1.6 and the hardware input-latency template.

---

## Quick Installation (No Compiler Required)

1. Download `rdna-fsr4-mfg-v1.5.1.1-release.zip` from [Releases](https://github.com/umutcancil/rdna-fsr4mfg/releases/latest) and extract it to a folder such as `C:\RDNA-MLFG\`.
2. Prepare shaders according to your GPU:
   - **RDNA 4 (RX 9000):** Skip `setup_shaders.bat` — no local shader packs are used.
   - **RDNA 3 / 3.5 & RDNA 2:** Double-click `setup_shaders.bat` once per PC. Point it to your official AMD FSR 4.0.2 `amd_fidelityfx_framegeneration_dx12.dll` (`~28.3 MB`, not the `~2.2 MB` proxy DLL) to build `rdna3_island.bin`, `rdna2_shaders.bin`, and `fsr402_core.dll` in `%LOCALAPPDATA%\RDNA3-MLFG\`.
3. Install into a game by double-clicking `install_game.bat` (or dragging the game folder onto it). It backs up original DLLs to `.dll.old` and installs the proxy DLL plus `rdna3_mlfg.ini`. Run `install_game.ps1 -Uninstall` to restore.
4. Launch the game, enable FSR Frame Generation in settings, and press `Home` to choose `DFG`, `2×`, `3×`, `4×`, `5×`, or `6×` and cycle `VRR CAP` (`AUTO / OFF / MAN`).

> Türkçe kurulum rehberi için: [docs/INSTALL_TR.md](docs/INSTALL_TR.md)

---

## Tested Hardware

Only configurations backed by evidence in this repository and its benchmark/verification logs are marked `Tested`.

| GPU Generation | Card | Game / Suite | Version | Status |
| :--- | :--- | :--- | :--- | :--- |
| RDNA 3 | AMD Radeon RX 7800 XT | Cyberpunk 2077 (1440p) & DX12 Synthetic/Benchmark Suite | v1.0.0–v1.5.1.1 | Tested |
| RDNA 3 / 3.5 | Other RX 7000 GPUs & 780M / 890M / 8060S APUs | — | — | Untested (`TODO` — reports welcome) |
| RDNA 2 | AMD Radeon RX 6000 Series | Offline shader numerical check only (`0 NaN/Inf`); live game pacing fixes unbenchmarked | v1.4.5–v1.5.1.1 | Untested in full game suite (`TODO`) |
| RDNA 4 | RX 9060 / 9070 / 9070 XT | Native FP8 + MFG-Only hook path | v1.4.8–v1.5.1.1 | Untested — [submit RDNA 4 report](.github/ISSUE_TEMPLATE/rdna4_test_report.yml) |

- **VRR-Capped Jitter (`RX 7800 XT`):** `0.03 ms` measured sub-frame jitter in `4×` (`57.9 Base → 231.6 Out FPS` @ 240 Hz).
- **Uncapped Throughput (`RX 7800 XT`, `VRR: OFF`):** `92.14` avg base FPS reaching `277–325 FPS` in `3×` and `335–412.6 FPS` in `4×` (up to `722.5 FPS` in menus).
- **DX12 Verification Harness (`tests/test_mfg_swapchain.cpp`):** Passes `ResizeBuffers` (`hr=0x00000000`, `devRem=0x00000000`), SwapChain presentation (`bufCount=3→12`) across `2×–6×`, and static `objdump -p` zero-MinGW-DLL audit.

### Compatible Games

| Game | API / FSR Layout | Tested GPU | Working Modes | Notes |
| :--- | :--- | :--- | :--- | :--- |
| Cyberpunk 2077 | DX12 (`WRAP_DX12`) | RX 7800 XT | DFG / 2×–4× (5×/6× `TODO`) | Primary test title at 1440p; `Home` overlay and VRR cap verified |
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
| `↑` / `↓` | Select menu row (`MODE`, `VRR CAP`, `DFG TARGET`, or bottom-right `COLLECT LOG`) |
| `←` / `→` | Switch mode (`DFG / 2×–6×`) or adjust manual Hz / target FPS (`Shift` for coarse step) |
| `Space` / `Enter` | Cycle `VRR CAP`, toggle `DFG TARGET`, or run `COLLECT LOG [ENTER]` when selected (writes `mlfg_log_YYYYMMDD_HHMMSS.txt` next to the game/DLL with GPU/driver/backend/INI info and the last 10–30s frametime/jitter snapshot; disabled if `Telemetry=0`) |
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

> Color is only a visual helper hint; the active mode and architecture (`RDNA4 MODE (NATIVE FP8)` / `RDNA3 MODE (FP16)` / `RDNA2 MODE (SW-WMMA)`) are always shown in text *(Renk yardımcı ipucudur, asıl bilgi yazıdır)*.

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
- **Binary Checksums & VirusTotal (`v1.5.1.1`):** Releases are compiled on GitHub Actions from public source and audited with `objdump -p`. You can compare local SHA-256 hashes (`Get-FileHash -Algorithm SHA256 .\amd_fidelityfx_framegeneration_dx12.dll`) against [`SHA256SUMS.txt`](https://github.com/umutcancil/rdna-fsr4mfg/releases/download/v1.5.1.1/SHA256SUMS.txt) or inspect VirusTotal:
  - `rdna-fsr4-mfg-v1.5.1.1-release.zip`: `9092d79ddd20c0e636e6ec53747a8c8dc0f3d6c14367463de131a49640739fe5` — [VirusTotal](https://www.virustotal.com/gui/file/9092d79ddd20c0e636e6ec53747a8c8dc0f3d6c14367463de131a49640739fe5)
  - `amd_fidelityfx_framegeneration_dx12.dll`: `40ac3a24ebb56c6c6e844d4ad457edfd29e3839582fc9d6314796584c8ccb99c` — [VirusTotal](https://www.virustotal.com/gui/file/40ac3a24ebb56c6c6e844d4ad457edfd29e3839582fc9d6314796584c8ccb99c)
  - *Note:* Unsigned DX12 proxy DLLs that patch runtime memory can occasionally trigger generic heuristic flags; compiling directly from source via `scripts/build.ps1` produces a deterministic local binary for full transparency.

---

## Disclaimer & License

This project is an independent open-source project under the [MIT License](LICENSE) and has **no affiliation with or endorsement from AMD**. You must provide your own copy of the official AMD FSR DLLs, and using them remains subject to their applicable AMD EULAs.  
"AMD", "Radeon", "RDNA", and "FidelityFX" are trademarks of Advanced Micro Devices, Inc. `third_party/ffx_sdk/` redistributes official AMD FidelityFX SDK C headers under their original MIT License.

# RDNA MLFG + Multi-Frame Generation (FSR 4.0.2 on RDNA 3 & RDNA 2)

An open-source DirectX 12 runtime wrapper, local shader transpilation pipeline, and **Multi-Frame Generation (`2× / 3× / 4×`)** engine that enables **AMD FidelityFX™ FSR 4.0.2 Machine-Learning Frame Generation (MLFG)** on **AMD RDNA 3** (Hardware FP16 WMMA) and **AMD RDNA 2** (Pure SM 6.6 Software-WMMA) — with an in-game DX12 compute overlay (`Home`), uniform `1/N` frame pacing, and **AMD Anti-Lag 2** compatibility, **without requiring OptiScaler**.

> [!CAUTION]
> **Single-Player Only — Anti-Cheat Warning**: This project uses DLL proxying, DirectX 12 PSO/SwapChain hooking, and runtime in-memory patching. **Do NOT use it in online or multiplayer games protected by Anti-Cheat** (Easy Anti-Cheat, BattlEye, Ricochet, Vanguard, VAC, etc.). Doing so may trigger anti-cheat detection and result in a permanent account ban.

> [!IMPORTANT]
> **Zero Proprietary Binaries / Zero Derived Shaders**: Neither this repository nor its binary releases contain **any AMD DLLs, model weights, or derived DXIL shaders**. The prebuilt `amd_fidelityfx_framegeneration_dx12.dll` (`~1.5 MB`) contains **only original C++ and HLSL code** and builds with zero AMD dependencies. The local shader packs (`rdna3_island.bin` and `rdna2_shaders.bin`) are generated **locally on your own PC** by double-clicking `setup_shaders.bat` against your own official AMD FSR 4.0.2 DLL.

---

## Highlights

| Capability | Details |
| :--- | :--- |
| **RDNA 3 Hardware FP16 WMMA** | Lossless OCP FP8 E4M3FN → IEEE 754 FP16 shadow island (`pass156..186`), 27 hand-optimized zero-`alloca` HW-WMMA kernels, and occupancy-tuned fused FasterNet passes (`~1.89–2.01 ms` @ 1440p on RX 7800 XT). |
| **RDNA 2 Pure SM 6.6 Backend** | Automated DXIL→HLSL Software-WMMA transpiler + 32-wide scalar-SMEM `dot2add` kernels (`93` compressed shaders via native Windows XPRESS-HUFF) for RX 6000 GPUs. |
| **Dynamic MFG (`DFG`) & Fixed `2×/3×/4×`** | Parametric optical-flow `pass190(t)` synthesis (`t = 0.25, 0.33, 0.50, 0.67, 0.75`) with **Dynamic MFG (`DFG`)** that automatically scales `2× ↔ 3× ↔ 4×` to fill your VRR ceiling (or custom target FPS) at `~0.00 ms` jitter. |
| **Auto / Manual Monitor-Hz VRR Cap** | Automatically syncs to the active desktop/game monitor's live refresh rate (Hz) every second, with live `[Home]` menu toggle to uncheck Auto and type/adjust a manual Hz cap (`30–500 Hz`). |
| **Uniform `1/N` Frame Pacing** | Runtime patch across all **5/5** compiled SwapChain pacer copies in FSR 4.0.2 (`2×: 1/2+1/2`, `3×: 1/3+2/3`, `4×: 1/4+3/4`) plus zero-stall instant 10-frame ring reset on mode changes. |
| **AMD Anti-Lag 2 Interop** | Tags extra `G1`/`G2` interpolated presents using AMD's SwapChain PrivateData interface (`INTERPOLATED 0x0C`) so Anti-Lag 2 maintains exact `1:1` real-frame accounting in `3×/4×` modes. |
| **Zero-Dependency DX12 Overlay** | Built-in CS 6.6 compute overlay (`Home` key) with live FPS, base/output frametime, jitter telemetry, SDR/HDR10/scRGB transfer encoding, and instant INI auto-save. |
| **Windows 10 & 11 + Safe Guards** | Unlocks Windows 10 support, verifies `_orig.dll` via `bcrypt.dll` SHA-256, and includes a clean `>4K` fallback guard and safe SwapChain teardown. |

---

## Architecture Overview

```mermaid
flowchart LR
    Game["Game Engine (DX12 + FFX API)"] --> Wrapper["src/wrapper.cpp\n(FFX Proxy & D3D12 Hooks)"]
    Wrapper --> Orig["Official AMD FSR 4.0.2\n(..._orig.dll, user-supplied)"]
    Wrapper --> R3["RDNA 3 Backend\nFP8->FP16 Island + 27 HW-WMMA"]
    Wrapper --> R2["RDNA 2 Backend\n93 Pure SM 6.6 SWM Shaders"]
    Wrapper --> MFG["src/mfg_swapchain.h\n2x/3x/4x Burst + 5/5 Pacer Hook + Anti-Lag 2"]
    MFG --> Pass190["Parametric pass190(t)\nt = 0.25, 0.33, 0.50, 0.67, 0.75"]
    MFG --> Overlay["src/mfg_overlay.h\nDX12 Compute [Home] UI"]
    MFG --> DXGI["Real DXGI SwapChain4\n(8 Backbuffers, VRR-Safe)"]
```

For full technical details (memory layouts, DXIL→HLSL lowering, pacer hook ABI, and Anti-Lag 2 protocol), see [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
For RX 7800 XT 1440p benchmarks comparing FSR 4.0.2 MLFG vs FSR 3.1.6, see [docs/BENCHMARKS.md](docs/BENCHMARKS.md).

---

## In-Game Controls

| Key | Action |
| :--- | :--- |
| **`Home`** | Show / hide the interactive Dynamic MFG overlay menu |
| **`↑` / `↓`** | Select menu row (`MODE` / `VRR CAP` / `DFG TARGET`) |
| **`←` / `→`** | Switch mode (`DFG / 2× / 3× / 4×`) or adjust manual Hz / target FPS (`Shift` for fast/fine step) |
| **`Space` / `Enter`** | Toggle **`[X] AUTO`** vs **`[ ] MANUAL`** checkboxes (VRR Cap Hz or DFG Target FPS) |
| **`0–9` / `Backspace`** | Type exact manual monitor Hz (`30–500`) or manual DFG target FPS (`40–500`) directly |
| **`F12` / `F9` / `F10` / `F11`** | Direct global hotkeys for **`DFG`** / **`2×`** / **`3×`** / **`4×`** (auto-saved to `rdna3_mlfg.ini`) |
| **`F8`** | Toggle compact status badge |

---

## Quick Installation (Players — No Compiler Required!)

1. Download the latest **`rdna3-rdna2-fsr4mfg-v1.3.0-release.zip`** from **GitHub Releases**.
2. Open your game's DX12 FidelityFX Frame Generation DLL folder (e.g. `bin64\`) and rename your official AMD FSR 4.0.2 core DLL:
   ```text
   amd_fidelityfx_framegeneration_dx12.dll  -->  amd_fidelityfx_framegeneration_dx12.dll.old
   ```
   *(Alternatively `amd_fidelityfx_framegeneration_dx12_orig.dll` is also supported.)*
3. Extract the release ZIP into the same folder (placing our `amd_fidelityfx_framegeneration_dx12.dll`, `rdna3_mlfg.ini`, `setup_shaders.bat`, `setup_shaders.ps1`, and `tools_bin\` next to `.dll.old`).
4. Double-click **`setup_shaders.bat`** once:
   - It automatically locates Microsoft's open-source `dxc.exe` (or downloads it automatically if missing) and generates `rdna3_island.bin` and `rdna2_shaders.bin` **locally on your PC** in ~15 seconds.
   - Packs are cached in `%LOCALAPPDATA%\RDNA3-MLFG\`, so you only need to run `setup_shaders.bat` **once** for all games on your PC!
5. Launch the game, enable **FSR Frame Generation** in-game, and press **`Home`** to switch between `2×`, `3×`, and `4×`.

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

To also run the end-to-end 720p live DX12 SwapChain verification suite (`2× / 3× / 4×` + `ResizeBuffers`), pass your local official AMD FSR 4.0.2 DLL:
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

- **720p DX12 SwapChain Harness (`tests/test_mfg_swapchain.cpp`)**: Passes `2×` (`48` presents), `3×` (`71` presents), `4×` (`94` presents), `ResizeBuffers`, and `devRem=0x00000000` with `5/5` SwapChain pacer copies patched.
- **RX 7800 XT 1440p Synthetic & Real-Game Testing**: Verified bit-exact `32.40 dB` PSNR (`0 NaN / 0 Inf`), `~1.89–2.01 ms` steady-state 1440p GPU cost, and `0.03 ms` jitter in `4×` (`57.9 Base → 231.6 Out FPS` @ 240 Hz).

---

## Disclaimer & License

This project is an independent open-source research and compatibility wrapper licensed under the [MIT License](LICENSE).
"AMD", "Radeon", "RDNA", and "FidelityFX" are trademarks of Advanced Micro Devices, Inc. This project is not affiliated with or endorsed by AMD.
`third_party/ffx_sdk/` contains official AMD FidelityFX SDK C headers redistributed under their original MIT License.

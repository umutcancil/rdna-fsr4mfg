# Contributing

Thank you for your interest in contributing to **rdna3-rdna2-fsr4mfg**!

## Clean-Room & Copyright Policy (Strict)

To keep this project legally safe and open-source:
- **Never commit proprietary binaries** (such as AMD's `amd_fidelityfx_framegeneration_dx12.dll` or any extracted model weights).
- **Never commit derived DXIL shader blobs** (`island_shaders_4k.h`, `rdna2_shaders.bin`, `.dxbc`, `.dxil`, `.ll`). All shader artifacts must be generated reproducibly from source via `scripts/build.ps1`.
- Only submit clean-room C++, HLSL, PowerShell, documentation, and MIT/permissively-licensed code.

## Development Workflow

1. Fork the repository and create a feature branch from `main`.
2. Build and run the lightweight 720p DX12 SwapChain verification suite:
   ```powershell
   powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1 `
       -OrigDll "C:\path\to\official\amd_fidelityfx_framegeneration_dx12.dll" `
       -RunTests
   ```
   For fast C++-only iterations after shaders are generated, pass `-SkipShaders -RunTests`.
3. Verify zero compiler errors and clean `2× / 3× / 4×` + `ResizeBuffers` passes (`devRem=0x00000000`).
4. Ensure `git status` contains no binaries, logs, or personal paths before opening a Pull Request.

# Contributing

Thank you for your interest in contributing to **rdna-fsr4mfg**!

## Binary & Copyright Policy (Strict)

To keep this project legally safe and source-only:
- **Never commit proprietary binaries** (such as AMD's `amd_fidelityfx_framegeneration_dx12.dll` or any extracted model weights).
- **Never commit derived DXIL shader blobs or prebuilt DLLs** (`island_shaders_4k.h`, `rdna2_shaders.bin`, `.dxbc`, `.dxil`, `.cso`, `.ll`, `.dll`). All shader artifacts must be generated locally on the user's machine via `scripts/build.ps1`.
- Only submit original C++, HLSL, PowerShell, and documentation code that you have the right to contribute. By opening a Pull Request, you agree that your contribution may be included and maintained by `versodv` under the repository's [Source-Available (All Rights Reserved) License](LICENSE).
- Forks are permitted solely for local personal builds and submitting upstream Pull Requests — redistributing modified builds or re-hosting this project without written permission is prohibited.

## Development Workflow

1. Fork the repository and create a feature branch from `main`.
2. Build and run the lightweight 720p DX12 SwapChain verification suite:
   ```powershell
   powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1 `
       -OrigDll "C:\path\to\official\amd_fidelityfx_framegeneration_dx12.dll" `
       -RunTests
   ```
   For fast C++-only iterations after shaders are generated, pass `-SkipShaders -RunTests`.
3. Verify zero compiler errors, zero MinGW/pthread runtime DLLs (`objdump -p`), and clean DX12 SwapChain + `ResizeBuffers` passes (`devRem=0x00000000`).
4. Ensure `git status` contains no binaries, logs, or personal paths before opening a Pull Request using [`.github/PULL_REQUEST_TEMPLATE.md`](.github/PULL_REQUEST_TEMPLATE.md).

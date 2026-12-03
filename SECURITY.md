# Security Policy

## Scope & Project Boundaries

- **Zero Proprietary Binaries**: This repository strictly contains original C++, HLSL, PowerShell, and documentation source files under a Source-Available (All Rights Reserved) license (see `LICENSE`). It does **not** distribute proprietary AMD DLLs, model weights, or derived DXIL shader blobs.
- **Single-Player Only**: This wrapper uses DLL proxying and runtime DirectX 12 hooking. Do not use it in multiplayer/online games protected by anti-cheat software.
- **Local-Only Telemetry**: Diagnostic logs (`rdna_mlfg.log`), benchmark CSVs, and `[Home] -> COLLECT LOG [ENTER]` snapshots are written exclusively to local storage. The wrapper makes zero network calls.
- **Artifact Verification & VirusTotal**: Every GitHub Release publishes `SHA256SUMS.txt` alongside direct VirusTotal file report links generated from the release ZIP and `amd_fidelityfx_framegeneration_dx12.dll`. Maintaining a `VT_API_KEY` repository secret automatically submits new tagged release artifacts to VirusTotal v3 during GitHub Actions builds.

## Reporting a Vulnerability

If you discover a security issue (for example, unsafe path handling, DLL hijacking outside the game folder, installer privilege issue, or unintended telemetry path disclosure):

1. **Do not** open a public GitHub issue with exploit details.
2. Please use GitHub's **Private Vulnerability Reporting** (if enabled under the **Security** tab) or contact the maintainer (`@versodv`) directly so the issue can be investigated and patched before public disclosure.
3. Attach any sanitized log snippets (`mlfg_log_YYYYMMDD_HHMMSS.txt` with user paths masked as `%USERPROFILE%`), reproduction steps, and affected release tag (e.g., `v1.5.1.1`).

# Technical Architecture

This document explains the core engineering mechanisms behind **RDNA MLFG + Multi-Frame Generation** across **RDNA 4**, **RDNA 3 / 3.5**, and **RDNA 2**.

---

## 0. RDNA 4 Native FP8 Path (Zero Emulation, MFG-Only)

AMD RDNA 4 (`RX 9060 / 9070 / 9070 XT`) natively supports `16×16×16` OCP FP8 E4M3FN Wave Matrix Multiply-Accumulate (WMMA) instructions.
- On `ffxCreateContext`, `detectGpuPath(dev)` queries `IAmdExtD3DDevice8::GetWaveMatrixProperties` for AMD's exact official FSR 4.0.2 FP8 gate (`M=16, N=16, K=16, A=11 (FP8 E4M3FN), B=11, C=1 (FP32), D=1 (FP32), sat=0`), with a DXGI PCI Device ID fallback (`0x7550..0x759F`).
- When **`GpuPath::RDNA4_NATIVE`** is detected:
  - **Zero Emulation & Zero Shader Packs**: Skips `rdna3_island.bin` / `rdna2_shaders.bin` loading, skips `ScratchBuffer` / `InitializerBuffer` expansion, skips FP8→FP16 weight conversion and `CopyBufferRegion` hooking, and runs **100% unmodified native AMD FP8 shaders** (`replacedPSOs = 0`), including native `>4K` (`mlfi_8k`)!
  - **Intrinsics Preservation**: Explicitly invokes `IAmdExtD3DShaderIntrinsics::Enable()` so AMD's native FP8 WMMA PSOs compile identically to stock FSR 4.0.2.
  - **MFG-Only Hook**: Hooks only `ID3D12Device::CreateComputePipelineState` (`vt[11]`) to clone `mlfi_4k_pass190` into the **11 parametric `t ∈ {1/6, 1/5, 1/4, 1/3, 2/5, 1/2, 3/5, 2/3, 3/4, 4/5, 5/6}`** blend PSOs (which read only the native 5-channel FP16 blend mask inside the first `6.2 MB` of `ScratchBuffer`), enabling full `DFG / 2× / 3× / 4× / 5× / 6×`, uniform `1/N` pacing, Anti-Lag 2 interop, and the `[Home]` overlay on RDNA 4 with zero MLFG overhead.

---

## 1. Enabling FSR 4.0.2 MLFG on RDNA 3 / 3.5 (HW FP16 WMMA)

AMD FSR 4.0.2 MLFG targets RDNA 4's native FP8 Wave Matrix Multiply-Accumulate (WMMA) hardware and uses a 31-pass FP8 neural island (`mlfi_4k_pass156` through `mlfi_4k_pass186`). RDNA 3 (`RX 7000`, `780M`) and RDNA 3.5 (`880M / 890M / 8060S`) support hardware `16×16×16` **FP16** WMMA (`v_wmma_f32_16x16x16_f16`), not native FP8 WMMA.

### Runtime Hooks (`src/wrapper.cpp`)
1. **Hardware & OS Gate Unlock**:
   - Patches the RDNA 4 capability gate (`RVA 0x1060B0`) and the Windows 11-only build check (`RVA 0xF3051`) in-memory after verifying and loading the user's official `amd_fidelityfx_framegeneration_dx12_orig.dll` (using `bcrypt.dll` SHA-256 verification and global `fsr402_core.dll` upgrade support for FSR `3.1.x` / `4.0.1` titles).
   - Intercepts all DX12 SwapChain paths (`WRAP_DX12` e.g. Cyberpunk 2077, `NEW_DX12`, `FOR_HWND_DX12`), monolithic `amd_fidelityfx_dx12.dll` setups, and enforces a safe `>4K` fallback guard when `AllowAbove4K=0`.
   - Calls `IAmdExtD3DShaderIntrinsics::Enable()` and detects RDNA 4 vs RDNA 3/3.5 vs RDNA 2 dynamically via `IAmdExtD3DDevice8`.
2. **Lossless OCP FP8 E4M3FN → IEEE 754 FP16 Shadow Buffers**:
   - Intercepts `ID3D12Device::CreateCommittedResource` to expand:
     - `InitializerBuffer` (`10.65 MB → 11.18 MB`, appending `+512 KB` for FP16 weights).
     - `ScratchBuffer` (`58.39 MB → 91.95 MB`, appending a `+32 MB` FP16 shadow island covering up to full `3840×2160` 4K).
   - Converts the `262,016 B` FP8 weight tail (`[10,385,664 .. 10,647,680)`) into IEEE 754 FP16 (including subnormal normalization) and uploads it on first dispatch.
3. **Shader Pipeline (`tools/`)**:
   - `transpile_fp8_island.cpp`: Reconstructs structured control flow from DXIL disassembly and rewrites all 31 FP8 island passes (`pass156..186`) to FP16 WMMA operating on the shadow region.
   - `gen_rdna3_wmma.cpp`: Replaces **45** hottest convolution, ResBlock, upsample, and 5-channel softmax passes with hand-written zero-`alloca`, multi-wave/split-K RDNA 3 HW-WMMA HLSL kernels.
   - `gen_rdna3_fasternet.cpp`: Emits Multi-Wave LDS-pipelined, Zero-Duplicate-Residual fused FasterNet kernels (`13` passes), bringing 1440p RDNA 3 MLFG GPU compute cost down to `~1.38–1.40 ms` on RX 7800 XT.

---

## 2. RDNA 2 Pure SM 6.6 Software-WMMA Backend

RDNA 2 (RX 6000) lacks hardware WMMA instructions altogether.
- `transpile_rdna2_swm.cpp` lowers all 78 WMMA passes from DXIL into standard Shader Model 6.6 HLSL using `WaveReadLaneAt` / `dot2add`.
- `patch_rdna2_fast_swm.cpp` optimizes the weight loads to eliminate `bpermute` overhead on matrix A (`1.43×` faster dispatch pipeline in `v1.4.5+`).
- `gen_rdna2_conv.cpp` and `gen_rdna2_fasternet.cpp` replace the hottest 40 passes with 32-wide scalar-SMEM `dot2add` and compact I-cache-friendly fused kernels.
- `pack_rdna2.cpp` packs all **93** shaders (`78` SWM + `15` odd FP16 island passes) using native Windows `ntdll!RtlCompressBuffer` (`XPRESS_HUFF`) into an external local file `rdna2_shaders.bin` (`~2.2 MB` compressed), while `pack_island.cpp` packs the 31 RDNA 3 FP16 island passes into `rdna3_island.bin` (`~1.2 MB` compressed). Both packs are generated locally on the user's PC via `setup_shaders.bat` and loaded from the game directory or `%LOCALAPPDATA%\RDNA3-MLFG\` — never embedded in the distributed wrapper DLL.

---

## 3. Multi-Frame Generation (`DFG / 2×–6×`) Engine (`src/mfg_swapchain.h`)

### Parametric `pass190(t)` Optical-Flow Synthesis
FSR 4.0.2 computes dense bidirectional optical flow (`rw_output_flow_0to05`, `rw_output_flow_1to05`), game motion-vector splats, and 5-channel occlusion/blending masks once per base frame (`pass0..189`), then synthesizes the midpoint frame in `pass190`.

- `tools/gen_mfg_pass190.cpp` compiles **11 parametric HLSL variants** of `pass190` (`t ∈ {1/6, 1/5, 1/4, 1/3, 2/5, 1/2, 3/5, 2/3, 3/4, 4/5, 5/6}`) covering fixed `2×..6×` and **Dynamic MFG (`DFG`)**:
  - **`2×`**: Native AMD `pass190` (`t = 0.50`) — zero extra dispatches.
  - **`3×`**: Dispatches `t = 1/3` (`G0`) and `t = 2/3` (`G1`).
  - **`4×`**: Dispatches `t = 1/4` (`G0`), `t = 1/2` (`G1`), and `t = 3/4` (`G2`).
  - **`5×`**: Dispatches `t = 1/5` (`G0`), `2/5` (`G1`), `3/5` (`G2`), and `4/5` (`G3`).
  - **`6×`**: Dispatches `t = 1/6` (`G0`), `1/3` (`G1`), `1/2` (`G2`), `2/3` (`G3`), and `5/6` (`G4`).
- Uses wave-friendly 4-tap discontinuity detection: >95% of pixels execute a 5-sample fast path (`~0.20 ms` @ 1440p), while motion boundaries execute fixed-point photometric occlusion resolution.

### Uniform `1/N` Early-G0 + Absolute-Deadline Pacer Across All 5 SwapChain Copies
Binary analysis of FSR 4.0.2 revealed **5 compiled copies** of `FrameInterpolationSwapChainDX12`'s pacer thread (`RVA 0x00D117`, `0x00F836`, `0x00FE26`, `0x0103D7`, `0x0FF3F6`).
- `installAmdPacerHook()` patches all 5/5 copies with a shared executable trampoline that:
  1. Splits `delay[0]` (real → `G0`) and `delay[1]` (`G0` → next real) dynamically as `1/N` + `(N-1)/N` across `2×–6×` (keeping equal `1/N` spacing between `R → G0 → ... → G_{N-2} → R`).
  2. Uses **Early-G0 + Absolute-Deadline pacing** so `G0` returns promptly (~0.1 ms), allowing Game Frame `N+1` and AMD's presenter thread to overlap cleanly without GPU utilization drops on RDNA 2 (`3×–6×`), while maintaining low sub-frame jitter (`0.03 ms` measured in VRR-capped `4×` on RX 7800 XT) via lazy `savedRealTex` snapshots.
  3. Performs a **zero-stall instant 10-frame ring reset** (`ringIdx=0, sampleCount=0`) whenever the multiplier changes live, eliminating post-switch pacing oscillation.
- Real SwapChain buffers are upgraded to `MIN_REAL_SWAPCHAIN_BUFFERS = 12` (`MaxFrameLatency = 12`) with a `CMD_RING_SLOTS = 48` async blit command-allocator ring to guarantee zero GPU queue stalls during `5×`/`6×` bursts.

### AMD Anti-Lag 2 `INTERPOLATED (0x0C)` Protocol
Games integrating AMD Anti-Lag 2 (`amd_ags_x64.dll`) track frame balance on the SwapChain via PrivateData GUID `{5083AE5B-8070-4FCA-8EE5-3582DD367D13}`.
- AMD's presenter thread marks `G0` as `INTERPOLATED (0x0C)` before calling `realSC->Present()`.
- Without tagging our additional interpolated presents (`G1`–`G4` across `3×–6×`), Anti-Lag 2 miscounts them as extra REAL frames (`N` REAL presents per `1` `AntiLag2::Update()`), eventually stalling the game thread.
- `notifyAmdAntiLag2Interpolated()` submits the exact `0xB0`-byte `INTERPOLATED (0x0C)` notification immediately prior to each extra generated sub-frame (`G1`–`G4`), keeping Anti-Lag 2 balanced `1:1` with real frames.

---

## 4. Zero-Dependency DX12 Compute Overlay (`src/mfg_overlay.h`)

- Renders directly onto a staging patch copied to the backbuffer via a single CS 6.6 compute shader (`tools/gen_mfg_overlay.cpp`) with a bit-packed 5×7 ASCII bitmap font (`kFont5x7[96]`).
- Supports SDR (`sRGB`), HDR10 (`PQ / ST.2084`), and scRGB (`FP16 linear`) swapchain formats with automatic BGRA channel swizzle.
- Requires no ImGui, no D3D11On12, and no external hook libraries (no MinHook / Detours).

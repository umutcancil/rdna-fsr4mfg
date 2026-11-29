#pragma once
// Zero-dependency DX12 Compute In-Game Overlay for Single-DLL Multi-Frame Generation (2x / 3x / 4x)
// Renders a crisp dark-glass HUD panel onto ANY DXGI SwapChain backbuffer via a small 384x192 CopyTextureRegion patch.
// Supports SDR (RGBA8/BGRA8), HDR10 PQ (R10G10B10A2), and scRGB Linear (RGBA16F).

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <atomic>
#include <algorithm>

#include "mfg_overlay_shader.h"

namespace mfg {

static constexpr UINT OVERLAY_MAX_W = 384;
static constexpr UINT OVERLAY_MAX_H = 192;
static constexpr UINT OVERLAY_POS_X = 24;
static constexpr UINT OVERLAY_POS_Y = 24;

struct OverlayCB {
    uint32_t panelW;
    uint32_t panelH;
    uint32_t activeMult;
    uint32_t compactMode;
    uint32_t transferMode;
    uint32_t numRows;
    uint32_t bgraSwap;
    uint32_t pad0;
    uint32_t textPacked[80]; // 20 x uint4 = 320 bytes (>= 7 rows * 44 chars = 308 bytes)
};

class OverlayRenderer {
public:
    bool m_menuOpen = false;
    bool m_compactBadge = false;
    uint64_t m_toastUntilTick = 0;

    // Hotkey edge-trigger state
    bool m_prevIns = false, m_prevHome = false, m_prevLeft = false, m_prevRight = false;
    bool m_prevF8 = false, m_prevF9 = false, m_prevF10 = false, m_prevF11 = false;
    bool m_prevKey2 = false, m_prevKey3 = false, m_prevKey4 = false;

    void releaseGpu() {
        if (m_patchTex)  { m_patchTex->Release();  m_patchTex = nullptr; }
        if (m_cbUpload)  { m_cbUpload->Release();  m_cbUpload = nullptr; }
        if (m_descHeap)  { m_descHeap->Release();  m_descHeap = nullptr; }
        if (m_pso)       { m_pso->Release();       m_pso = nullptr; }
        if (m_rootSig)   { m_rootSig->Release();   m_rootSig = nullptr; }
        m_dev = nullptr;
        m_patchFmt = DXGI_FORMAT_UNKNOWN;
    }

    // Poll hotkeys once per base/present frame (only when this game process owns the foreground window!)
    // Returns true if multiplier changed.
    bool pollInput(HWND gameHwnd, int& inoutMult) {
        HWND fg = GetForegroundWindow();
        if (fg) {
            DWORD fgPid = 0;
            GetWindowThreadProcessId(fg, &fgPid);
            if (fgPid != GetCurrentProcessId()) return false;
        }
        (void)gameHwnd;

        auto rising = [](int vk, bool& prev) -> bool {
            bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
            bool trig = down && !prev;
            prev = down;
            return trig;
        };

        if (rising(VK_HOME, m_prevHome)) {
            m_menuOpen = !m_menuOpen;
        }
        if (rising(VK_F8, m_prevF8)) {
            m_compactBadge = !m_compactBadge;
        }

        int newMult = inoutMult;
        // Global quick-switch hotkeys (work even with menu closed, showing 2.5s toast!)
        if (rising(VK_F9,  m_prevF9))  newMult = 2;
        if (rising(VK_F10, m_prevF10)) newMult = 3;
        if (rising(VK_F11, m_prevF11)) newMult = 4;

        // Menu-open navigation keys
        if (m_menuOpen) {
            if (rising(VK_LEFT,  m_prevLeft))  newMult = (inoutMult > 2) ? (inoutMult - 1) : 4;
            if (rising(VK_RIGHT, m_prevRight)) newMult = (inoutMult < 4) ? (inoutMult + 1) : 2;
            if (rising('2', m_prevKey2)) newMult = 2;
            if (rising('3', m_prevKey3)) newMult = 3;
            if (rising('4', m_prevKey4)) newMult = 4;
        } else {
            m_prevLeft = (GetAsyncKeyState(VK_LEFT) & 0x8000) != 0;
            m_prevRight = (GetAsyncKeyState(VK_RIGHT) & 0x8000) != 0;
            m_prevKey2 = (GetAsyncKeyState('2') & 0x8000) != 0;
            m_prevKey3 = (GetAsyncKeyState('3') & 0x8000) != 0;
            m_prevKey4 = (GetAsyncKeyState('4') & 0x8000) != 0;
        }

        if (newMult != inoutMult) {
            inoutMult = newMult;
            m_toastUntilTick = GetTickCount64() + 2800ULL;
            return true;
        }
        return false;
    }

    bool shouldDraw() const {
        if (m_menuOpen || m_compactBadge) return true;
        return GetTickCount64() < m_toastUntilTick;
    }

    // Draws the overlay onto `backBuffer` (which must start and end in D3D12_RESOURCE_STATE_PRESENT).
    void drawOntoBackBuffer(
        ID3D12Device* dev,
        ID3D12GraphicsCommandList* cl,
        ID3D12Resource* backBuffer,
        int activeMult,
        bool fgActive,
        float baseFps,
        float outFps,
        float baseMs,
        float outMs,
        float jitterMs)
    {
        if (!dev || !cl || !backBuffer || !shouldDraw()) return;

        D3D12_RESOURCE_DESC bbDesc = backBuffer->GetDesc();
        if (bbDesc.Width < OVERLAY_POS_X + OVERLAY_MAX_W + 4 || bbDesc.Height < OVERLAY_POS_Y + OVERLAY_MAX_H + 4) return;

        DXGI_FORMAT uavFmt = stripSrgb(bbDesc.Format);
        if (!isSupportedUavFormat(uavFmt)) return;

        if (!ensureResources(dev, uavFmt)) return;

        const bool compact = !m_menuOpen;
        const UINT pw = compact ? 344u : 384u;
        const UINT ph = compact ? 32u  : 184u;

        OverlayCB cb = {};
        cb.panelW = pw;
        cb.panelH = ph;
        cb.activeMult = (uint32_t)activeMult;
        cb.compactMode = compact ? 1u : 0u;
        cb.transferMode = detectTransferMode(bbDesc.Format);
        cb.numRows = compact ? 1u : 7u;
        memset(cb.textPacked, ' ', sizeof(cb.textPacked));

        char line[64];
        if (compact) {
            if (fgActive) {
                snprintf(line, sizeof(line), "MLFG %dX | %3.0f->%3.0f FPS", activeMult, baseFps, outFps);
            } else {
                snprintf(line, sizeof(line), "MLFG %dX | FG STANDBY", activeMult);
            }
            writeRow(cb, 0, line);
        } else {
            writeRow(cb, 0, "RDNA3 MLFG 4.0.2  MULTI-FG");
            writeRow(cb, 1, "MODE:  [ 2X ] [ 3X ] [ 4X ]");
            if (fgActive) {
                snprintf(line, sizeof(line), "BASE:  %5.1f FPS (%5.1f MS)", baseFps, baseMs);
                writeRow(cb, 2, line);
                snprintf(line, sizeof(line), "OUT :  %5.1f FPS (%5.1f MS)", outFps, outMs);
                writeRow(cb, 3, line);
                snprintf(line, sizeof(line), "JIT :  %4.2f MS   ACTIVE %dX", jitterMs, activeMult);
                writeRow(cb, 4, line);
            } else {
                writeRow(cb, 2, "STATUS: FG STANDBY (MENU)");
                snprintf(line, sizeof(line), "NEXT MODE: %dX FRAME GEN", activeMult);
                writeRow(cb, 3, line);
                writeRow(cb, 4, "ENABLE FSR FG IN GAME MENU");
            }
            writeRow(cb, 5, "[HOME] HIDE  [LEFT/RIGHT] MODE  [F8] BADGE");
            writeRow(cb, 6, "[F9] 2X  [F10] 3X  [F11] 4X  AUTO-SAVE");
        }

        static constexpr UINT CB_STRIDE = 512u;
        static constexpr UINT CB_SLOTS  = 16u;
        UINT cbSlot = (m_cbSlotIdx++) % CB_SLOTS;
        UINT cbOffset = cbSlot * CB_STRIDE;

        void* mapped = nullptr;
        D3D12_RANGE zeroRange = {0, 0};
        if (SUCCEEDED(m_cbUpload->Map(0, &zeroRange, &mapped)) && mapped) {
            memcpy((uint8_t*)mapped + cbOffset, &cb, sizeof(cb));
            m_cbUpload->Unmap(0, nullptr);
        }

        // 1. Copy 384x192 region from backBuffer (PRESENT -> COPY_SOURCE) into m_patchTex (UNORDERED_ACCESS -> COPY_DEST)
        D3D12_RESOURCE_BARRIER b1[2] = {};
        b1[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b1[0].Transition = {backBuffer, 0, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE};
        b1[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b1[1].Transition = {m_patchTex, 0, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST};
        cl->ResourceBarrier(2, b1);

        D3D12_TEXTURE_COPY_LOCATION dstLoc = {m_patchTex, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}; dstLoc.SubresourceIndex = 0;
        D3D12_TEXTURE_COPY_LOCATION srcLoc = {backBuffer, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}; srcLoc.SubresourceIndex = 0;
        D3D12_BOX srcBox = {OVERLAY_POS_X, OVERLAY_POS_Y, 0, OVERLAY_POS_X + pw, OVERLAY_POS_Y + ph, 1};
        cl->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, &srcBox);

        // 2. Dispatch overlay compute shader onto m_patchTex
        D3D12_RESOURCE_BARRIER b2 = {};
        b2.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b2.Transition = {m_patchTex, 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
        cl->ResourceBarrier(1, &b2);

        ID3D12DescriptorHeap* heaps[] = {m_descHeap};
        cl->SetDescriptorHeaps(1, heaps);
        cl->SetComputeRootSignature(m_rootSig);
        cl->SetPipelineState(m_pso);
        cl->SetComputeRootConstantBufferView(0, m_cbUpload->GetGPUVirtualAddress() + cbOffset);
        cl->SetComputeRootDescriptorTable(1, m_descHeap->GetGPUDescriptorHandleForHeapStart());
        cl->Dispatch((pw + 7u) / 8u, (ph + 7u) / 8u, 1u);

        // 3. Copy rendered overlay patch back into backBuffer and restore states
        D3D12_RESOURCE_BARRIER b3[2] = {};
        b3[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b3[0].Transition = {m_patchTex, 0, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE};
        b3[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b3[1].Transition = {backBuffer, 0, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST};
        cl->ResourceBarrier(2, b3);

        D3D12_BOX patchBox = {0, 0, 0, pw, ph, 1};
        cl->CopyTextureRegion(&srcLoc, OVERLAY_POS_X, OVERLAY_POS_Y, 0, &dstLoc, &patchBox);

        D3D12_RESOURCE_BARRIER b4[2] = {};
        b4[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b4[0].Transition = {m_patchTex, 0, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
        b4[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b4[1].Transition = {backBuffer, 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PRESENT};
        cl->ResourceBarrier(2, b4);
    }

private:
    ID3D12Device* m_dev = nullptr;
    DXGI_FORMAT m_patchFmt = DXGI_FORMAT_UNKNOWN;
    ID3D12RootSignature* m_rootSig = nullptr;
    ID3D12PipelineState* m_pso = nullptr;
    ID3D12DescriptorHeap* m_descHeap = nullptr;
    ID3D12Resource* m_patchTex = nullptr;
    ID3D12Resource* m_cbUpload = nullptr;
    UINT            m_cbSlotIdx = 0;

    static DXGI_FORMAT stripSrgb(DXGI_FORMAT f) {
        if (f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) return DXGI_FORMAT_R8G8B8A8_UNORM;
        if (f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) return DXGI_FORMAT_B8G8R8A8_UNORM;
        return f;
    }
    static bool isSupportedUavFormat(DXGI_FORMAT f) {
        return f == DXGI_FORMAT_R8G8B8A8_UNORM || f == DXGI_FORMAT_B8G8R8A8_UNORM ||
               f == DXGI_FORMAT_R10G10B10A2_UNORM || f == DXGI_FORMAT_R16G16B16A16_FLOAT;
    }
    static uint32_t detectTransferMode(DXGI_FORMAT f) {
        if (f == DXGI_FORMAT_R10G10B10A2_UNORM) return 1u;
        if (f == DXGI_FORMAT_R16G16B16A16_FLOAT) return 2u;
        return 0u;
    }
    static void writeRow(OverlayCB& cb, uint32_t row, const char* s) {
        if (row >= 7u || !s) return;
        uint8_t* dst = (uint8_t*)cb.textPacked + row * 44u;
        for (uint32_t i = 0; i < 44u && s[i] != '\0'; i++) {
            char c = s[i];
            if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
            if ((uint8_t)c < 32u || (uint8_t)c >= 128u) c = ' ';
            dst[i] = (uint8_t)c;
        }
    }

    bool ensureResources(ID3D12Device* dev, DXGI_FORMAT uavFmt) {
        if (m_dev == dev && m_patchFmt == uavFmt && m_pso && m_patchTex) return true;
        releaseGpu();
        m_dev = dev;

        // Root signature: param 0 = CBV(b0), param 1 = DescriptorTable(UAV u0)
        D3D12_DESCRIPTOR_RANGE uavRange = {};
        uavRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
        uavRange.NumDescriptors = 1;
        uavRange.BaseShaderRegister = 0;
        uavRange.RegisterSpace = 0;
        uavRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_ROOT_PARAMETER params[2] = {};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[0].Descriptor = {0, 0};
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {1, &uavRange};
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_ROOT_SIGNATURE_DESC rsd = {};
        rsd.NumParameters = 2;
        rsd.pParameters = params;
        ID3DBlob* sigBlob = nullptr;
        ID3DBlob* errBlob = nullptr;
        if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sigBlob, &errBlob))) {
            if (errBlob) errBlob->Release();
            releaseGpu(); return false;
        }
        if (errBlob) errBlob->Release();
        HRESULT hr = dev->CreateRootSignature(0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(), IID_PPV_ARGS(&m_rootSig));
        sigBlob->Release();
        if (FAILED(hr)) { releaseGpu(); return false; }

        D3D12_COMPUTE_PIPELINE_STATE_DESC pd = {};
        pd.pRootSignature = m_rootSig;
        pd.CS = {k_mfg_overlay_cs, sizeof(k_mfg_overlay_cs)};
        if (FAILED(dev->CreateComputePipelineState(&pd, IID_PPV_ARGS(&m_pso)))) {
            releaseGpu(); return false;
        }

        D3D12_DESCRIPTOR_HEAP_DESC hd = {};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        hd.NumDescriptors = 1;
        hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&m_descHeap)))) {
            releaseGpu(); return false;
        }

        D3D12_HEAP_PROPERTIES hpDef = {D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC td = {};
        td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        td.Width = OVERLAY_MAX_W;
        td.Height = OVERLAY_MAX_H;
        td.DepthOrArraySize = 1;
        td.MipLevels = 1;
        td.Format = uavFmt;
        td.SampleDesc.Count = 1;
        td.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        if (FAILED(dev->CreateCommittedResource(&hpDef, D3D12_HEAP_FLAG_NONE, &td,
                D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(&m_patchTex)))) {
            releaseGpu(); return false;
        }

        D3D12_UNORDERED_ACCESS_VIEW_DESC uavd = {};
        uavd.Format = uavFmt;
        uavd.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        dev->CreateUnorderedAccessView(m_patchTex, nullptr, &uavd, m_descHeap->GetCPUDescriptorHandleForHeapStart());

        D3D12_HEAP_PROPERTIES hpUp = {D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC bd = {};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bd.Width = 512 * 16; // 16-slot x 512 B CB ring (zero CPU->GPU overwrite race at 4x!)
        bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
        bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(dev->CreateCommittedResource(&hpUp, D3D12_HEAP_FLAG_NONE, &bd,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_cbUpload)))) {
            releaseGpu(); return false;
        }

        m_patchFmt = uavFmt;
        return true;
    }
};

} // namespace mfg

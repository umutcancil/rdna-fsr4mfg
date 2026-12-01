#pragma once
// Multi-Frame Generation (2x / 3x / 4x) SwapChain & Synthesis Engine (Lock-Step FIFO + Zero-Stall Ring)
// Key Guarantees:
//   1. Strict FIFO phase lock between ffxSC->Present() and realSC->Present(): NEVER swaps Generated vs Real frames
//      even under mid-frame 2x/3x/4x switching or deep GPU pipelining!
//   2. 4-slot GPU texture ring (extraRing[4][2]) so Game Thread ffxDispatch(N) NEVER overwrites textures being read
//      by Present Thread for frame N-1!
//   3. 8-slot CommandAllocator ring on presentQueue: ZERO synchronous CPU<->GPU stalls during Present!
//   4. Base frame time measured strictly on Game Thread (ffxSC->Present) so 3x/4x pacing can NEVER enter a feedback spiral!

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <mutex>
#include <atomic>
#include <string>
#include <deque>
#include <unordered_map>
#include <algorithm>

#include "mfg_pass190_shaders.h"
#include "mfg_overlay.h"
#include "mfg_telemetry.h"

namespace mfg {

static constexpr uint64_t DESC_SC_WRAP_DX12        = 0x00030001ULL;
static constexpr uint64_t DESC_SC_NEW_DX12         = 0x00030005ULL;
static constexpr uint64_t DESC_SC_FOR_HWND_DX12    = 0x00030006ULL;
static constexpr uint64_t DESC_SC_NEW_CREATED_DX12 = 0x0003000AULL;

static constexpr int  RING_SLOTS                 = 6;
static constexpr int  MAX_EXTRA_FRAMES           = 4;  // 3x:1, 4x:2, 5x:3, 6x:4 extra sub-frames per base frame
static constexpr int  CMD_RING_SLOTS             = 48; // 6x = 6 presents/frame x 8 base frames (zero allocator stall!)
static constexpr UINT MIN_REAL_SWAPCHAIN_BUFFERS = 12; // 6x = 6 presents/frame x 2 full base frames = 12 buffers (<= DXGI_MAX_SWAP_CHAIN_BUFFERS 16)

struct FfxSwapChainHeader { uint64_t type; FfxSwapChainHeader* pNext; };

struct FfxCreateSwapChainNewDX12 {
    FfxSwapChainHeader    header;
    IDXGISwapChain4**     swapchain;
    DXGI_SWAP_CHAIN_DESC* desc;
    IDXGIFactory*         dxgiFactory;
    ID3D12CommandQueue*   gameQueue;
};

struct FfxCreateSwapChainForHwndDX12 {
    FfxSwapChainHeader               header;
    IDXGISwapChain4**                swapchain;
    HWND                             hwnd;
    DXGI_SWAP_CHAIN_DESC1*           desc;
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fullscreenDesc;
    IDXGIFactory*                    dxgiFactory;
    ID3D12CommandQueue*              gameQueue;
};

struct FfxCreateSwapChainWrapDX12 {
    FfxSwapChainHeader  header;
    IDXGISwapChain4**   swapchain;
    ID3D12CommandQueue* gameQueue;
};

struct PresentQueueEntry {
    bool isGenerated; // true = AMD Present #1 (outputs[0]), false = AMD Present #2 (Real frame R_n)
    int  mult;        // 2..6
    int  ringSlot;    // 0..RING_SLOTS-1 when isGenerated && mult >= 3, else -1
    int  extraCnt;    // 0 for 2x, 1 for 3x, 2 for 4x, 3 for 5x, 4 for 6x
};

typedef void (*LogFn)(const char* fmt, ...);

struct EngineState {
    std::mutex mtx;
    std::mutex queueMtx;
    LogFn log = nullptr;
    std::string iniPath;

    // Runtime user-configurable multiplier: 2 (passthrough), 3..6 (3x..6x MFG)
    std::atomic<int> multiplier{2};
    std::atomic<int> backendArchGen{0}; // 0=uninitialized, 2=RDNA2, 3=RDNA3, 4=RDNA4
    std::atomic<bool> fgConfiguredEnabled{false};
    std::atomic<uint64_t> lastFgDispatchTick{0};

    // Per-context cloned pass190_t PSOs (covers 2x, 3x, 4x, 5x, 6x uniform time samples!)
    struct ContextPsos {
        ID3D12PipelineState* psoStock190 = nullptr; // t = 0.50 (2x, 4x, 6x)
        ID3D12PipelineState* psoT17 = nullptr;      // t = 1/6  (6x)
        ID3D12PipelineState* psoT20 = nullptr;      // t = 1/5  (5x)
        ID3D12PipelineState* psoT25 = nullptr;      // t = 1/4  (4x)
        ID3D12PipelineState* psoT33 = nullptr;      // t = 1/3  (3x, 6x)
        ID3D12PipelineState* psoT40 = nullptr;      // t = 2/5  (5x)
        ID3D12PipelineState* psoT60 = nullptr;      // t = 3/5  (5x)
        ID3D12PipelineState* psoT67 = nullptr;      // t = 2/3  (3x, 6x)
        ID3D12PipelineState* psoT75 = nullptr;      // t = 3/4  (4x)
        ID3D12PipelineState* psoT80 = nullptr;      // t = 4/5  (5x)
        ID3D12PipelineState* psoT83 = nullptr;      // t = 5/6  (6x)
        ID3D12Device*        fgDevice = nullptr;
    };
    ContextPsos pendingCreatePsos{};
    std::unordered_map<void*, ContextPsos> ctxPsos;
    ContextPsos activeDispatchPsos{};

    // 6-slot GPU texture ring holding subsequent generated frames in COMMON state (lazily allocated per active mode!):
    //   3x (1 layer):  [0]=t67                      (G0=t33 in outTex)
    //   4x (2 layers): [0]=t50, [1]=t75             (G0=t25 in outTex)
    //   5x (3 layers): [0]=t40, [1]=t60, [2]=t80    (G0=t20 in outTex)
    //   6x (4 layers): [0]=t33, [1]=t50, [2]=t67, [3]=t83 (G0=t17 in outTex)
    ID3D12Resource* extraRing[RING_SLOTS][MAX_EXTRA_FRAMES] = {};
    int             extraLayersAlloc = 0;
    UINT            extraW = 0, extraH = 0;
    DXGI_FORMAT     extraFmt = DXGI_FORMAT_UNKNOWN;
    std::atomic<uint32_t> writeSlotSeq{0};

    // Single lazy R_n snapshot texture (COMMON state) so edi=1 can release proxy buffer immediately
    // for G1..G_{N-2} overlapped presentation, then blit saved R_n onto final backbuffer!
    ID3D12Resource* savedRealTex = nullptr;
    UINT            savedRealW = 0, savedRealH = 0;
    DXGI_FORMAT     savedRealFmt = DXGI_FORMAT_UNKNOWN;

    struct PendingBurst {
        bool    active = false;
        int     mult = 2;
        int     ringSlot = -1;
        int     extraCnt = 0;
        int64_t tG0Qpc = 0;
        int64_t targetRQpc = 0;
        int64_t baseTicks = 0;
        int64_t d0Ticks = 0;
    } pendingBurst{};

    // Strict FIFO phase queue linking ffxSC->Present() -> realSC->Present()
    std::deque<PresentQueueEntry> presentQueueFifo;
    bool    curFrameDispatched = false;
    int     curFrameMult = 2;
    int     curFrameSlot = -1;
    int     curFrameExtraCnt = 0;

    // Real DXGI SwapChain + AMD proxy SwapChain + presentQueue
    void*               scContext = nullptr;
    IDXGISwapChain4*    proxySC = nullptr;
    IDXGISwapChain4*    realSC = nullptr;
    ID3D12CommandQueue* presentQueue = nullptr;
    ID3D12Device*       presentDev = nullptr;
    HWND                gameHwnd = nullptr;

    // 8-slot non-stalling CommandAllocator ring on presentQueue
    ID3D12CommandAllocator*    cmdAlloc[CMD_RING_SLOTS] = {};
    ID3D12GraphicsCommandList* cmdList[CMD_RING_SLOTS] = {};
    UINT64                     cmdFenceVal[CMD_RING_SLOTS] = {};
    uint32_t                   cmdIdx = 0;
    ID3D12Fence*               fence = nullptr;
    HANDLE                     fenceEv = nullptr;
    UINT64                     fenceVal = 0;

    // Timing state: baseDtMs is measured STRICTLY on Game Thread (ffxSC->Present), never polluted by Present sleeps!
    LARGE_INTEGER qpcFreq{};
    int64_t       lastGamePresentQpc = 0;
    int64_t       lastProxyExitQpc = 0;
    std::atomic<double> emaGameBaseDtMs{12.0};
    double        dispEmaBaseDtMs = 12.0;
    double        prevGameDtMs = 0.0;
    int64_t       realPresentTargetQpc = 0;
    bool          haveRealTarget = false;
    std::atomic<double> lastDispatchMs{0.0};
    std::atomic<double> maxBlitWaitMs{0.0};

    // Lifecycle & teardown safety barriers (prevents ANY UAF on ResizeBuffers / FG disable / SwapChain destroy!)
    std::atomic<bool> scShuttingDown{false};
    std::atomic<bool> scResizing{false};
    std::atomic<int>  activeRealPresents{0};
    std::atomic<int>  activeProxyPresents{0};

    // VRR Refresh-Rate Auto/Manual Cap + Dynamic MFG (DFG) + Uniform 1/N AMD Pacer Hook
    OverlaySettings   uiCfg{};
    std::mutex        cfgMtx;
    std::atomic<int>  atomicSelectedMode{2};
    int               vrrMode = VRR_AUTO;
    std::atomic<int>  cachedMonitorHz{0};
    std::atomic<double> activeTargetOutFps{0.0};
    uint64_t          lastMonitorPollTick = 0;
    int64_t           vrrNextProxyQpc = 0;
    double            lastOrigProxyMs = 0.0;
    double            emaUncappedRenderMs = 10.0;
    double            emaVrrWaitMs = 0.0;
    uint64_t          dfgUpSinceTick = 0;
    uint64_t          dfgDownSinceTick = 0;
    uint64_t          dfgLastSwitchTick = 0;
    uint64_t          dfgLastDownTick = 0;
    uint64_t          dfgDownBackoffMs = 2500ULL;
    uint64_t          dfgProbeReadySinceTick = 0;
    double            dfgPreProbeUtil = 0.0;
    double            dfgProbeFailUtil = 0.0;

    // D3DKMT real-time GPU 3D/Compute utilization probe (zero external deps, prevents DFG CPU/GPU overlap ping-pong!)
    bool              gpuProbeInitDone = false;
    bool              gpuProbeReady = false;
    LUID              gpuAdapterLuid{};
    uint32_t          gpuNodeCount = 0;
    int               gpuNodeIdOffset = 0x320;
    int64_t           gpuPrevPollQpc = 0;
    int64_t           gpuPrevNode0Rt = 0;
    int64_t           gpuPrevProcNodeRt[16] = {};
    double            emaGpuUtil = 0.85;
    int               gpuProbeSamples = 0;
    std::atomic<float> liveGpuUtilPct{0.0f};
    bool              pacerHookActive = false;
    std::atomic<int>  requestPacerReset{0}; // 1 = reset if slow (>11.5ms halfDelta), 2 = force reset (hitch)
    std::atomic<int64_t> amdBaseTicks{0};
    std::atomic<int64_t> amdStepTicks{0};
    std::atomic<int64_t> amdDelay1Ticks{0};
    std::atomic<int64_t> lastRealFramePresentQpc{0};
    std::atomic<uint64_t> pacerHookHits{0};
    std::atomic<uint64_t> pacerResetCount{0};
    std::atomic<uint64_t> antiLag2TagCount{0};
    uint64_t          lastAutoResetTick = 0;
    int64_t           lastGenLastPresentQpc = 0;

    // Live telemetry & diagnostics
    std::atomic<float> liveBaseFps{0.0f};
    std::atomic<float> liveOutFps{0.0f};
    std::atomic<float> liveBaseMs{0.0f};
    std::atomic<float> liveOutMs{0.0f};
    std::atomic<float> liveJitterMs{0.0f};
    std::atomic<uint64_t> totalRealPresents{0};
    std::atomic<uint64_t> totalMfgBursts{0};
    std::atomic<int> diagPresentLogsLeft{0};
    std::atomic<bool> hasPresentCb{false};
    int64_t lastRealPresentQpc = 0;

    // Overlay renderer & comprehensive DX12 telemetry/benchmark engine
    OverlayRenderer overlay;
    TelemetryEngine tele;
    std::atomic<ID3D12Device*> lastFgDevice{nullptr};
    int64_t lastOutPresentQpc = 0;

    // Saved original vtable pointers for realSC & proxySC
    HRESULT (STDMETHODCALLTYPE *origPresent)(IDXGISwapChain*, UINT, UINT) = nullptr;
    HRESULT (STDMETHODCALLTYPE *origPresent1)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*) = nullptr;
    HRESULT (STDMETHODCALLTYPE *origResizeBuffers)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT) = nullptr;
    HRESULT (STDMETHODCALLTYPE *origSetMaxLatency)(IDXGISwapChain2*, UINT) = nullptr;
    HRESULT (STDMETHODCALLTYPE *origResizeBuffers1)(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT, const UINT*, IUnknown* const*) = nullptr;
    void**  hookedRealVt = nullptr;

    HRESULT (STDMETHODCALLTYPE *origProxyPresent)(IDXGISwapChain*, UINT, UINT) = nullptr;
    HRESULT (STDMETHODCALLTYPE *origProxyPresent1)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*) = nullptr;
    void**  hookedProxyVt = nullptr;

    bool    inRealPresent = false;
    bool    inProxyPresent = false;

    // Temporary hook for IDXGIFactory2::CreateSwapChainForHwnd
    HRESULT (STDMETHODCALLTYPE *origCreateScForHwnd)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**) = nullptr;

    // Persistent one-time CL vtable hooks for pass190 multi-t execution (filtered STRICTLY by curDispatchCl!)
    // CRITICAL: In multi-threaded DX12 games (e.g. Cyberpunk 2077 with 15 render worker threads), all
    // ID3D12GraphicsCommandList instances share the same D3D12Core vtable. Never per-frame VirtualProtect,
    // and ALWAYS verify cl == curDispatchCl so game worker threads can NEVER be hijacked into pass190!
    struct ClVtEntry {
        void** vt = nullptr;
        void (STDMETHODCALLTYPE *origSetPSO)(ID3D12GraphicsCommandList*, ID3D12PipelineState*) = nullptr;
        void (STDMETHODCALLTYPE *origDispatch)(ID3D12GraphicsCommandList*, UINT, UINT, UINT) = nullptr;
    };
    ClVtEntry clVts[4]{};
    std::atomic<int> clVtCount{0};
    void (STDMETHODCALLTYPE *origSetPSO)(ID3D12GraphicsCommandList*, ID3D12PipelineState*) = nullptr;
    void (STDMETHODCALLTYPE *origDispatch)(ID3D12GraphicsCommandList*, UINT, UINT, UINT) = nullptr;
    std::atomic<ID3D12GraphicsCommandList*> curDispatchCl{nullptr};
    ID3D12PipelineState* curClPso = nullptr;
    ID3D12Resource*      curDispatchOut = nullptr;
    int                  curDispatchMult = 2;
    int                  curDispatchSlot = 0;
    bool                 dispatchedExtra = false;
};

static EngineState g_mfg;

static int queryMonitorRefreshHz(HWND hwnd) {
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    HWND targetWnd = hwnd ? hwnd : GetForegroundWindow();
    if (targetWnd) {
        HMONITOR hMon = MonitorFromWindow(targetWnd, MONITOR_DEFAULTTONEAREST);
        if (hMon) {
            MONITORINFOEXW mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(hMon, &mi)) {
                if (EnumDisplaySettingsExW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm, 0) &&
                    dm.dmDisplayFrequency >= 30 && dm.dmDisplayFrequency <= 1000) {
                    return (int)dm.dmDisplayFrequency;
                }
            }
        }
    }
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm) &&
        dm.dmDisplayFrequency >= 30 && dm.dmDisplayFrequency <= 1000) {
        return (int)dm.dmDisplayFrequency;
    }
    return 0;
}

static void refreshMonitorHz(HWND hwnd, bool forceLog = false) {
    int hz = queryMonitorRefreshHz(hwnd);
    if (hz <= 0) return;
    int prev = g_mfg.cachedMonitorHz.exchange(hz, std::memory_order_acq_rel);
    if ((forceLog || hz != prev) && g_mfg.log) {
        OverlaySettings snap{};
        { std::lock_guard<std::mutex> lk(g_mfg.cfgMtx); snap = g_mfg.uiCfg; }
        if (snap.vrrMode == VRR_OFF) {
            g_mfg.log("[RDNA-MLFG] MFG: Active display refresh=%d Hz (mode=OFF / UNCAPPED MAX FPS)\n", hz);
        } else {
            int effHz = (snap.vrrMode == VRR_AUTO) ? hz : snap.vrrManualHz;
            double vrrCeil = (double)effHz * 0.965;
            g_mfg.log("[RDNA-MLFG] MFG: Active display refresh=%d Hz (mode=%s, effHz=%d Hz -> VRR ceiling=%.1f FPS, maxBase: 3x=%.1f 4x=%.1f 5x=%.1f 6x=%.1f)\n",
                hz, (snap.vrrMode == VRR_AUTO) ? "AUTO" : "MANUAL", effHz, vrrCeil, vrrCeil / 3.0, vrrCeil / 4.0, vrrCeil / 5.0, vrrCeil / 6.0);
        }
    }
}

// Zero-dependency real-time GPU 3D/Compute utilization probe via gdi32!D3DKMTQueryStatistics.
// Measures exact hardware busy ratio (0.0..1.0) so Dynamic MFG (DFG) knows TRUE uncapped GPU
// performance even when the CPU is sleeping inside VRR cap while the GPU renders in parallel!
static void pollGpuUtil(int64_t nowQpc) {
    if (g_mfg.qpcFreq.QuadPart <= 0) return;
    using PfnD3dkmtQueryStats = LONG (WINAPI *)(void*);
    static PfnD3dkmtQueryStats sQueryStats = nullptr;
    static bool sLoadedFn = false;
    if (!sLoadedFn) {
        sLoadedFn = true;
        HMODULE gdi = GetModuleHandleA("gdi32.dll");
        if (!gdi) gdi = LoadLibraryA("gdi32.dll");
        if (gdi) sQueryStats = (PfnD3dkmtQueryStats)GetProcAddress(gdi, "D3DKMTQueryStatistics");
    }
    if (!sQueryStats) return;

    if (!g_mfg.gpuProbeInitDone) {
        ID3D12Device* dev = g_mfg.presentDev;
        ID3D12Device* tmpDev = nullptr;
        if (!dev && g_mfg.presentQueue) {
            if (SUCCEEDED(g_mfg.presentQueue->GetDevice(IID_PPV_ARGS(&tmpDev)))) dev = tmpDev;
        }
        if (!dev) return; // Wait until presentQueue/presentDev is ready

        g_mfg.gpuAdapterLuid = dev->GetAdapterLuid();
        if (tmpDev) tmpDev->Release();
        g_mfg.gpuProbeInitDone = true;

        alignas(16) uint8_t buf[2048] = {};
        *(uint32_t*)(buf + 0x00) = 0u; // D3DKMT_QUERYSTATISTICS_ADAPTER
        memcpy(buf + 0x04, &g_mfg.gpuAdapterLuid, sizeof(LUID));
        if (sQueryStats(buf) != 0) return;
        uint32_t nodeCnt = *(uint32_t*)(buf + 0x1C);
        if (nodeCnt == 0) return;
        if (nodeCnt > 16) nodeCnt = 16;

        // Self-verify exact QueryNode.NodeId offset (0x320 on Win10/Win11 x64; auto-probes if ever shifted)
        int foundOff = -1;
        auto testNodeOff = [&](int off) -> bool {
            memset(buf, 0, sizeof(buf));
            *(uint32_t*)(buf + 0x00) = 5u; // D3DKMT_QUERYSTATISTICS_NODE
            memcpy(buf + 0x04, &g_mfg.gpuAdapterLuid, sizeof(LUID));
            *(uint32_t*)(buf + off) = 999u; // Invalid node must fail
            if (sQueryStats(buf) == 0) return false;
            memset(buf, 0, sizeof(buf));
            *(uint32_t*)(buf + 0x00) = 5u;
            memcpy(buf + 0x04, &g_mfg.gpuAdapterLuid, sizeof(LUID));
            *(uint32_t*)(buf + off) = 0u; // Node 0 must succeed
            return (sQueryStats(buf) == 0);
        };
        if (testNodeOff(0x320)) {
            foundOff = 0x320;
        } else {
            for (int off = 0x2F0; off <= 0x360; off += 4) {
                if (testNodeOff(off)) { foundOff = off; break; }
            }
        }
        if (foundOff < 0) return;

        g_mfg.gpuNodeCount = nodeCnt;
        g_mfg.gpuNodeIdOffset = foundOff;
        g_mfg.gpuPrevPollQpc = nowQpc;

        // Baseline sample: global Node 0 (Primary 3D Engine) + per-process nodes (3D + Async Compute)
        memset(buf, 0, sizeof(buf));
        *(uint32_t*)(buf + 0x00) = 5u;
        memcpy(buf + 0x04, &g_mfg.gpuAdapterLuid, sizeof(LUID));
        *(uint32_t*)(buf + foundOff) = 0u;
        if (sQueryStats(buf) == 0) g_mfg.gpuPrevNode0Rt = *(int64_t*)(buf + 0x18);

        HANDLE hCurProc = GetCurrentProcess();
        for (uint32_t n = 0; n < nodeCnt; ++n) {
            memset(buf, 0, sizeof(buf));
            *(uint32_t*)(buf + 0x00) = 6u; // D3DKMT_QUERYSTATISTICS_PROCESS_NODE
            memcpy(buf + 0x04, &g_mfg.gpuAdapterLuid, sizeof(LUID));
            memcpy(buf + 0x10, &hCurProc, sizeof(HANDLE));
            *(uint32_t*)(buf + foundOff) = n;
            g_mfg.gpuPrevProcNodeRt[n] = (sQueryStats(buf) == 0) ? *(int64_t*)(buf + 0x18) : 0;
        }

        g_mfg.gpuProbeReady = true;
        g_mfg.gpuProbeSamples = 0;
        if (g_mfg.log) {
            g_mfg.log("[RDNA-MLFG] DFG: GPU utilization probe ACTIVE (D3DKMT nodes=%u, nodeOff=0x%X)\n",
                nodeCnt, foundOff);
        }
        return;
    }

    if (!g_mfg.gpuProbeReady) return;
    const double dtSec = double(nowQpc - g_mfg.gpuPrevPollQpc) / double(g_mfg.qpcFreq.QuadPart);
    if (dtSec < 0.20) return; // Sample every 200 ms (~5 Hz, negligible overhead)
    g_mfg.gpuPrevPollQpc = nowQpc;
    if (dtSec > 5.0) return; // Ignore stale delta after long pause/alt-tab

    const double dt100ns = dtSec * 1e7; // RunningTime is in 100-ns units
    alignas(16) uint8_t buf[2048] = {};
    double maxUtil = 0.0;

    // 1. Global Node 0 (Primary 3D Graphics Engine) — captures GPU 3D load including any background compositor/capture load
    *(uint32_t*)(buf + 0x00) = 5u;
    memcpy(buf + 0x04, &g_mfg.gpuAdapterLuid, sizeof(LUID));
    *(uint32_t*)(buf + g_mfg.gpuNodeIdOffset) = 0u;
    if (sQueryStats(buf) == 0) {
        int64_t rt = *(int64_t*)(buf + 0x18);
        int64_t dRt = rt - g_mfg.gpuPrevNode0Rt;
        g_mfg.gpuPrevNode0Rt = rt;
        if (dRt > 0) {
            double u = (double)dRt / dt100ns;
            if (u > maxUtil) maxUtil = u;
        }
    }

    // 2. Current process across all GPU nodes (captures Async Compute / MLFG compute engines without Chrome Video Decode pollution!)
    HANDLE hCurProc = GetCurrentProcess();
    for (uint32_t n = 0; n < g_mfg.gpuNodeCount; ++n) {
        memset(buf, 0, sizeof(buf));
        *(uint32_t*)(buf + 0x00) = 6u;
        memcpy(buf + 0x04, &g_mfg.gpuAdapterLuid, sizeof(LUID));
        memcpy(buf + 0x10, &hCurProc, sizeof(HANDLE));
        *(uint32_t*)(buf + g_mfg.gpuNodeIdOffset) = n;
        if (sQueryStats(buf) == 0) {
            int64_t rt = *(int64_t*)(buf + 0x18);
            int64_t dRt = rt - g_mfg.gpuPrevProcNodeRt[n];
            g_mfg.gpuPrevProcNodeRt[n] = rt;
            if (dRt > 0) {
                double u = (double)dRt / dt100ns;
                if (u > maxUtil) maxUtil = u;
            }
        }
    }

    const double clampedUtil = std::clamp(maxUtil, 0.02, 1.0);
    if (g_mfg.gpuProbeSamples == 0) {
        g_mfg.emaGpuUtil = clampedUtil;
    } else {
        const double alpha = (clampedUtil > g_mfg.emaGpuUtil) ? 0.35 : 0.20;
        g_mfg.emaGpuUtil = g_mfg.emaGpuUtil * (1.0 - alpha) + clampedUtil * alpha;
    }
    g_mfg.gpuProbeSamples++;
    g_mfg.liveGpuUtilPct.store((float)(g_mfg.emaGpuUtil * 100.0), std::memory_order_relaxed);
}

// Called directly from ANY of the 5 AMD Interpolation Thread pacer copies once per base frame!
// Guarantees:
//   1. True uniform 1/N frame spacing:
//        2x: delay[0]=1/2, delay[1]=1/2 (100% stock AMD)
//        3x: delay[0]=1/3, delay[1]=2/3 -> R->G0 = 1/3, G0->G1 = 1/3, G1->R = 1/3 (ZERO sawtooth jitter!)
//        4x: delay[0]=1/4, delay[1]=3/4 -> R->G0 = 1/4, G0->G1 = 1/4, G1->G2 = 1/4, G2->R = 1/4 (NEVER exceeds 240 Hz!)
//   2. Zero-stall, zero-FIFO-wipe instant reset of AMD's 10-frame rolling-average ring when recovering from a lock/hitch!
static uint32_t handleAmdPacerHookImpl(
    int64_t   halfDelta,
    uint32_t* pRingAndCnt,
    int64_t*  outDelay0,
    int64_t*  outDelay1)
{
    uint64_t hits = g_mfg.pacerHookHits.fetch_add(1, std::memory_order_relaxed) + 1;
    if (hits == 1 && g_mfg.log) {
        g_mfg.log("[RDNA-MLFG] MFG: Uniform 1/N AMD pacer hook ACTIVE (first hit, halfDelta=%lld)\n", (long long)halfDelta);
    }

    const int req = g_mfg.requestPacerReset.exchange(0, std::memory_order_acq_rel);
    const int64_t slowHalfThresh = (g_mfg.qpcFreq.QuadPart * 115LL) / 10000LL; // 11.5 ms (< 43.5 Base FPS)
    if (req == 2 || (req == 1 && halfDelta > slowHalfThresh)) {
        if (pRingAndCnt) {
            pRingAndCnt[0] = 0; // ringIdx = 0
            pRingAndCnt[1] = 0; // sampleCount = 0
        }
        *outDelay0 = 0;
        *outDelay1 = 0;
        g_mfg.amdBaseTicks.store(0, std::memory_order_release);
        g_mfg.amdStepTicks.store(0, std::memory_order_release);
        g_mfg.amdDelay1Ticks.store(0, std::memory_order_release);
        g_mfg.pacerResetCount.fetch_add(1, std::memory_order_relaxed);
        return 1; // Trampoline zeroes cached esi (ringIdx) & edi (halfDelta)!
    }

    // Lock-step exact per-frame multiplier from FIFO
    int mult = g_mfg.multiplier.load(std::memory_order_acquire);
    {
        std::lock_guard<std::mutex> qlk(g_mfg.queueMtx);
        for (const auto& e : g_mfg.presentQueueFifo) {
            if (e.isGenerated && e.mult >= 2 && e.mult <= 6) {
                mult = e.mult;
                break;
            }
        }
    }
    const int64_t baseT = (halfDelta > 0) ? (halfDelta * 2LL) : 0;
    if (baseT > 0 && mult >= 3 && mult <= 6) {
        // Early-G0 + Absolute-Deadline Pacer for 3X..6X:
        // Zero AMD's internal sleeps (*outDelay0 = 0, *outDelay1 = 0) so:
        //   1. AMD's Presenter Thread finishes G0 (edi=0) and moves straight to R_n (edi=1),
        //      immediately signaling m_presentFence (0x16e8) + proxy buffer release (0x16f0)
        //      so Game Frame N+1 overlaps on GPU cleanly (fixes 2X->3X GPU utilization drop!).
        //   2. Our Absolute-Deadline Pacer in handleRealPresent handles G0 / G1..G_{N-2} / R_n timing
        //      from prevR + baseTicks so RDNA 2 MLFG wait times NEVER trigger runaway baseDt slowdown!
        const int64_t stepT = baseT / (int64_t)mult;
        const int64_t d1T   = baseT - stepT;
        g_mfg.amdBaseTicks.store(baseT, std::memory_order_release);
        g_mfg.amdStepTicks.store(stepT, std::memory_order_release);
        g_mfg.amdDelay1Ticks.store(d1T, std::memory_order_release);
        *outDelay0 = 0;
        *outDelay1 = 0;
    } else {
        // 2X stock AMD path untouched
        g_mfg.amdBaseTicks.store(baseT, std::memory_order_release);
        g_mfg.amdStepTicks.store(halfDelta, std::memory_order_release);
        g_mfg.amdDelay1Ticks.store(halfDelta, std::memory_order_release);
        *outDelay0 = halfDelta;
        *outDelay1 = halfDelta;
    }
    return 0;
}

static bool installAmdPacerHook(HMODULE origDll) {
    if (!origDll || g_mfg.pacerHookActive) return g_mfg.pacerHookActive;

    struct PacerSiteSpec {
        uint32_t patchRva;
        uint32_t retRva;
        int32_t  ringOff;     // [rbp + ringOff] = ringIdx, [rbp + ringOff + 4] = sampleCount
        int32_t  d0Off;       // [rbp + d0Off]   = delay[0]
        int32_t  d1Off;       // [rbp + d1Off]   = delay[1]
        bool     callEnterCS; // true if 14-byte patch overwrites call [IAT EnterCriticalSection @ +0x116128]
        uint8_t  sig[14];
    };

    // All 5 compiled FrameInterpolationSwapChainDX12 pacer thread copies inside official AMD FSR 4.0.2 DLL:
    static const PacerSiteSpec kSites[5] = {
        { 0x00D117u, 0x00D125u,  0x0B0, -0x18,  0x038, true,
          {0x48,0x89,0x7D,0xE8, 0x48,0x89,0x7D,0x38, 0xFF,0x15,0x03,0x90,0x10,0x00} },
        { 0x00F836u, 0x00F844u,  0x230,  0x0E8, 0x1B8, false,
          {0x48,0x89,0xBD,0xE8,0x00,0x00,0x00, 0x48,0x89,0xBD,0xB8,0x01,0x00,0x00} },
        { 0x00FE26u, 0x00FE34u,  0x230,  0x0E8, 0x1B8, false,
          {0x48,0x89,0xBD,0xE8,0x00,0x00,0x00, 0x48,0x89,0xBD,0xB8,0x01,0x00,0x00} },
        { 0x0103D7u, 0x0103E5u,  0x0B0, -0x18,  0x038, true,
          {0x48,0x89,0x7D,0xE8, 0x48,0x89,0x7D,0x38, 0xFF,0x15,0x43,0x5D,0x10,0x00} },
        { 0x0FF3F6u, 0x0FF404u,  0x0D0, -0x18,  0x040, true,
          {0x48,0x89,0x7D,0xE8, 0x48,0x89,0x7D,0x40, 0xFF,0x15,0x24,0x6D,0x01,0x00} },
    };

    uint8_t* trampPage = (uint8_t*)VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!trampPage) return false;

    const uint64_t fnAddr  = (uint64_t)(uintptr_t)&handleAmdPacerHookImpl;
    const uint64_t iatAddr = (uint64_t)(uintptr_t)((uint8_t*)origDll + 0x116128);
    int patchedCount = 0;

    for (int i = 0; i < 5; ++i) {
        const auto& sp = kSites[i];
        uint8_t* site = (uint8_t*)origDll + sp.patchRva;
        if (memcmp(site, sp.sig, 14) != 0) continue;

        uint8_t* tramp = trampPage + (size_t)i * 128u;
        uint8_t* p = tramp;
        auto emitBytes = [&](const std::initializer_list<uint8_t>& bs) {
            for (uint8_t b : bs) *p++ = b;
        };
        auto emitI32 = [&](int32_t v) { memcpy(p, &v, 4); p += 4; };
        auto emitU64 = [&](uint64_t v) { memcpy(p, &v, 8); p += 8; };

        const uint64_t retAddr = (uint64_t)(uintptr_t)((uint8_t*)origDll + sp.retRva);

        // All 5 sites have 16-byte aligned RSP (sub rsp, 0xXX8 after 2 pushes) and live rbx/rbp/rsi/rdi/r12-r15!
        emitBytes({0x48, 0x83, 0xEC, 0x30});             // sub rsp, 0x30 (keep 16B align + 32B shadow)
        emitBytes({0x48, 0x89, 0xF9});                   // mov rcx, rdi (arg1 = halfDelta)
        emitBytes({0x48, 0x8D, 0x95}); emitI32(sp.ringOff); // lea rdx, [rbp + ringOff] (arg2 = &ringIdx)
        emitBytes({0x4C, 0x8D, 0x85}); emitI32(sp.d0Off);   // lea r8,  [rbp + d0Off]   (arg3 = &delay[0])
        emitBytes({0x4C, 0x8D, 0x8D}); emitI32(sp.d1Off);   // lea r9,  [rbp + d1Off]   (arg4 = &delay[1])
        emitBytes({0x48, 0xB8}); emitU64(fnAddr);        // mov rax, &handleAmdPacerHookImpl
        emitBytes({0xFF, 0xD0});                         // call rax
        emitBytes({0x85, 0xC0});                         // test eax, eax
        emitBytes({0x74, 0x04});                         // jz +4 (.no_reset)
        emitBytes({0x31, 0xF6});                         // xor esi, esi (reset cached ringIdx = 0)
        emitBytes({0x31, 0xFF});                         // xor edi, edi (reset cached halfDelta = 0)
        // .no_reset:
        emitBytes({0x48, 0x83, 0xC4, 0x30});             // add rsp, 0x30
        emitBytes({0x48, 0x89, 0xD9});                   // mov rcx, rbx (arg1 = CriticalSection*)
        if (sp.callEnterCS) {
            emitBytes({0x48, 0xB8}); emitU64(iatAddr);   // mov rax, &IAT[EnterCriticalSection]
            emitBytes({0xFF, 0x10});                     // call qword ptr [rax]
        }
        emitBytes({0x48, 0xB8}); emitU64(retAddr);       // mov rax, origDll + retRva
        emitBytes({0xFF, 0xE0});                         // jmp rax

        DWORD oldP = 0;
        if (VirtualProtect(site, 16, PAGE_EXECUTE_READWRITE, &oldP)) {
            uint8_t jmp[14] = {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};
            uint64_t trampAddr = (uint64_t)(uintptr_t)tramp;
            memcpy(jmp + 6, &trampAddr, 8);
            memcpy(site, jmp, 14);
            VirtualProtect(site, 16, oldP, &oldP);
            FlushInstructionCache(GetCurrentProcess(), site, 16);
            patchedCount++;
        }
    }

    DWORD oldTp = 0;
    VirtualProtect(trampPage, 4096, PAGE_EXECUTE_READ, &oldTp);
    FlushInstructionCache(GetCurrentProcess(), trampPage, 4096);

    g_mfg.pacerHookActive = (patchedCount > 0);
    if (g_mfg.log) {
        g_mfg.log("[RDNA-MLFG] Patched MLFG 4.0.2 uniform 1/N pacer & zero-stall reset hook (%d/5 SwapChain copies) -> %s\n",
            patchedCount, g_mfg.pacerHookActive ? "OK" : "FALLBACK");
    }
    return g_mfg.pacerHookActive;
}

// Official AMD Anti-Lag 2 SwapChain PrivateData GUID ({5083AE5B-8070-4FCA-8EE5-3582DD367D13}):
// AMD's Presenter Thread tags G0 as INTERPOLATED (0x0C) via IAmdExtD3DAntiLag before realSC->Present().
// In 3x/4x MFG, we emit 1 or 2 additional interpolated sub-frames (G1, G2) inside that hook; tagging each
// extra sub-frame with the exact same 0x0C INTERPOLATED packet prevents Radeon Anti-Lag 2 from miscounting
// G1/G2 as REAL frames and sleeping the game thread for 158..198 ms!
static const GUID kAmdAntiLag2PrivateDataGuid = {
    0x5083AE5B, 0x8070, 0x4FCA, { 0x8E, 0xE5, 0x35, 0x82, 0xDD, 0x36, 0x7D, 0x13 }
};

struct AmdAntiLag2PrivateData {
    void*   pCtx;
    uint8_t enabled;
    uint8_t pad[7];
};

static void notifyAmdAntiLag2(IDXGISwapChain* sc, bool isInterpolated) {
    if (!sc) return;
    AmdAntiLag2PrivateData data{};
    UINT sz = sizeof(data);
    HRESULT hrPd = sc->GetPrivateData(kAmdAntiLag2PrivateDataGuid, &sz, &data);
    if (SUCCEEDED(hrPd) && sz >= 9 && data.enabled && data.pCtx) {
        void* pExt = *(void* const*)data.pCtx;
        if (pExt) {
            alignas(16) uint8_t pkt[0xB0] = {};
            *(uint32_t*)(pkt + 0x00) = 0xB0u;
            *(uint32_t*)(pkt + 0x04) = 2u;
            *(uint32_t*)(pkt + 0x08) = isInterpolated ? 0x0Cu : 0x04u; // (isGen << 3) | 4
            using PfnMark = HRESULT (STDMETHODCALLTYPE*)(void*, void*);
            void** vt = *(void***)pExt;
            if (vt && vt[3]) {
                HRESULT hr = ((PfnMark)vt[3])(pExt, pkt);
                uint64_t cnt = g_mfg.antiLag2TagCount.fetch_add(1, std::memory_order_relaxed) + 1;
                if (cnt == 1) {
                    g_mfg.tele.onAntiLag2Detected();
                    if (g_mfg.log) {
                        g_mfg.log("[RDNA-MLFG] MFG: Detected AMD Anti-Lag 2 on SwapChain (ext=%p hr=0x%08lX) -> tagging G1..G4 INTERPOLATED (0x0C) & R_n REAL (0x04)!\n", pExt, hr);
                    }
                }
            }
        }
    } else {
        static std::atomic<bool> sLoggedMiss{false};
        if (!sLoggedMiss.exchange(true, std::memory_order_relaxed) && g_mfg.log) {
            g_mfg.log("[RDNA-MLFG] MFG: Anti-Lag 2 PrivateData not active on SwapChain (hr=0x%08lX sz=%u en=%u ctx=%p)\n",
                hrPd, sz, (unsigned)data.enabled, data.pCtx);
        }
    }
}

static void notifyAmdAntiLag2Interpolated(IDXGISwapChain* sc) {
    notifyAmdAntiLag2(sc, true);
}

static void initEngine(
    LogFn logFn, const std::string& iniPath, const OverlaySettings& initialCfg,
    const std::string& dllDir = "", const std::string& localDir = "", const std::string& exePath = "",
    const char* version = "1.5.1.1", bool enableTelemetry = true, bool enableGpuTimestamps = true)
{
    g_mfg.log = logFn;
    g_mfg.iniPath = iniPath;
    OverlaySettings cfg = initialCfg;
    if (cfg.selectedMode != MODE_DFG && (cfg.selectedMode < 2 || cfg.selectedMode > 6)) cfg.selectedMode = 2;
    if (cfg.vrrMode < VRR_MANUAL || cfg.vrrMode > VRR_OFF) cfg.vrrMode = VRR_AUTO;
    cfg.vrrManualHz  = std::clamp(cfg.vrrManualHz, 30, 600);
    cfg.dfgTargetFps = std::clamp(cfg.dfgTargetFps, 40, 600);
    {
        std::lock_guard<std::mutex> lk(g_mfg.cfgMtx);
        g_mfg.uiCfg = cfg;
    }
    g_mfg.atomicSelectedMode.store(cfg.selectedMode, std::memory_order_release);
    g_mfg.vrrMode = cfg.vrrMode;
    int startMult = (cfg.selectedMode == MODE_DFG) ? 2 : cfg.selectedMode;
    g_mfg.multiplier.store(startMult, std::memory_order_release);
    QueryPerformanceFrequency(&g_mfg.qpcFreq);
    refreshMonitorHz(nullptr, true);
    if (!exePath.empty()) {
        g_mfg.tele.init(logFn, dllDir, localDir, exePath, version, enableTelemetry, enableGpuTimestamps, iniPath);
    }
}

static void setTeleBackendPath(const char* p, const char* fbReason = nullptr) {
    g_mfg.tele.setBackendPath(p, fbReason);
    int gen = 0;
    if (p) {
        if (strstr(p, "RDNA4"))      gen = 4;
        else if (strstr(p, "RDNA3")) gen = 3;
        else if (strstr(p, "RDNA2")) gen = 2;
    }
    g_mfg.backendArchGen.store(gen, std::memory_order_release);
}
static void onTeleDeviceBound(ID3D12Device* dev) { g_mfg.tele.bindAdapterFromDevice(dev); }
static void onTeleFgCreate(uint32_t dW, uint32_t dH, uint32_t rW, uint32_t rH) { g_mfg.tele.onFgCreate(dW, dH, rW, rH); }
static void onTeleFgConfigure(bool asyncW, bool hudless) { g_mfg.tele.onFgConfigure(asyncW, hudless); }
static void onTelePrepDispatch(uint32_t rW, uint32_t rH, float fovRad) { g_mfg.tele.onPrepDispatch(rW, rH, fovRad); }
static void flushSessionBenchmark(const char* reason) { g_mfg.tele.flushSessionReport(reason); }

static void onConfigureFg(bool enabled, bool hasPresentCb) {
    bool prev = g_mfg.fgConfiguredEnabled.exchange(enabled, std::memory_order_acq_rel);
    g_mfg.hasPresentCb.store(hasPresentCb, std::memory_order_release);
    if (enabled && !prev) {
        // Clean phase resync whenever FG transitions OFF -> ON (e.g. leaving pause menu / loading screen)
        std::lock_guard<std::mutex> qlk(g_mfg.queueMtx);
        g_mfg.presentQueueFifo.clear();
        g_mfg.haveRealTarget = false;
        g_mfg.lastRealFramePresentQpc.store(0, std::memory_order_release);
        g_mfg.vrrNextProxyQpc = 0;
        g_mfg.lastGamePresentQpc = 0;
        g_mfg.dfgUpSinceTick = 0;
        g_mfg.dfgDownSinceTick = 0;
        g_mfg.dfgLastDownTick = 0;
        g_mfg.dfgDownBackoffMs = 2500ULL;
        g_mfg.dfgProbeReadySinceTick = 0;
        g_mfg.dfgProbeFailUtil = 0.0;
    }
}

static void onSlowPathFgDispatched() {
    g_mfg.lastFgDispatchTick.store(GetTickCount64(), std::memory_order_release);
    g_mfg.curFrameDispatched = true;
    std::lock_guard<std::mutex> qlk(g_mfg.queueMtx);
    while (g_mfg.presentQueueFifo.size() > 6) g_mfg.presentQueueFifo.pop_front();
    g_mfg.presentQueueFifo.push_back({true,  2, -1, 0});
    g_mfg.presentQueueFifo.push_back({false, 2, -1, 0});
}

static void saveSettingsToIni(const OverlaySettings& cfg, int activeMult, bool multChanged) {
    g_mfg.vrrNextProxyQpc = 0;
    g_mfg.haveRealTarget = false;
    g_mfg.vrrMode = cfg.vrrMode;
    g_mfg.atomicSelectedMode.store(cfg.selectedMode, std::memory_order_release);
    if (multChanged) {
        g_mfg.lastRealFramePresentQpc.store(0, std::memory_order_release);
        g_mfg.requestPacerReset.store(1, std::memory_order_release);
        g_mfg.diagPresentLogsLeft.store(16, std::memory_order_release);
    }
    if (g_mfg.iniPath.empty()) return;
    char buf[32];
    if (cfg.selectedMode == MODE_DFG) {
        WritePrivateProfileStringA("Settings", "FrameGenMode", "DFG", g_mfg.iniPath.c_str());
    } else {
        snprintf(buf, sizeof(buf), "%d", cfg.selectedMode);
        WritePrivateProfileStringA("Settings", "FrameGenMode", buf, g_mfg.iniPath.c_str());
    }
    snprintf(buf, sizeof(buf), "%d", activeMult);
    WritePrivateProfileStringA("Settings", "FrameGenMultiplier", buf, g_mfg.iniPath.c_str());
    snprintf(buf, sizeof(buf), "%d", cfg.vrrMode);
    WritePrivateProfileStringA("Settings", "AutoVrrCap", buf, g_mfg.iniPath.c_str());
    snprintf(buf, sizeof(buf), "%d", cfg.vrrManualHz);
    WritePrivateProfileStringA("Settings", "ManualVrrHz", buf, g_mfg.iniPath.c_str());
    WritePrivateProfileStringA("Settings", "DfgAuto", cfg.dfgAuto ? "1" : "0", g_mfg.iniPath.c_str());
    snprintf(buf, sizeof(buf), "%d", cfg.dfgTargetFps);
    WritePrivateProfileStringA("Settings", "DfgTargetFps", buf, g_mfg.iniPath.c_str());

    if (g_mfg.log) {
        const char* vrrStr = (cfg.vrrMode == VRR_AUTO) ? "AUTO" : (cfg.vrrMode == VRR_OFF ? "OFF" : "MANUAL");
        char modeStr[16];
        if (cfg.selectedMode == MODE_DFG) snprintf(modeStr, sizeof(modeStr), "DFG");
        else snprintf(modeStr, sizeof(modeStr), "%dX", cfg.selectedMode);
        g_mfg.log("[RDNA-MLFG] MFG: Settings saved -> Mode=%s (active=%dx) VrrMode=%s(%d) ManualHz=%d DfgAuto=%d DfgTarget=%d\n",
            modeStr, activeMult, vrrStr, cfg.vrrMode, cfg.vrrManualHz, cfg.dfgAuto ? 1 : 0, cfg.dfgTargetFps);
    }
}

static void releaseExtraTextures() {
    for (int s = 0; s < RING_SLOTS; s++) {
        for (int i = 0; i < MAX_EXTRA_FRAMES; i++) {
            if (g_mfg.extraRing[s][i]) { g_mfg.extraRing[s][i]->Release(); g_mfg.extraRing[s][i] = nullptr; }
        }
    }
    g_mfg.extraLayersAlloc = 0;
    g_mfg.extraW = g_mfg.extraH = 0;
    g_mfg.extraFmt = DXGI_FORMAT_UNKNOWN;
}

static void releaseSavedRealTex() {
    if (g_mfg.savedRealTex) { g_mfg.savedRealTex->Release(); g_mfg.savedRealTex = nullptr; }
    g_mfg.savedRealW = g_mfg.savedRealH = 0;
    g_mfg.savedRealFmt = DXGI_FORMAT_UNKNOWN;
}

static void drainPresentQueueGpu() {
    if (g_mfg.fence && g_mfg.presentQueue && g_mfg.fenceEv) {
        g_mfg.presentQueue->Signal(g_mfg.fence, ++g_mfg.fenceVal);
        if (g_mfg.fence->GetCompletedValue() < g_mfg.fenceVal) {
            g_mfg.fence->SetEventOnCompletion(g_mfg.fenceVal, g_mfg.fenceEv);
            WaitForSingleObject(g_mfg.fenceEv, 1000);
        }
    }
}

static void releasePresentGpuResources() {
    drainPresentQueueGpu();
    g_mfg.overlay.releaseGpu();
    g_mfg.tele.gpuTs.release();
    releaseExtraTextures();
    releaseSavedRealTex();
    {
        std::lock_guard<std::mutex> qlk(g_mfg.queueMtx);
        g_mfg.presentQueueFifo.clear();
    }
    g_mfg.pendingBurst = {};
    g_mfg.lastRealFramePresentQpc.store(0, std::memory_order_release);
    g_mfg.haveRealTarget = false;
    g_mfg.lastOutPresentQpc = 0;
}

static void unhookSwapChainsLocked() {
    if (g_mfg.hookedProxyVt) {
        DWORD oldP = 0;
        if (VirtualProtect(g_mfg.hookedProxyVt, 24 * sizeof(void*), PAGE_READWRITE, &oldP)) {
            if (g_mfg.origProxyPresent)  InterlockedExchangePointer(&g_mfg.hookedProxyVt[8],  (void*)g_mfg.origProxyPresent);
            if (g_mfg.origProxyPresent1) InterlockedExchangePointer(&g_mfg.hookedProxyVt[22], (void*)g_mfg.origProxyPresent1);
            VirtualProtect(g_mfg.hookedProxyVt, 24 * sizeof(void*), oldP, &oldP);
        }
        g_mfg.hookedProxyVt = nullptr;
    }
    if (g_mfg.hookedRealVt) {
        DWORD oldP = 0;
        if (VirtualProtect(g_mfg.hookedRealVt, 42 * sizeof(void*), PAGE_READWRITE, &oldP)) {
            if (g_mfg.origPresent)        InterlockedExchangePointer(&g_mfg.hookedRealVt[8],  (void*)g_mfg.origPresent);
            if (g_mfg.origResizeBuffers)  InterlockedExchangePointer(&g_mfg.hookedRealVt[13], (void*)g_mfg.origResizeBuffers);
            if (g_mfg.origPresent1)       InterlockedExchangePointer(&g_mfg.hookedRealVt[22], (void*)g_mfg.origPresent1);
            if (g_mfg.origSetMaxLatency)  InterlockedExchangePointer(&g_mfg.hookedRealVt[31], (void*)g_mfg.origSetMaxLatency);
            if (g_mfg.origResizeBuffers1) InterlockedExchangePointer(&g_mfg.hookedRealVt[39], (void*)g_mfg.origResizeBuffers1);
            VirtualProtect(g_mfg.hookedRealVt, 42 * sizeof(void*), oldP, &oldP);
        }
        g_mfg.hookedRealVt = nullptr;
    }
}

static void waitForActivePresentsZero(DWORD maxMs) {
    uint64_t deadline = GetTickCount64() + maxMs;
    while ((g_mfg.activeRealPresents.load(std::memory_order_acquire) > 0 ||
            g_mfg.activeProxyPresents.load(std::memory_order_acquire) > 0) &&
           GetTickCount64() < deadline) {
        Sleep(1);
    }
}

static void releaseAllPresentObjects() {
    releasePresentGpuResources();
    g_mfg.tele.releaseGpu();
    g_mfg.lastFgDevice.store(nullptr, std::memory_order_release);
    for (int i = 0; i < CMD_RING_SLOTS; i++) {
        if (g_mfg.cmdList[i])  { g_mfg.cmdList[i]->Release();  g_mfg.cmdList[i] = nullptr; }
        if (g_mfg.cmdAlloc[i]) { g_mfg.cmdAlloc[i]->Release(); g_mfg.cmdAlloc[i] = nullptr; }
        g_mfg.cmdFenceVal[i] = 0;
    }
    if (g_mfg.fence)        { g_mfg.fence->Release();        g_mfg.fence = nullptr; }
    if (g_mfg.fenceEv)      { CloseHandle(g_mfg.fenceEv);    g_mfg.fenceEv = nullptr; }
    if (g_mfg.presentDev)   { g_mfg.presentDev->Release();   g_mfg.presentDev = nullptr; }
    if (g_mfg.presentQueue) { g_mfg.presentQueue->Release(); g_mfg.presentQueue = nullptr; }
    g_mfg.realSC = nullptr;
    g_mfg.proxySC = nullptr;
    g_mfg.scContext = nullptr;
    g_mfg.gpuProbeInitDone = false;
    g_mfg.gpuProbeReady = false;
    g_mfg.gpuProbeSamples = 0;
}

static void releaseContextPsos(EngineState::ContextPsos& cp) {
    if (cp.psoT17) { cp.psoT17->Release(); cp.psoT17 = nullptr; }
    if (cp.psoT20) { cp.psoT20->Release(); cp.psoT20 = nullptr; }
    if (cp.psoT25) { cp.psoT25->Release(); cp.psoT25 = nullptr; }
    if (cp.psoT33) { cp.psoT33->Release(); cp.psoT33 = nullptr; }
    if (cp.psoT40) { cp.psoT40->Release(); cp.psoT40 = nullptr; }
    if (cp.psoT60) { cp.psoT60->Release(); cp.psoT60 = nullptr; }
    if (cp.psoT67) { cp.psoT67->Release(); cp.psoT67 = nullptr; }
    if (cp.psoT75) { cp.psoT75->Release(); cp.psoT75 = nullptr; }
    if (cp.psoT80) { cp.psoT80->Release(); cp.psoT80 = nullptr; }
    if (cp.psoT83) { cp.psoT83->Release(); cp.psoT83 = nullptr; }
    cp.psoStock190 = nullptr;
    cp.fgDevice = nullptr;
}

static void beginCreateContextPsos() {
    releaseContextPsos(g_mfg.pendingCreatePsos);
}

static void commitCreateContextPsos(void* ctx) {
    if (ctx && g_mfg.pendingCreatePsos.psoStock190) {
        auto it = g_mfg.ctxPsos.find(ctx);
        if (it != g_mfg.ctxPsos.end()) releaseContextPsos(it->second);
        g_mfg.lastFgDevice.store(g_mfg.pendingCreatePsos.fgDevice, std::memory_order_release);
        g_mfg.ctxPsos[ctx] = g_mfg.pendingCreatePsos;
        g_mfg.pendingCreatePsos = {};
    } else {
        releaseContextPsos(g_mfg.pendingCreatePsos);
    }
}

static void beginDestroyContext(void* ctx) {
    if (!ctx) return;
    bool isSc = false;
    {
        std::lock_guard<std::mutex> lk(g_mfg.mtx);
        isSc = (ctx == g_mfg.scContext);
        if (isSc) {
            g_mfg.scShuttingDown.store(true, std::memory_order_release);
            // Restore original SwapChain vtables immediately so AMD's teardown and post-FG game presents run pure native DXGI!
            unhookSwapChainsLocked();
        }
    }
    if (isSc) {
        // Wait until any in-flight handleRealPresent / handleProxyPresent has cleanly exited!
        waitForActivePresentsZero(500);
        g_mfg.tele.flushSessionReport("swapchain-destroy");
        std::lock_guard<std::mutex> lk(g_mfg.mtx);
        if (g_mfg.log) {
            g_mfg.log("[RDNA-MLFG] MFG: Destroying SwapChain ctx=%p (totalRealPresents=%llu, totalMfgBursts=%llu, pacerHits=%llu, pacerResets=%llu, al2Tags=%llu)\n",
                ctx, (unsigned long long)g_mfg.totalRealPresents.load(), (unsigned long long)g_mfg.totalMfgBursts.load(),
                (unsigned long long)g_mfg.pacerHookHits.load(), (unsigned long long)g_mfg.pacerResetCount.load(),
                (unsigned long long)g_mfg.antiLag2TagCount.load());
        }
        releaseAllPresentObjects();
    }
}

static void finishDestroyContext(void* ctx) {
    if (!ctx) return;
    std::lock_guard<std::mutex> lk(g_mfg.mtx);
    auto it = g_mfg.ctxPsos.find(ctx);
    if (it != g_mfg.ctxPsos.end()) {
        releaseContextPsos(it->second);
        g_mfg.ctxPsos.erase(it);
    }
}

static void onPass190Created(
    ID3D12Device* dev,
    const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc,
    ID3D12PipelineState* stockPso,
    HRESULT (STDMETHODCALLTYPE *origCreateComputePSO)(ID3D12Device*, const D3D12_COMPUTE_PIPELINE_STATE_DESC*, REFIID, void**))
{
    if (!dev || !desc || !stockPso || !origCreateComputePSO) return;
    releaseContextPsos(g_mfg.pendingCreatePsos);
    g_mfg.pendingCreatePsos.psoStock190 = stockPso;
    g_mfg.pendingCreatePsos.fgDevice = dev;

    auto clone = [&](const uint8_t* bc, size_t len, const char* tag) -> ID3D12PipelineState* {
        D3D12_COMPUTE_PIPELINE_STATE_DESC d = *desc;
        d.CS.pShaderBytecode = bc;
        d.CS.BytecodeLength = len;
        ID3D12PipelineState* p = nullptr;
        HRESULT hr = origCreateComputePSO(dev, &d, IID_PPV_ARGS(&p));
        if (FAILED(hr) && g_mfg.log) {
            g_mfg.log("[RDNA-MLFG] MFG ERROR: clone pass190_%s failed hr=0x%08lX\n", tag, hr);
        }
        return p;
    };

    g_mfg.pendingCreatePsos.psoT17 = clone(k_mfg_pass190_t17, sizeof(k_mfg_pass190_t17), "t17");
    g_mfg.pendingCreatePsos.psoT20 = clone(k_mfg_pass190_t20, sizeof(k_mfg_pass190_t20), "t20");
    g_mfg.pendingCreatePsos.psoT25 = clone(k_mfg_pass190_t25, sizeof(k_mfg_pass190_t25), "t25");
    g_mfg.pendingCreatePsos.psoT33 = clone(k_mfg_pass190_t33, sizeof(k_mfg_pass190_t33), "t33");
    g_mfg.pendingCreatePsos.psoT40 = clone(k_mfg_pass190_t40, sizeof(k_mfg_pass190_t40), "t40");
    g_mfg.pendingCreatePsos.psoT60 = clone(k_mfg_pass190_t60, sizeof(k_mfg_pass190_t60), "t60");
    g_mfg.pendingCreatePsos.psoT67 = clone(k_mfg_pass190_t67, sizeof(k_mfg_pass190_t67), "t67");
    g_mfg.pendingCreatePsos.psoT75 = clone(k_mfg_pass190_t75, sizeof(k_mfg_pass190_t75), "t75");
    g_mfg.pendingCreatePsos.psoT80 = clone(k_mfg_pass190_t80, sizeof(k_mfg_pass190_t80), "t80");
    g_mfg.pendingCreatePsos.psoT83 = clone(k_mfg_pass190_t83, sizeof(k_mfg_pass190_t83), "t83");
    if (g_mfg.log) {
        g_mfg.log("[RDNA-MLFG] MFG: Cloned 10 pass190_t PSOs for 2x-6x (stock=%p t17=%p t20=%p t25=%p t33=%p t40=%p t60=%p t67=%p t75=%p t80=%p t83=%p)\n",
            stockPso, g_mfg.pendingCreatePsos.psoT17, g_mfg.pendingCreatePsos.psoT20,
            g_mfg.pendingCreatePsos.psoT25, g_mfg.pendingCreatePsos.psoT33,
            g_mfg.pendingCreatePsos.psoT40, g_mfg.pendingCreatePsos.psoT60,
            g_mfg.pendingCreatePsos.psoT67, g_mfg.pendingCreatePsos.psoT75,
            g_mfg.pendingCreatePsos.psoT80, g_mfg.pendingCreatePsos.psoT83);
    }
}

static bool ensureExtraTextures(ID3D12Device* dev, ID3D12Resource* refOut, int neededLayers) {
    if (!dev || !refOut) return false;
    neededLayers = std::clamp(neededLayers, 1, MAX_EXTRA_FRAMES);
    D3D12_RESOURCE_DESC rd = refOut->GetDesc();
    if (g_mfg.extraW != (UINT)rd.Width || g_mfg.extraH != rd.Height || g_mfg.extraFmt != rd.Format) {
        releaseExtraTextures();
    }
    if (g_mfg.extraLayersAlloc >= neededLayers && g_mfg.extraRing[0][neededLayers - 1]) {
        return true;
    }
    D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC nd = {};
    nd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    nd.Width = rd.Width; nd.Height = rd.Height;
    nd.DepthOrArraySize = 1; nd.MipLevels = 1;
    nd.Format = rd.Format; nd.SampleDesc.Count = 1;
    for (int i = g_mfg.extraLayersAlloc; i < neededLayers; i++) {
        for (int s = 0; s < RING_SLOTS; s++) {
            if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &nd,
                    D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&g_mfg.extraRing[s][i])))) {
                // Clean up partially allocated layer i without breaking previously allocated layers!
                for (int k = 0; k < s; k++) {
                    if (g_mfg.extraRing[k][i]) { g_mfg.extraRing[k][i]->Release(); g_mfg.extraRing[k][i] = nullptr; }
                }
                return false;
            }
        }
        g_mfg.extraLayersAlloc = i + 1;
    }
    g_mfg.extraW = (UINT)rd.Width;
    g_mfg.extraH = rd.Height;
    g_mfg.extraFmt = rd.Format;
    if (g_mfg.log) {
        g_mfg.log("[RDNA-MLFG] MFG: Allocated %dx%d ring buffers lazily (%ux%u fmt=%d)\n",
            RING_SLOTS, g_mfg.extraLayersAlloc, g_mfg.extraW, g_mfg.extraH, (int)g_mfg.extraFmt);
    }
    return true;
}

static bool ensurePresentCmd(ID3D12Resource* bb) {
    if (!g_mfg.presentQueue || !bb) return false;
    if (!g_mfg.presentDev) {
        if (FAILED(g_mfg.presentQueue->GetDevice(IID_PPV_ARGS(&g_mfg.presentDev)))) return false;
    }
    if (!g_mfg.fence) {
        if (FAILED(g_mfg.presentDev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_mfg.fence)))) return false;
        g_mfg.fenceEv = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    }
    for (int i = 0; i < CMD_RING_SLOTS; i++) {
        if (!g_mfg.cmdAlloc[i]) {
            if (FAILED(g_mfg.presentDev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&g_mfg.cmdAlloc[i])))) return false;
        }
        if (!g_mfg.cmdList[i]) {
            if (FAILED(g_mfg.presentDev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_mfg.cmdAlloc[i], nullptr, IID_PPV_ARGS(&g_mfg.cmdList[i])))) return false;
            g_mfg.cmdList[i]->Close();
        }
    }
    return true;
}

// Acquire a non-stalling CommandList from the 32-slot ring (only waits if that 32-subframes-old slot is still busy)
static ID3D12GraphicsCommandList* beginPresentCmd(uint32_t& outSlot) {
    outSlot = (g_mfg.cmdIdx++) % CMD_RING_SLOTS;
    UINT64 needed = g_mfg.cmdFenceVal[outSlot];
    if (needed > 0 && g_mfg.fence->GetCompletedValue() < needed) {
        LARGE_INTEGER w0{}, w1{};
        QueryPerformanceCounter(&w0);
        g_mfg.fence->SetEventOnCompletion(needed, g_mfg.fenceEv);
        WaitForSingleObject(g_mfg.fenceEv, 500);
        QueryPerformanceCounter(&w1);
        if (g_mfg.qpcFreq.QuadPart > 0) {
            double wMs = 1000.0 * double(w1.QuadPart - w0.QuadPart) / double(g_mfg.qpcFreq.QuadPart);
            double prev = g_mfg.maxBlitWaitMs.load(std::memory_order_relaxed);
            if (wMs > prev) g_mfg.maxBlitWaitMs.store(wMs, std::memory_order_relaxed);
        }
    }
    g_mfg.cmdAlloc[outSlot]->Reset();
    g_mfg.cmdList[outSlot]->Reset(g_mfg.cmdAlloc[outSlot], nullptr);
    return g_mfg.cmdList[outSlot];
}

// Non-blocking submit on presentQueue (ZERO CPU wait! GPU executes Copy -> Present strictly in-order!)
static void submitPresentCmdAsync(uint32_t slot) {
    g_mfg.cmdList[slot]->Close();
    ID3D12CommandList* lists[] = {g_mfg.cmdList[slot]};
    g_mfg.presentQueue->ExecuteCommandLists(1, lists);
    UINT64 fv = ++g_mfg.fenceVal;
    g_mfg.presentQueue->Signal(g_mfg.fence, fv);
    g_mfg.cmdFenceVal[slot] = fv;
}

static void hybridWaitUntil(int64_t targetQpc, double maxWaitMs) {
    if (g_mfg.qpcFreq.QuadPart <= 0 || maxWaitMs <= 0.1) return;
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    int64_t maxTicks = (int64_t)(maxWaitMs * (double)g_mfg.qpcFreq.QuadPart / 1000.0);
    if (targetQpc > now.QuadPart + maxTicks) targetQpc = now.QuadPart + maxTicks;
    const int64_t spinMargin = (g_mfg.qpcFreq.QuadPart * 16LL) / 10000LL; // 1.6 ms spin margin
    while (now.QuadPart < targetQpc) {
        if (g_mfg.scShuttingDown.load(std::memory_order_relaxed) ||
            g_mfg.scResizing.load(std::memory_order_relaxed)) {
            return;
        }
        int64_t rem = targetQpc - now.QuadPart;
        if (rem > spinMargin) {
            DWORD ms = (DWORD)(((rem - spinMargin) * 1000LL) / g_mfg.qpcFreq.QuadPart);
            if (ms >= 1) Sleep(ms);
            else SwitchToThread();
        } else {
            YieldProcessor();
        }
        QueryPerformanceCounter(&now);
    }
}

static void recordCopy(ID3D12GraphicsCommandList* cl, ID3D12Resource* dst, ID3D12Resource* src) {
    D3D12_RESOURCE_DESC sd = src->GetDesc();
    D3D12_RESOURCE_DESC dd = dst->GetDesc();
    if (sd.Width == dd.Width && sd.Height == dd.Height && sd.Format == dd.Format) {
        cl->CopyResource(dst, src);
    } else {
        UINT cw = (UINT)std::min(sd.Width, dd.Width);
        UINT ch = (UINT)std::min(sd.Height, dd.Height);
        D3D12_TEXTURE_COPY_LOCATION dLoc = {dst, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}; dLoc.SubresourceIndex = 0;
        D3D12_TEXTURE_COPY_LOCATION sLoc = {src, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}; sLoc.SubresourceIndex = 0;
        D3D12_BOX box = {0, 0, 0, cw, ch, 1};
        cl->CopyTextureRegion(&dLoc, 0, 0, 0, &sLoc, &box);
    }
}

// Fused non-blocking GPU submission: optionally copies srcTex->bb and/or draws overlay!
static void submitSubFrameBlitAsync(
    ID3D12Resource* bb,
    ID3D12Resource* srcTex,
    D3D12_RESOURCE_STATES srcRestState,
    bool drawOverlay,
    bool fgActive)
{
    uint32_t slot = 0;
    ID3D12GraphicsCommandList* cl = beginPresentCmd(slot);

    if (srcTex) {
        D3D12_RESOURCE_BARRIER b1[2] = {};
        b1[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b1[0].Transition = {srcTex, 0, srcRestState, D3D12_RESOURCE_STATE_COPY_SOURCE};
        b1[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b1[1].Transition = {bb, 0, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST};
        cl->ResourceBarrier(2, b1);

        recordCopy(cl, bb, srcTex);

        D3D12_RESOURCE_BARRIER b2[2] = {};
        b2[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b2[0].Transition = {srcTex, 0, D3D12_RESOURCE_STATE_COPY_SOURCE, srcRestState};
        b2[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b2[1].Transition = {bb, 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PRESENT};
        cl->ResourceBarrier(2, b2);
    }

    if (drawOverlay && g_mfg.overlay.shouldDraw()) {
        OverlaySettings snap{};
        { std::lock_guard<std::mutex> lk(g_mfg.cfgMtx); snap = g_mfg.uiCfg; }
        g_mfg.overlay.drawOntoBackBuffer(
            g_mfg.presentDev, cl, bb,
            snap,
            g_mfg.multiplier.load(std::memory_order_acquire),
            g_mfg.cachedMonitorHz.load(std::memory_order_relaxed),
            fgActive,
            g_mfg.liveBaseFps.load(std::memory_order_relaxed),
            g_mfg.liveOutFps.load(std::memory_order_relaxed),
            g_mfg.liveBaseMs.load(std::memory_order_relaxed),
            g_mfg.liveOutMs.load(std::memory_order_relaxed),
            g_mfg.liveJitterMs.load(std::memory_order_relaxed),
            g_mfg.tele.gpuTs.liveMlfgGpuMs.load(std::memory_order_relaxed),
            g_mfg.liveGpuUtilPct.load(std::memory_order_relaxed),
            g_mfg.tele.benchRecording.load(std::memory_order_relaxed),
            g_mfg.tele.getBenchElapsedSec(),
            g_mfg.backendArchGen.load(std::memory_order_relaxed),
            g_mfg.tele.telemetryEnabled.load(std::memory_order_relaxed),
            g_mfg.tele.collectLogState.load(std::memory_order_relaxed));
    }

    submitPresentCmdAsync(slot);
}

static bool ensureSavedRealTex(ID3D12Device* dev, ID3D12Resource* bb) {
    if (!dev || !bb) return false;
    D3D12_RESOURCE_DESC rd = bb->GetDesc();
    if (g_mfg.savedRealTex &&
        (g_mfg.savedRealW != (UINT)rd.Width || g_mfg.savedRealH != rd.Height || g_mfg.savedRealFmt != rd.Format)) {
        releaseSavedRealTex();
    }
    if (g_mfg.savedRealTex) return true;
    D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC nd = {};
    nd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    nd.Width = rd.Width; nd.Height = rd.Height;
    nd.DepthOrArraySize = 1; nd.MipLevels = 1;
    nd.Format = rd.Format; nd.SampleDesc.Count = 1;
    if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &nd,
            D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&g_mfg.savedRealTex)))) {
        g_mfg.savedRealTex = nullptr;
        return false;
    }
    g_mfg.savedRealW = (UINT)rd.Width;
    g_mfg.savedRealH = rd.Height;
    g_mfg.savedRealFmt = rd.Format;
    if (g_mfg.log) {
        g_mfg.log("[RDNA-MLFG] MFG: Allocated lazy savedRealTex (%ux%u fmt=%d)\n",
            g_mfg.savedRealW, g_mfg.savedRealH, (int)g_mfg.savedRealFmt);
    }
    return true;
}

static void saveBackBufferToSavedRealAsync(ID3D12Resource* bb) {
    if (!bb || !g_mfg.savedRealTex) return;
    uint32_t slot = 0;
    ID3D12GraphicsCommandList* cl = beginPresentCmd(slot);
    D3D12_RESOURCE_BARRIER b1[2] = {};
    b1[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b1[0].Transition = {bb, 0, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE};
    b1[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b1[1].Transition = {g_mfg.savedRealTex, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST};
    cl->ResourceBarrier(2, b1);

    recordCopy(cl, g_mfg.savedRealTex, bb);

    D3D12_RESOURCE_BARRIER b2[2] = {};
    b2[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b2[0].Transition = {bb, 0, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT};
    b2[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b2[1].Transition = {g_mfg.savedRealTex, 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON};
    cl->ResourceBarrier(2, b2);

    submitPresentCmdAsync(slot);
}

// ============================================================================
// CommandList hooks active ONLY during ffxDispatch(0x00020003) when Mult >= 3!
// ============================================================================
static void copyOutToExtra(ID3D12GraphicsCommandList* cl, ID3D12Resource* dst) {
    D3D12_RESOURCE_BARRIER b[3] = {};
    b[0].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    b[0].UAV.pResource = g_mfg.curDispatchOut;
    b[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b[1].Transition = {g_mfg.curDispatchOut, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE};
    b[2].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b[2].Transition = {dst, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
        D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST};
    cl->ResourceBarrier(3, b);
    cl->CopyResource(dst, g_mfg.curDispatchOut);
    D3D12_RESOURCE_BARRIER b2[2] = {};
    b2[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b2[0].Transition = {g_mfg.curDispatchOut, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
        D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
    b2[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b2[1].Transition = {dst, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
        D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON};
    cl->ResourceBarrier(2, b2);
}

static void STDMETHODCALLTYPE hook_MfgSetPSO(ID3D12GraphicsCommandList* cl, ID3D12PipelineState* pso) {
    if (cl == g_mfg.curDispatchCl.load(std::memory_order_acquire)) {
        g_mfg.curClPso = pso;
    }
    auto psoFn = g_mfg.origSetPSO;
    const int n = g_mfg.clVtCount.load(std::memory_order_acquire);
    if (n > 1) {
        void** vt = *(void***)cl;
        for (int i = 0; i < n; ++i) {
            if (g_mfg.clVts[i].vt == vt) { psoFn = g_mfg.clVts[i].origSetPSO; break; }
        }
    }
    psoFn(cl, pso);
}

static void STDMETHODCALLTYPE hook_MfgDispatch(ID3D12GraphicsCommandList* cl, UINT gx, UINT gy, UINT gz) {
    auto dispFn = g_mfg.origDispatch;
    auto psoFn  = g_mfg.origSetPSO;
    const int n = g_mfg.clVtCount.load(std::memory_order_acquire);
    if (n > 1) {
        void** vt = *(void***)cl;
        for (int i = 0; i < n; ++i) {
            if (g_mfg.clVts[i].vt == vt) {
                dispFn = g_mfg.clVts[i].origDispatch;
                psoFn  = g_mfg.clVts[i].origSetPSO;
                break;
            }
        }
    }
    if (cl == g_mfg.curDispatchCl.load(std::memory_order_acquire)) {
        const auto& cp = g_mfg.activeDispatchPsos;
        const int s = g_mfg.curDispatchSlot;
        if (cp.psoStock190 && g_mfg.curClPso == cp.psoStock190 && g_mfg.curDispatchOut) {
            // Reverse chronological dispatch: write LATER sub-frames into extraRing, and leave the FIRST sub-frame
            // (3x: t33, 4x: t25, 5x: t20, 6x: t17) directly in AMD's outTex so AMD blits it straight into bb0!
            // Eliminates savedLastTex + 2 full-frame 3D-queue CopyResource passes + 4 barriers EVERY frame!
            if (g_mfg.curDispatchMult == 3 && cp.psoT33 && cp.psoT67 && g_mfg.extraRing[s][0]) {
                psoFn(cl, cp.psoT67); dispFn(cl, gx, gy, gz); copyOutToExtra(cl, g_mfg.extraRing[s][0]);
                psoFn(cl, cp.psoT33); dispFn(cl, gx, gy, gz);
                psoFn(cl, cp.psoStock190);
                g_mfg.dispatchedExtra = true;
                return;
            } else if (g_mfg.curDispatchMult == 4 && cp.psoT25 && cp.psoT75 &&
                       g_mfg.extraRing[s][0] && g_mfg.extraRing[s][1]) {
                psoFn(cl, cp.psoT75);      dispFn(cl, gx, gy, gz); copyOutToExtra(cl, g_mfg.extraRing[s][1]);
                psoFn(cl, cp.psoStock190); dispFn(cl, gx, gy, gz); copyOutToExtra(cl, g_mfg.extraRing[s][0]);
                psoFn(cl, cp.psoT25);      dispFn(cl, gx, gy, gz);
                psoFn(cl, cp.psoStock190);
                g_mfg.dispatchedExtra = true;
                return;
            } else if (g_mfg.curDispatchMult == 5 && cp.psoT20 && cp.psoT40 && cp.psoT60 && cp.psoT80 &&
                       g_mfg.extraRing[s][0] && g_mfg.extraRing[s][1] && g_mfg.extraRing[s][2]) {
                psoFn(cl, cp.psoT80); dispFn(cl, gx, gy, gz); copyOutToExtra(cl, g_mfg.extraRing[s][2]);
                psoFn(cl, cp.psoT60); dispFn(cl, gx, gy, gz); copyOutToExtra(cl, g_mfg.extraRing[s][1]);
                psoFn(cl, cp.psoT40); dispFn(cl, gx, gy, gz); copyOutToExtra(cl, g_mfg.extraRing[s][0]);
                psoFn(cl, cp.psoT20); dispFn(cl, gx, gy, gz);
                psoFn(cl, cp.psoStock190);
                g_mfg.dispatchedExtra = true;
                return;
            } else if (g_mfg.curDispatchMult == 6 && cp.psoT17 && cp.psoT33 && cp.psoT67 && cp.psoT83 &&
                       g_mfg.extraRing[s][0] && g_mfg.extraRing[s][1] && g_mfg.extraRing[s][2] && g_mfg.extraRing[s][3]) {
                psoFn(cl, cp.psoT83);      dispFn(cl, gx, gy, gz); copyOutToExtra(cl, g_mfg.extraRing[s][3]);
                psoFn(cl, cp.psoT67);      dispFn(cl, gx, gy, gz); copyOutToExtra(cl, g_mfg.extraRing[s][2]);
                psoFn(cl, cp.psoStock190); dispFn(cl, gx, gy, gz); copyOutToExtra(cl, g_mfg.extraRing[s][1]);
                psoFn(cl, cp.psoT33);      dispFn(cl, gx, gy, gz); copyOutToExtra(cl, g_mfg.extraRing[s][0]);
                psoFn(cl, cp.psoT17);      dispFn(cl, gx, gy, gz);
                psoFn(cl, cp.psoStock190);
                g_mfg.dispatchedExtra = true;
                return;
            }
        }
    }
    dispFn(cl, gx, gy, gz);
}

static bool ensureClVtableHookedLocked(ID3D12GraphicsCommandList* cl) {
    if (!cl) return false;
    void** clvt = *(void***)cl;
    if (!clvt) return false;
    const int n = g_mfg.clVtCount.load(std::memory_order_relaxed);
    for (int i = 0; i < n; ++i) {
        if (g_mfg.clVts[i].vt == clvt) return true;
    }
    if (n >= 4) return false;
    if (clvt[14] == (void*)hook_MfgDispatch && clvt[25] == (void*)hook_MfgSetPSO) return true;

    DWORD oldP = 0;
    if (!VirtualProtect(&clvt[14], 16 * sizeof(void*), PAGE_READWRITE, &oldP)) return false;
    auto savedDisp = (decltype(g_mfg.origDispatch))clvt[14];
    auto savedPso  = (decltype(g_mfg.origSetPSO))clvt[25];
    g_mfg.clVts[n].vt           = clvt;
    g_mfg.clVts[n].origDispatch = savedDisp;
    g_mfg.clVts[n].origSetPSO   = savedPso;
    if (n == 0) {
        g_mfg.origDispatch = savedDisp;
        g_mfg.origSetPSO   = savedPso;
    }
    g_mfg.clVtCount.store(n + 1, std::memory_order_release);
    InterlockedExchangePointer(&clvt[14], (void*)hook_MfgDispatch);
    InterlockedExchangePointer(&clvt[25], (void*)hook_MfgSetPSO);
    VirtualProtect(&clvt[14], 16 * sizeof(void*), oldP, &oldP);
    if (g_mfg.log) {
        g_mfg.log("[RDNA-MLFG] MFG: Installed thread-safe CL hook #%d (vt=%p, filtered by curDispatchCl)\n", n + 1, clvt);
    }
    return true;
}

// ============================================================================
// AMD Proxy SwapChain (ffxSC) Present hook -> Game Thread strict FIFO producer!
// ============================================================================
static HRESULT handleProxyPresent(
    IDXGISwapChain* sc,
    UINT syncInterval,
    UINT flags,
    const DXGI_PRESENT_PARAMETERS* params)
{
    auto callOrig = [&]() -> HRESULT {
        if (params && g_mfg.origProxyPresent1) {
            return g_mfg.origProxyPresent1((IDXGISwapChain1*)sc, syncInterval, flags, params);
        }
        return g_mfg.origProxyPresent(sc, syncInterval, flags);
    };

    if (sc != (IDXGISwapChain*)g_mfg.proxySC || g_mfg.inProxyPresent || (flags & DXGI_PRESENT_TEST) ||
        g_mfg.scShuttingDown.load(std::memory_order_acquire)) {
        return callOrig();
    }
    struct ActiveGuard {
        std::atomic<int>& c;
        ActiveGuard(std::atomic<int>& x) : c(x) { c.fetch_add(1, std::memory_order_acq_rel); }
        ~ActiveGuard() { c.fetch_sub(1, std::memory_order_acq_rel); }
    } activeGuard(g_mfg.activeProxyPresents);
    g_mfg.inProxyPresent = true;

    LARGE_INTEGER enterProxyQpc{};
    QueryPerformanceCounter(&enterProxyQpc);
    const double qpcMs = (g_mfg.qpcFreq.QuadPart > 0) ? ((double)g_mfg.qpcFreq.QuadPart / 1000.0) : 1.0;
    const double gameEngineMs = (g_mfg.lastProxyExitQpc > 0)
        ? (double(enterProxyQpc.QuadPart - g_mfg.lastProxyExitQpc) / qpcMs) : 0.0;

    const uint64_t nowTick = GetTickCount64();

    // 1. Refresh active desktop/game monitor Hz every 1s so VRR Auto-Cap stays synced across monitor/mode changes!
    if (nowTick - g_mfg.lastMonitorPollTick >= 1000ULL) {
        g_mfg.lastMonitorPollTick = nowTick;
        refreshMonitorHz(g_mfg.gameHwnd, false);
    }
    const int monHz = g_mfg.cachedMonitorHz.load(std::memory_order_relaxed);

    // 2. Poll Home / Arrows / Space / Digits / F7-F12 hotkeys FIRST so changes apply immediately!
    const bool teleOn = g_mfg.tele.telemetryEnabled.load(std::memory_order_relaxed);
    const uint32_t lSeq = g_mfg.tele.collectLogSeq.load(std::memory_order_acquire);
    const int      lSt  = g_mfg.tele.collectLogState.load(std::memory_order_acquire);
    if (lSt == 2 || lSt == 3) {
        g_mfg.overlay.notifyLogResult(lSeq, lSt, g_mfg.tele.collectFolderName);
    }

    int curMult = g_mfg.multiplier.load(std::memory_order_acquire);
    OverlaySettings cfg{};
    { std::lock_guard<std::mutex> lk(g_mfg.cfgMtx); cfg = g_mfg.uiCfg; }
    bool toggleBench = false;
    bool collectLog  = false;
    if (g_mfg.overlay.pollInput(g_mfg.gameHwnd, cfg, monHz, &toggleBench, teleOn, &collectLog)) {
        bool multChanged = false;
        if (cfg.selectedMode != MODE_DFG && curMult != cfg.selectedMode) {
            curMult = cfg.selectedMode;
            g_mfg.multiplier.store(curMult, std::memory_order_release);
            multChanged = true;
        }
        { std::lock_guard<std::mutex> lk(g_mfg.cfgMtx); g_mfg.uiCfg = cfg; }
        g_mfg.dfgUpSinceTick = 0;
        g_mfg.dfgDownSinceTick = 0;
        g_mfg.dfgLastDownTick = 0;
        g_mfg.dfgDownBackoffMs = 2500ULL;
        g_mfg.dfgProbeReadySinceTick = 0;
        g_mfg.dfgProbeFailUtil = 0.0;
        saveSettingsToIni(cfg, curMult, multChanged);
    }
    if (toggleBench) {
        bool nowRec = g_mfg.tele.toggleManualBenchmark();
        g_mfg.overlay.m_benchRecVisual = nowRec;
    }

    const bool fgOn = g_mfg.fgConfiguredEnabled.load(std::memory_order_acquire) &&
                      (nowTick - g_mfg.lastFgDispatchTick.load(std::memory_order_acquire) < 500ULL);

    // 3. Compute effective VRR ceiling & target output FPS (0.0 = UNCAPPED when VRR_OFF!)
    const int effHz = (cfg.vrrMode == VRR_AUTO) ? (monHz >= 30 ? monHz : 144) : cfg.vrrManualHz;
    if (collectLog) {
        g_mfg.tele.triggerCollectLogSnapshot(
            cfg.selectedMode, curMult, fgOn,
            cfg.vrrMode, effHz, cfg.vrrManualHz, cfg.dfgAuto, cfg.dfgTargetFps);
    }
    const double vrrMaxOutFps = (cfg.vrrMode == VRR_OFF) ? 0.0 : ((double)effHz * 0.965); // e.g. 231.6 FPS @ 240Hz, 139.0 FPS @ 144Hz
    const double targetOutFps = (cfg.selectedMode == MODE_DFG)
        ? (cfg.dfgAuto ? vrrMaxOutFps : (double)cfg.dfgTargetFps)
        : vrrMaxOutFps;
    g_mfg.activeTargetOutFps.store(targetOutFps, std::memory_order_relaxed);

    // 4. Track BOTH CPU render time AND real hardware GPU 3D/Compute busy ratio (D3DKMT) for Dynamic MFG!
    //    Why both? When VRR cap sleeps the CPU (vrrWaitMs > 0), the GPU finishes rendering asynchronously in
    //    parallel, making CPU-only render time appear falsely fast (~3 ms -> 300 FPS). Taking
    //    trueUncappedBaseFps = min(cpuUncappedFps, currentBaseFps / gpuUtil) captures BOTH GPU-bound and
    //    CPU-bound bottlenecks accurately with ZERO 2x<->3x ping-pong oscillation!
    pollGpuUtil(enterProxyQpc.QuadPart);
    const double rawRenderMs = gameEngineMs + g_mfg.lastOrigProxyMs;
    if (rawRenderMs > 1.0 && rawRenderMs < 80.0) {
        double alpha = (rawRenderMs > g_mfg.emaUncappedRenderMs) ? 0.25 : 0.10;
        g_mfg.emaUncappedRenderMs = g_mfg.emaUncappedRenderMs * (1.0 - alpha) + rawRenderMs * alpha;
    }

    // 5. Zero-Jitter Integer Dynamic MFG (DFG 2x <-> 3x <-> 4x <-> 5x <-> 6x) + DVFS Headroom Probe:
    //    Maintains pure 0.00 ms 1/N frame spacing on a steady integer multiplier, avoids premature step-ups
    //    (requires < 90% of targetOutFps sustained for 800 ms), and uses a periodic DVFS Headroom Probe when
    //    VRR-capped so GPU downclocking can NEVER trap DFG at a high multiplier!
    if (cfg.selectedMode == MODE_DFG && fgOn && targetOutFps >= 40.0) {
        const double curBaseFps     = 1000.0 / std::max(2.0, g_mfg.emaGameBaseDtMs.load(std::memory_order_relaxed));
        const double cpuUncappedFps = 1000.0 / std::max(1.5, g_mfg.emaUncappedRenderMs);
        double rawBaseFps           = cpuUncappedFps;
        const bool haveGpu          = g_mfg.gpuProbeReady && (g_mfg.gpuProbeSamples >= 2);
        const double gpuUtilNow     = g_mfg.emaGpuUtil;
        if (haveGpu) {
            // Stepping down 1 multiplier also frees ~3.5% GPU time (1 fewer pass190 + blit)
            const double effGpuUtil     = std::clamp(gpuUtilNow - ((curMult > 2) ? 0.035 : 0.0), 0.12, 1.0);
            const double gpuUncappedFps = curBaseFps / effGpuUtil;
            rawBaseFps = std::min(cpuUncappedFps, gpuUncappedFps);
        }
        if (g_mfg.emaVrrWaitMs < 0.5) {
            rawBaseFps = std::min(rawBaseFps, curBaseFps * 1.03);
        }
        const double maxOutCur = rawBaseFps * (double)curMult;

        // Reset anti-ping-pong backoff as soon as GPU load genuinely drops (scene got lighter!)
        if (g_mfg.dfgDownBackoffMs > 2500ULL) {
            const bool utilDropped = haveGpu && ((gpuUtilNow < 0.62) ||
                (g_mfg.dfgProbeFailUtil > 0.10 && gpuUtilNow <= g_mfg.dfgProbeFailUtil - 0.08));
            const bool longHeadroom = (nowTick - g_mfg.dfgLastSwitchTick >= 15000ULL) &&
                curMult > 2 && rawBaseFps * (double)(curMult - 1) >= targetOutFps * 1.15;
            if (utilDropped || longHeadroom) {
                g_mfg.dfgDownBackoffMs = 2500ULL;
                g_mfg.dfgProbeFailUtil = 0.0;
            }
        }

        const double downMargin = (curMult >= 4) ? 1.04 : 1.06;
        const bool directDownReady = (curMult > 2) && (rawBaseFps * (double)(curMult - 1) >= targetOutFps * downMargin);
        const bool probeEligible = (curMult > 2) && (g_mfg.emaVrrWaitMs >= 1.5) && (!haveGpu || gpuUtilNow < 0.93);
        if (probeEligible) {
            if (g_mfg.dfgProbeReadySinceTick == 0) g_mfg.dfgProbeReadySinceTick = nowTick;
        } else {
            g_mfg.dfgProbeReadySinceTick = 0;
        }
        const uint64_t probeDelayMs = std::max<uint64_t>(3000ULL, g_mfg.dfgDownBackoffMs);
        const bool probeDownReady = probeEligible &&
            (nowTick - g_mfg.dfgProbeReadySinceTick >= probeDelayMs) &&
            (nowTick - g_mfg.dfgLastSwitchTick >= probeDelayMs);

        if (curMult < 6 && maxOutCur < targetOutFps * 0.90) {
            if (g_mfg.dfgUpSinceTick == 0) g_mfg.dfgUpSinceTick = nowTick;
            g_mfg.dfgDownSinceTick = 0;
            if ((nowTick - g_mfg.dfgUpSinceTick >= 800ULL) && (nowTick - g_mfg.dfgLastSwitchTick >= 1000ULL)) {
                if (g_mfg.dfgLastDownTick > 0 && (nowTick - g_mfg.dfgLastDownTick) < 6000ULL) {
                    g_mfg.dfgDownBackoffMs = std::min<uint64_t>(30000ULL, (g_mfg.dfgDownBackoffMs * 5ULL) / 2ULL);
                    if (g_mfg.dfgPreProbeUtil > 0.10) g_mfg.dfgProbeFailUtil = g_mfg.dfgPreProbeUtil;
                }
                int wantMult = (int)std::ceil((targetOutFps * 0.92) / std::max(1.0, rawBaseFps));
                int newMult = std::clamp(wantMult, curMult + 1, std::min(curMult + 2, 6));
                if (g_mfg.log) {
                    g_mfg.log("[RDNA-MLFG] DFG: Step UP %dx -> %dx (estBase=%.1f FPS, curBase=%.1f, gpu=%.0f%%, cpu=%.1f, targetOut=%.1f FPS, backoff=%llums)\n",
                        curMult, newMult, rawBaseFps, curBaseFps, haveGpu ? (gpuUtilNow * 100.0) : -1.0,
                        cpuUncappedFps, targetOutFps, (unsigned long long)g_mfg.dfgDownBackoffMs);
                }
                curMult = newMult;
                g_mfg.multiplier.store(curMult, std::memory_order_release);
                g_mfg.haveRealTarget = false;
                g_mfg.requestPacerReset.store(1, std::memory_order_release);
                g_mfg.dfgLastSwitchTick = nowTick;
                g_mfg.dfgUpSinceTick = 0;
                g_mfg.dfgProbeReadySinceTick = 0;
            }
        } else if (directDownReady || probeDownReady) {
            if (g_mfg.dfgDownSinceTick == 0) g_mfg.dfgDownSinceTick = nowTick;
            g_mfg.dfgUpSinceTick = 0;
            const bool fireDirect = directDownReady &&
                (nowTick - g_mfg.dfgDownSinceTick >= g_mfg.dfgDownBackoffMs) &&
                (nowTick - g_mfg.dfgLastSwitchTick >= g_mfg.dfgDownBackoffMs);
            if (fireDirect || probeDownReady) {
                int newMult = curMult - 1;
                if (g_mfg.log) {
                    g_mfg.log("[RDNA-MLFG] DFG: Step DOWN (%s) %dx -> %dx (estBase=%.1f FPS, curBase=%.1f, vrrWait=%.1fms, gpu=%.0f%%, cpu=%.1f, targetOut=%.1f FPS)\n",
                        fireDirect ? "direct" : "dvfs-probe", curMult, newMult, rawBaseFps, curBaseFps,
                        g_mfg.emaVrrWaitMs, haveGpu ? (gpuUtilNow * 100.0) : -1.0, cpuUncappedFps, targetOutFps);
                }
                curMult = newMult;
                g_mfg.multiplier.store(curMult, std::memory_order_release);
                g_mfg.haveRealTarget = false;
                g_mfg.requestPacerReset.store(1, std::memory_order_release);
                g_mfg.dfgLastSwitchTick = nowTick;
                g_mfg.dfgLastDownTick = nowTick;
                g_mfg.dfgPreProbeUtil = haveGpu ? gpuUtilNow : 0.0;
                g_mfg.dfgDownSinceTick = 0;
                g_mfg.dfgProbeReadySinceTick = 0;
            }
        } else {
            g_mfg.dfgUpSinceTick = 0;
            g_mfg.dfgDownSinceTick = 0;
        }
    }

    // 6. Phase-Locked VRR / DFG Base-FPS Limiter (keeps output locked to targetOutFps with 0.00 ms jitter!)
    const bool capActive = fgOn && targetOutFps >= 30.0 && g_mfg.qpcFreq.QuadPart > 0 &&
                           (cfg.selectedMode == MODE_DFG || curMult >= 2);
    double vrrWaitMs = 0.0;
    if (capActive) {
        const double minBaseDtMs  = (1000.0 * (double)curMult) / targetOutFps;
        const int64_t minTicks    = (int64_t)(minBaseDtMs * qpcMs);
        LARGE_INTEGER curQ{};
        QueryPerformanceCounter(&curQ);
        if (g_mfg.vrrNextProxyQpc > 0) {
            int64_t targetQ = g_mfg.vrrNextProxyQpc + minTicks;
            if (curQ.QuadPart < targetQ) {
                double wMs = double(targetQ - curQ.QuadPart) / qpcMs;
                if (wMs > 0.05 && wMs < 40.0) {
                    LARGE_INTEGER vw0 = curQ;
                    hybridWaitUntil(targetQ, wMs);
                    QueryPerformanceCounter(&curQ);
                    vrrWaitMs = double(curQ.QuadPart - vw0.QuadPart) / qpcMs;
                } else {
                    targetQ = curQ.QuadPart;
                }
            }
            if (targetQ < curQ.QuadPart - (minTicks / 4)) {
                targetQ = curQ.QuadPart;
            }
            g_mfg.vrrNextProxyQpc = targetQ;
        } else {
            g_mfg.vrrNextProxyQpc = curQ.QuadPart;
        }
    } else {
        g_mfg.vrrNextProxyQpc = 0;
    }
    g_mfg.emaVrrWaitMs = g_mfg.emaVrrWaitMs * 0.80 + vrrWaitMs * 0.20;

    // 3. Measure TRUE game base frame time on Game Thread (zero feedback loop from Present Thread sleeps!)
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    double dtMs = 0.0;
    if (g_mfg.lastGamePresentQpc > 0 && g_mfg.qpcFreq.QuadPart > 0) {
        dtMs = double(now.QuadPart - g_mfg.lastGamePresentQpc) / qpcMs;
        // Update pacing EMA only for normal frames (< 40 ms) so a single stutter never inflates sub-frame sleeps
        if (dtMs > 2.0 && dtMs < 40.0) {
            double oldEma = g_mfg.emaGameBaseDtMs.load(std::memory_order_relaxed);
            double alpha = (dtMs < oldEma) ? 0.35 : 0.10;
            double ema = oldEma * (1.0 - alpha) + dtMs * alpha;
            g_mfg.emaGameBaseDtMs.store(ema, std::memory_order_relaxed);
        }
        // Always update overlay telemetry (even during stalls up to 1000 ms!) so overlay NEVER lies when FPS drops!
        if (dtMs > 2.0 && dtMs < 1000.0) {
            double dispAlpha = (dtMs > 45.0) ? 0.30 : 0.15;
            g_mfg.dispEmaBaseDtMs = g_mfg.dispEmaBaseDtMs * (1.0 - dispAlpha) + dtMs * dispAlpha;
            if (g_mfg.prevGameDtMs > 0.0) {
                float jit = (float)fabs(dtMs - g_mfg.prevGameDtMs);
                float oldJ = g_mfg.liveJitterMs.load(std::memory_order_relaxed);
                g_mfg.liveJitterMs.store(oldJ * 0.90f + jit * 0.10f, std::memory_order_relaxed);
            }
            g_mfg.prevGameDtMs = dtMs;

            const bool fgCfgOn = g_mfg.fgConfiguredEnabled.load(std::memory_order_acquire);
            const int mShow = fgCfgOn ? curMult : 1;
            float baseFps = (float)(1000.0 / g_mfg.dispEmaBaseDtMs);
            g_mfg.liveBaseMs.store((float)g_mfg.dispEmaBaseDtMs, std::memory_order_relaxed);
            g_mfg.liveBaseFps.store(baseFps, std::memory_order_relaxed);
            g_mfg.liveOutFps.store(baseFps * (float)mShow, std::memory_order_relaxed);
            g_mfg.liveOutMs.store((float)(g_mfg.dispEmaBaseDtMs / (double)mShow), std::memory_order_relaxed);

            // Feed comprehensive per-mode session & F7 telemetry (captures BOTH FG=OFF and FG=ON!)
            g_mfg.tele.recordBaseFrame(
                fgOn, cfg.selectedMode, curMult,
                (float)dtMs, (float)rawRenderMs,
                g_mfg.liveGpuUtilPct.load(std::memory_order_relaxed),
                (float)vrrWaitMs, syncInterval);
        }
    }
    g_mfg.lastGamePresentQpc = now.QuadPart;

    // 4. Reset per-frame dispatch tracker; AMD's origProxyPresent will invoke fgCallback -> dispatchFrameGenMfg!
    g_mfg.curFrameDispatched = false;

    LARGE_INTEGER p0{}, p1{};
    QueryPerformanceCounter(&p0);
    HRESULT hr = callOrig();
    QueryPerformanceCounter(&p1);
    g_mfg.lastProxyExitQpc = p1.QuadPart;
    const double origProxyMs = double(p1.QuadPart - p0.QuadPart) / qpcMs;
    g_mfg.lastOrigProxyMs = origProxyMs;

    // Stall profiler: if any frame exceeded 55 ms while FG is active, log the EXACT culprit breakdown!
    if (fgOn && (dtMs > 55.0 || origProxyMs > 40.0) && (nowTick - g_mfg.lastAutoResetTick > 2500ULL)) {
        g_mfg.lastAutoResetTick = nowTick;
        g_mfg.requestPacerReset.store(2, std::memory_order_release);
        UINT64 pqLag = 0;
        if (g_mfg.fence) {
            UINT64 done = g_mfg.fence->GetCompletedValue();
            pqLag = (g_mfg.fenceVal > done) ? (g_mfg.fenceVal - done) : 0;
        }
        double blitWait = g_mfg.maxBlitWaitMs.exchange(0.0, std::memory_order_relaxed);
        double dispMs   = g_mfg.lastDispatchMs.load(std::memory_order_relaxed);
        if (g_mfg.log) {
            g_mfg.log("[RDNA-MLFG] MFG-STALL(%dx): dt=%.1fms | gameMs=%.1fms vrrMs=%.1fms origProxyMs=%.1fms dispMs=%.2fms | pqLag=%llu blitWait=%.1fms\n",
                curMult, dtMs, gameEngineMs, vrrWaitMs, origProxyMs, dispMs, (unsigned long long)pqLag, blitWait);
        }
    }

    // 4. If FG was OFF / menu (dispatchFrameGenMfg was NOT called), push a single non-generated Real entry!
    //    (When FG IS active, dispatchFrameGenMfg ALREADY pushed the exact {true, false} pair BEFORE AMD woke its Present Thread!)
    if (SUCCEEDED(hr) && !g_mfg.curFrameDispatched) {
        std::lock_guard<std::mutex> qlk(g_mfg.queueMtx);
        while (g_mfg.presentQueueFifo.size() > 8) g_mfg.presentQueueFifo.pop_front();
        g_mfg.presentQueueFifo.push_back({false, 1, -1, 0});
    }

    g_mfg.inProxyPresent = false;
    return hr;
}

static HRESULT STDMETHODCALLTYPE hook_ProxyPresent(IDXGISwapChain* sc, UINT si, UINT fl) {
    return handleProxyPresent(sc, si, fl, nullptr);
}
static HRESULT STDMETHODCALLTYPE hook_ProxyPresent1(IDXGISwapChain1* sc, UINT si, UINT fl, const DXGI_PRESENT_PARAMETERS* p) {
    return handleProxyPresent(sc, si, fl, p);
}

// ============================================================================
// Real DXGI SwapChain Present / Present1 / ResizeBuffers hooks (Present Thread)
// ============================================================================
static HRESULT handleRealPresent(
    IDXGISwapChain* sc,
    UINT syncInterval,
    UINT flags,
    const DXGI_PRESENT_PARAMETERS* present1Params)
{
    auto callOrig = [&](UINT si, UINT fl) -> HRESULT {
        g_mfg.totalRealPresents.fetch_add(1, std::memory_order_relaxed);
        HRESULT hrP;
        if (present1Params && g_mfg.origPresent1) {
            hrP = g_mfg.origPresent1((IDXGISwapChain1*)sc, si, fl, present1Params);
        } else {
            hrP = g_mfg.origPresent(sc, si, fl);
        }
        // Record true PresentMon-grade present-to-present output frametime across ALL presents (FG=OFF & FG=ON!)
        if (SUCCEEDED(hrP) && !(fl & DXGI_PRESENT_TEST) && g_mfg.qpcFreq.QuadPart > 0) {
            LARGE_INTEGER pq{};
            QueryPerformanceCounter(&pq);
            if (g_mfg.lastOutPresentQpc > 0) {
                float outDtMs = (float)(1000.0 * double(pq.QuadPart - g_mfg.lastOutPresentQpc) / double(g_mfg.qpcFreq.QuadPart));
                const bool fgNow = g_mfg.fgConfiguredEnabled.load(std::memory_order_relaxed) &&
                                   (GetTickCount64() - g_mfg.lastFgDispatchTick.load(std::memory_order_relaxed) < 500ULL);
                int selM = g_mfg.atomicSelectedMode.load(std::memory_order_relaxed);
                g_mfg.tele.recordOutputPresent(fgNow, selM, g_mfg.multiplier.load(std::memory_order_relaxed), outDtMs);
            }
            g_mfg.lastOutPresentQpc = pq.QuadPart;
        }
        return hrP;
    };

    if (sc != (IDXGISwapChain*)g_mfg.realSC || g_mfg.inRealPresent || (flags & DXGI_PRESENT_TEST) ||
        g_mfg.scShuttingDown.load(std::memory_order_acquire) ||
        g_mfg.scResizing.load(std::memory_order_acquire)) {
        return callOrig(syncInterval, flags);
    }
    struct ActiveGuard {
        std::atomic<int>& c;
        ActiveGuard(std::atomic<int>& x) : c(x) { c.fetch_add(1, std::memory_order_acq_rel); }
        ~ActiveGuard() { c.fetch_sub(1, std::memory_order_acq_rel); }
    } activeGuard(g_mfg.activeRealPresents);
    // Double-check after incrementing activeRealPresents so teardown/resize never races!
    if (g_mfg.scShuttingDown.load(std::memory_order_acquire) ||
        g_mfg.scResizing.load(std::memory_order_acquire)) {
        return callOrig(syncInterval, flags);
    }
    g_mfg.inRealPresent = true;

    // Pop the EXACT FIFO identity of THIS realSC->Present() call!
    PresentQueueEntry ent = {false, 2, -1, 0};
    size_t fifoLeft = 0;
    {
        std::lock_guard<std::mutex> qlk(g_mfg.queueMtx);
        if (!g_mfg.presentQueueFifo.empty()) {
            ent = g_mfg.presentQueueFifo.front();
            g_mfg.presentQueueFifo.pop_front();
        }
        fifoLeft = g_mfg.presentQueueFifo.size();
    }

    LARGE_INTEGER enterQpc{};
    QueryPerformanceCounter(&enterQpc);
    const int64_t prevRealQpc = g_mfg.lastRealPresentQpc;
    const int64_t dtSincePrevTicks = (prevRealQpc > 0) ? (enterQpc.QuadPart - prevRealQpc) : 0;
    double dtSincePrevRealMs = (dtSincePrevTicks > 0 && g_mfg.qpcFreq.QuadPart > 0)
        ? (1000.0 * double(dtSincePrevTicks) / double(g_mfg.qpcFreq.QuadPart)) : 0.0;
    g_mfg.lastRealPresentQpc = enterQpc.QuadPart;

    const bool doDiag = (g_mfg.diagPresentLogsLeft.load(std::memory_order_relaxed) > 0) &&
                        (g_mfg.diagPresentLogsLeft.fetch_sub(1, std::memory_order_relaxed) > 0);

    const uint64_t nowTick = GetTickCount64();
    const bool fgActive = g_mfg.fgConfiguredEnabled.load(std::memory_order_acquire) &&
                          (nowTick - g_mfg.lastFgDispatchTick.load(std::memory_order_acquire) < 500ULL);
    const bool needOverlay = g_mfg.overlay.shouldDraw();
    IDXGISwapChain4* sc4 = g_mfg.realSC ? g_mfg.realSC : (IDXGISwapChain4*)sc;

    // CASE 1 (edi = 0): Generated Sub-frame G0_n in 3x..6x mode!
    // Wait ONLY to prevR + d0 (if ahead), present G0_n, record targetR, and RETURN IMMEDIATELY (~0.1 ms)
    // so AMD signals m_presentFence (0x16e8) + proxy buffer release (0x16f0) without serializing Game Frame N+1!
    if (ent.isGenerated && ent.extraCnt > 0 && ent.extraCnt <= MAX_EXTRA_FRAMES &&
        ent.ringSlot >= 0 && ent.ringSlot < RING_SLOTS &&
        g_mfg.presentQueue && sc4 && g_mfg.extraRing[ent.ringSlot][0])
    {
        const int mult = ent.mult; // 3, 4, 5, or 6
        const double qpcMs = (g_mfg.qpcFreq.QuadPart > 0) ? ((double)g_mfg.qpcFreq.QuadPart / 1000.0) : 1.0;
        const int64_t baseTicks = g_mfg.amdBaseTicks.load(std::memory_order_acquire);
        const int64_t prevR = g_mfg.lastRealFramePresentQpc.load(std::memory_order_acquire);
        int64_t d0Ticks = 0;
        if (g_mfg.pacerHookActive && baseTicks > 0) {
            d0Ticks = baseTicks / (int64_t)mult;
        } else if (g_mfg.pacerHookActive) {
            const double tgtCap = g_mfg.activeTargetOutFps.load(std::memory_order_relaxed);
            const double safeWarmMs = (tgtCap >= 30.0) ? std::clamp(1000.0 / tgtCap, 1.5, 16.0) : 3.2;
            d0Ticks = (int64_t)(safeWarmMs * qpcMs);
        }

        if (g_mfg.pacerHookActive && prevR > 0 && d0Ticks > 0) {
            hybridWaitUntil(prevR + d0Ticks, std::clamp((double)d0Ticks / qpcMs, 0.2, 25.0));
        }
        LARGE_INTEGER tG0{};
        QueryPerformanceCounter(&tG0);

        const UINT subFlags = (flags & DXGI_PRESENT_ALLOW_TEARING);
        UINT idx0 = sc4->GetCurrentBackBufferIndex();
        ID3D12Resource* bb0 = nullptr;
        if (SUCCEEDED(sc4->GetBuffer(idx0, IID_PPV_ARGS(&bb0))) && bb0 && ensurePresentCmd(bb0)) {
            if (needOverlay) {
                submitSubFrameBlitAsync(bb0, nullptr, D3D12_RESOURCE_STATE_COMMON, true, true);
            }
            bb0->Release();

            LARGE_INTEGER c0{}, c1{};
            QueryPerformanceCounter(&c0);
            HRESULT hr = callOrig(0, subFlags);
            QueryPerformanceCounter(&c1);
            double call0Ms = 1000.0 * double(c1.QuadPart - c0.QuadPart) / double(g_mfg.qpcFreq.QuadPart);

            int64_t targetR = 0;
            if (g_mfg.pacerHookActive && baseTicks > 0 && prevR > 0) {
                const int64_t maxRem = (baseTicks > d0Ticks) ? (baseTicks - d0Ticks) : 0;
                targetR = prevR + baseTicks;
                if (targetR > tG0.QuadPart + maxRem) targetR = tG0.QuadPart + maxRem;
                if (targetR < tG0.QuadPart) targetR = tG0.QuadPart;
            } else {
                targetR = tG0.QuadPart + (int64_t)(mult - 1) * d0Ticks;
            }

            g_mfg.pendingBurst = { true, mult, ent.ringSlot, ent.extraCnt, tG0.QuadPart, targetR, baseTicks, d0Ticks };
            g_mfg.haveRealTarget = false;

            if (doDiag && g_mfg.log) {
                double d0Ms   = (qpcMs > 0.0) ? ((double)d0Ticks / qpcMs) : 0.0;
                double baseMs = (qpcMs > 0.0) ? ((double)baseTicks / qpcMs) : 0.0;
                g_mfg.log("[RDNA-MLFG] MFG-DIAG G0 %dx: fifo=%zu bb0=%u dtR2G0=%.2fms d0=%.2fms base=%.2fms callMs=%.2fms\n",
                    mult, fifoLeft, idx0, dtSincePrevRealMs, d0Ms, baseMs, call0Ms);
            }

            g_mfg.inRealPresent = false;
            return hr;
        }
        if (bb0) bb0->Release();
    }

    // CASE 2 (edi = 1): Real Frame R_n arriving immediately (~0.15ms after G0_n!)
    // Snapshot R_n to savedRealTex on GPU so proxy/backbuffer unlocks cleanly, present G1..G_{N-2} evenly
    // across [tG0 .. targetR], then blit savedRealTex and present R_n right at targetR!
    if (!ent.isGenerated && g_mfg.pendingBurst.active && g_mfg.presentQueue && sc4) {
        const auto b = g_mfg.pendingBurst;
        g_mfg.pendingBurst.active = false;
        const UINT idxR = sc4->GetCurrentBackBufferIndex();
        ID3D12Resource* bbR = nullptr;
        if (SUCCEEDED(sc4->GetBuffer(idxR, IID_PPV_ARGS(&bbR))) && bbR &&
            ensurePresentCmd(bbR) && ensureSavedRealTex(g_mfg.presentDev, bbR))
        {
            saveBackBufferToSavedRealAsync(bbR);
            bbR->Release();
            bbR = nullptr;

            const double qpcMs = (g_mfg.qpcFreq.QuadPart > 0) ? ((double)g_mfg.qpcFreq.QuadPart / 1000.0) : 1.0;
            const int64_t remTicks = (b.targetRQpc > b.tG0Qpc) ? (b.targetRQpc - b.tG0Qpc) : 0;
            const int64_t subTicks = remTicks / (int64_t)std::max(1, b.mult - 1);
            const double  subDtMs  = (qpcMs > 0.0) ? ((double)subTicks / qpcMs) : 0.0;
            const UINT    subFlags = (flags & DXGI_PRESENT_ALLOW_TEARING);

            HRESULT hr = S_OK;
            auto canContinue = [&]() -> bool {
                return SUCCEEDED(hr) &&
                       !g_mfg.scShuttingDown.load(std::memory_order_acquire) &&
                       !g_mfg.scResizing.load(std::memory_order_acquire);
            };

            LARGE_INTEGER c0{}, c1{};
            double origMidMaxMs = 0.0, origLMs = 0.0, origRMs = 0.0;
            for (int e = 0; e < b.extraCnt; ++e) {
                if (!canContinue() || !g_mfg.extraRing[b.ringSlot][e]) break;
                hybridWaitUntil(b.tG0Qpc + (int64_t)(e + 1) * subTicks, subDtMs);
                if (!canContinue()) break;
                UINT idxE = sc4->GetCurrentBackBufferIndex();
                ID3D12Resource* bbE = nullptr;
                if (SUCCEEDED(sc4->GetBuffer(idxE, IID_PPV_ARGS(&bbE))) && bbE) {
                    submitSubFrameBlitAsync(bbE, g_mfg.extraRing[b.ringSlot][e], D3D12_RESOURCE_STATE_COMMON, needOverlay, true);
                    bbE->Release();
                    notifyAmdAntiLag2(sc, true);
                    QueryPerformanceCounter(&c0);
                    hr = callOrig(0, subFlags);
                    QueryPerformanceCounter(&c1);
                    double callMs = 1000.0 * double(c1.QuadPart - c0.QuadPart) / double(g_mfg.qpcFreq.QuadPart);
                    if (e + 1 == b.extraCnt) {
                        g_mfg.lastGenLastPresentQpc = c0.QuadPart;
                        origLMs = callMs;
                    } else if (callMs > origMidMaxMs) {
                        origMidMaxMs = callMs;
                    }
                }
            }

            double dtR2RMs = 0.0;
            if (canContinue()) {
                hybridWaitUntil(b.tG0Qpc + (int64_t)(b.extraCnt + 1) * subTicks, subDtMs);
                if (canContinue()) {
                    UINT idxFinal = sc4->GetCurrentBackBufferIndex();
                    ID3D12Resource* bbFinal = nullptr;
                    if (SUCCEEDED(sc4->GetBuffer(idxFinal, IID_PPV_ARGS(&bbFinal))) && bbFinal) {
                        submitSubFrameBlitAsync(bbFinal, g_mfg.savedRealTex, D3D12_RESOURCE_STATE_COMMON, needOverlay, true);
                        bbFinal->Release();
                        notifyAmdAntiLag2(sc, false);
                    }
                    LARGE_INTEGER tR{}, tR1{};
                    QueryPerformanceCounter(&tR);
                    const int64_t prevReal = g_mfg.lastRealFramePresentQpc.exchange(tR.QuadPart, std::memory_order_acq_rel);
                    if (prevReal > 0 && qpcMs > 0.0) {
                        dtR2RMs = double(tR.QuadPart - prevReal) / qpcMs;
                    }
                    hr = callOrig(syncInterval, flags);
                    QueryPerformanceCounter(&tR1);
                    origRMs = 1000.0 * double(tR1.QuadPart - tR.QuadPart) / double(g_mfg.qpcFreq.QuadPart);
                }
            }

            if (doDiag && g_mfg.log) {
                double remMs = (qpcMs > 0.0) ? ((double)remTicks / qpcMs) : 0.0;
                g_mfg.log("[RDNA-MLFG] MFG-DIAG BURST %dx: fifo=%zu bbR=%u dtR2R=%.2fms rem=%.2fms subDt=%.2fms callMs=(mid=%.2f,lastG=%.2f,R=%.2f)\n",
                    b.mult, fifoLeft, idxR, dtR2RMs, remMs, subDtMs, origMidMaxMs, origLMs, origRMs);
            }

            uint64_t burst = g_mfg.totalMfgBursts.fetch_add(1, std::memory_order_relaxed) + 1;
            if (burst == 1 || burst == 10 || (burst % 300) == 0) {
                if (g_mfg.log) {
                    g_mfg.log("[RDNA-MLFG] MFG LIVE %dx: burst#%llu | realPresents=%llu | Base=%.1f FPS -> Out=%.1f FPS (subDt=%.2f ms, mlfgGpu=%.2f ms, gpu=%.0f%%, VRAM=%u/%u MB)\n",
                        b.mult, (unsigned long long)burst, (unsigned long long)g_mfg.totalRealPresents.load(),
                        g_mfg.liveBaseFps.load(), g_mfg.liveOutFps.load(), subDtMs,
                        g_mfg.tele.gpuTs.liveMlfgGpuMs.load(std::memory_order_relaxed),
                        g_mfg.liveGpuUtilPct.load(),
                        g_mfg.tele.liveVramUsedMB.load(std::memory_order_relaxed),
                        g_mfg.tele.liveVramBudgetMB.load(std::memory_order_relaxed));
                }
            }

            g_mfg.inRealPresent = false;
            return hr;
        }
        if (bbR) bbR->Release();
    }

    // Draw overlay if open (Home menu / F8 badge / toast) — non-blocking!
    if (needOverlay && g_mfg.presentQueue && sc4) {
        UINT idx = sc4->GetCurrentBackBufferIndex();
        ID3D12Resource* bb = nullptr;
        if (SUCCEEDED(sc4->GetBuffer(idx, IID_PPV_ARGS(&bb))) && bb && ensurePresentCmd(bb)) {
            submitSubFrameBlitAsync(bb, nullptr, D3D12_RESOURCE_STATE_COMMON, true, fgActive);
            bb->Release();
        } else if (bb) {
            bb->Release();
        }
    }

    LARGE_INTEGER r0{}, r1{};
    QueryPerformanceCounter(&r0);
    if (!ent.isGenerated) {
        g_mfg.lastRealFramePresentQpc.store(r0.QuadPart, std::memory_order_release);
    }
    HRESULT hr = callOrig(syncInterval, flags);
    QueryPerformanceCounter(&r1);
    if (doDiag && g_mfg.log) {
        double rMs = 1000.0 * double(r1.QuadPart - r0.QuadPart) / double(g_mfg.qpcFreq.QuadPart);
        double gapLastToRealMs = (!ent.isGenerated && g_mfg.lastGenLastPresentQpc > 0 && g_mfg.qpcFreq.QuadPart > 0)
            ? (1000.0 * double(enterQpc.QuadPart - g_mfg.lastGenLastPresentQpc) / double(g_mfg.qpcFreq.QuadPart)) : 0.0;
        g_mfg.log("[RDNA-MLFG] MFG-DIAG REAL: isGen=%d mult=%d fifo=%zu si=%u fl=0x%X dtPrev=%.2fms gapG2R=%.2fms callMs=%.2fms\n",
            ent.isGenerated ? 1 : 0, ent.mult, fifoLeft, syncInterval, flags, dtSincePrevRealMs, gapLastToRealMs, rMs);
    }
    g_mfg.inRealPresent = false;
    return hr;
}

static HRESULT STDMETHODCALLTYPE hook_RealPresent(IDXGISwapChain* sc, UINT syncInterval, UINT flags) {
    return handleRealPresent(sc, syncInterval, flags, nullptr);
}

static HRESULT STDMETHODCALLTYPE hook_RealPresent1(IDXGISwapChain1* sc, UINT syncInterval, UINT flags, const DXGI_PRESENT_PARAMETERS* params) {
    return handleRealPresent(sc, syncInterval, flags, params);
}

static HRESULT STDMETHODCALLTYPE hook_RealResizeBuffers(
    IDXGISwapChain* sc, UINT bufCount, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags)
{
    if (sc != (IDXGISwapChain*)g_mfg.realSC) {
        return g_mfg.origResizeBuffers(sc, bufCount, w, h, fmt, flags);
    }
    UINT adjBufCount = (bufCount > 0 && bufCount < MIN_REAL_SWAPCHAIN_BUFFERS) ? MIN_REAL_SWAPCHAIN_BUFFERS : bufCount;
    g_mfg.scResizing.store(true, std::memory_order_release);
    waitForActivePresentsZero(500);
    HRESULT hr = S_OK;
    {
        std::lock_guard<std::mutex> lk(g_mfg.mtx);
        releasePresentGpuResources();
        if (g_mfg.log) g_mfg.log("[RDNA-MLFG] MFG: ResizeBuffers(%u->%u, %ux%u, fmt=%d)\n", bufCount, adjBufCount, w, h, (int)fmt);
        hr = g_mfg.origResizeBuffers(sc, adjBufCount, w, h, fmt, flags);
    }
    g_mfg.scResizing.store(false, std::memory_order_release);
    return hr;
}

static HRESULT STDMETHODCALLTYPE hook_RealResizeBuffers1(
    IDXGISwapChain3* sc, UINT bufCount, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags,
    const UINT* nodeMask, IUnknown* const* presentQueues)
{
    if ((IDXGISwapChain*)sc != (IDXGISwapChain*)g_mfg.realSC) {
        return g_mfg.origResizeBuffers1(sc, bufCount, w, h, fmt, flags, nodeMask, presentQueues);
    }
    UINT adjBufCount = bufCount;
    UINT extMasks[MIN_REAL_SWAPCHAIN_BUFFERS] = {};
    IUnknown* extQueues[MIN_REAL_SWAPCHAIN_BUFFERS] = {};
    const UINT* passMasks = nodeMask;
    IUnknown* const* passQueues = presentQueues;
    if (bufCount > 0 && bufCount < MIN_REAL_SWAPCHAIN_BUFFERS) {
        adjBufCount = MIN_REAL_SWAPCHAIN_BUFFERS;
        if (nodeMask && presentQueues) {
            for (UINT i = 0; i < MIN_REAL_SWAPCHAIN_BUFFERS; i++) {
                extMasks[i]  = nodeMask[i < bufCount ? i : 0];
                extQueues[i] = presentQueues[i < bufCount ? i : 0];
            }
            passMasks  = extMasks;
            passQueues = extQueues;
        }
    }
    g_mfg.scResizing.store(true, std::memory_order_release);
    waitForActivePresentsZero(500);
    HRESULT hr = S_OK;
    {
        std::lock_guard<std::mutex> lk(g_mfg.mtx);
        releasePresentGpuResources();
        if (g_mfg.log) g_mfg.log("[RDNA-MLFG] MFG: ResizeBuffers1(%u->%u, %ux%u, fmt=%d)\n", bufCount, adjBufCount, w, h, (int)fmt);
        hr = g_mfg.origResizeBuffers1(sc, adjBufCount, w, h, fmt, flags, passMasks, passQueues);
    }
    g_mfg.scResizing.store(false, std::memory_order_release);
    return hr;
}

static HRESULT STDMETHODCALLTYPE hook_RealSetMaxLatency(IDXGISwapChain2* sc, UINT maxLatency) {
    if ((IDXGISwapChain*)sc == (IDXGISwapChain*)g_mfg.realSC && maxLatency < MIN_REAL_SWAPCHAIN_BUFFERS) {
        maxLatency = MIN_REAL_SWAPCHAIN_BUFFERS;
    }
    return g_mfg.origSetMaxLatency(sc, maxLatency);
}

static void hookProxySwapChain(IDXGISwapChain4* proxySC) {
    if (!proxySC) return;
    std::lock_guard<std::mutex> lk(g_mfg.mtx);
    g_mfg.proxySC = proxySC;
    void** vt = *(void***)proxySC;
    if (vt && vt != g_mfg.hookedProxyVt && vt != g_mfg.hookedRealVt) {
        DWORD oldP = 0;
        VirtualProtect(vt, 24 * sizeof(void*), PAGE_READWRITE, &oldP);
        g_mfg.origProxyPresent  = (decltype(g_mfg.origProxyPresent))vt[8];
        g_mfg.origProxyPresent1 = (decltype(g_mfg.origProxyPresent1))vt[22];
        InterlockedExchangePointer(&vt[8],  (void*)hook_ProxyPresent);
        InterlockedExchangePointer(&vt[22], (void*)hook_ProxyPresent1);
        VirtualProtect(vt, 24 * sizeof(void*), oldP, &oldP);
        g_mfg.hookedProxyVt = vt;
        if (g_mfg.log) {
            g_mfg.log("[RDNA-MLFG] MFG: Hooked FFX proxy SwapChain=%p (lock-step FIFO phase active!)\n", proxySC);
        }
    }
}

static void hookRealSwapChain(IDXGISwapChain4* realSC, ID3D12CommandQueue* presentQueue, HWND hwnd) {
    if (!realSC) return;
    std::lock_guard<std::mutex> lk(g_mfg.mtx);
    if (g_mfg.realSC == realSC && g_mfg.hookedRealVt != nullptr) return;

    g_mfg.scShuttingDown.store(false, std::memory_order_release);
    g_mfg.scResizing.store(false, std::memory_order_release);
    g_mfg.vrrNextProxyQpc = 0;
    g_mfg.lastGenLastPresentQpc = 0;
    g_mfg.realSC = realSC;
    if (g_mfg.presentQueue != presentQueue) {
        if (g_mfg.presentQueue) g_mfg.presentQueue->Release();
        g_mfg.presentQueue = presentQueue;
        if (g_mfg.presentQueue) g_mfg.presentQueue->AddRef();
    }
    if (hwnd) g_mfg.gameHwnd = hwnd;
    g_mfg.lastMonitorPollTick = GetTickCount64();
    refreshMonitorHz(g_mfg.gameHwnd, true);

    // Ensure DXGI kernel flip queue allows all 4x sub-frame flips without throttling CompositionFence!
    DXGI_SWAP_CHAIN_DESC1 sd1{};
    UINT prevLat = 0, newLat = 0;
    HRESULT hrLat = S_FALSE;
    if (SUCCEEDED(realSC->GetDesc1(&sd1))) {
        BOOL isFs = FALSE;
        realSC->GetFullscreenState(&isFs, nullptr);
        g_mfg.tele.onSwapChainInfo(sd1.Width, sd1.Height, sd1.Format, sd1.BufferCount, sd1.Flags,
            g_mfg.cachedMonitorHz.load(std::memory_order_relaxed), isFs != FALSE);
        if (sd1.Flags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT) {
            realSC->GetMaximumFrameLatency(&prevLat);
            hrLat = realSC->SetMaximumFrameLatency(MIN_REAL_SWAPCHAIN_BUFFERS);
            realSC->GetMaximumFrameLatency(&newLat);
        }
    }
    if (presentQueue) {
        ID3D12Device* qDev = nullptr;
        if (SUCCEEDED(presentQueue->GetDevice(IID_PPV_ARGS(&qDev))) && qDev) {
            g_mfg.tele.bindAdapterFromDevice(qDev);
            qDev->Release();
        }
    }

    void** vt = *(void***)realSC;
    if (vt && vt != g_mfg.hookedRealVt) {
        DWORD oldP = 0;
        VirtualProtect(vt, 42 * sizeof(void*), PAGE_READWRITE, &oldP);
        g_mfg.origPresent        = (decltype(g_mfg.origPresent))vt[8];
        g_mfg.origResizeBuffers  = (decltype(g_mfg.origResizeBuffers))vt[13];
        g_mfg.origPresent1       = (decltype(g_mfg.origPresent1))vt[22];
        g_mfg.origSetMaxLatency  = (decltype(g_mfg.origSetMaxLatency))vt[31];
        g_mfg.origResizeBuffers1 = (decltype(g_mfg.origResizeBuffers1))vt[39];
        InterlockedExchangePointer(&vt[8],  (void*)hook_RealPresent);
        InterlockedExchangePointer(&vt[13], (void*)hook_RealResizeBuffers);
        InterlockedExchangePointer(&vt[22], (void*)hook_RealPresent1);
        InterlockedExchangePointer(&vt[31], (void*)hook_RealSetMaxLatency);
        InterlockedExchangePointer(&vt[39], (void*)hook_RealResizeBuffers1);
        VirtualProtect(vt, 42 * sizeof(void*), oldP, &oldP);
        g_mfg.hookedRealVt = vt;
        if (g_mfg.log) {
            g_mfg.log("[RDNA-MLFG] MFG: Hooked real DXGI SwapChain=%p queue=%p hwnd=%p realBufs=%u maxLat=%u->%u (hr=0x%08lX)\n",
                realSC, presentQueue, hwnd, sd1.BufferCount, prevLat, newLat, hrLat);
        }
    }
}

static HRESULT STDMETHODCALLTYPE hook_CreateSwapChainForHwnd(
    IDXGIFactory2* fac, IUnknown* pDevice, HWND hWnd,
    const DXGI_SWAP_CHAIN_DESC1* pDesc,
    const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* pFsDesc,
    IDXGIOutput* pRestrict, IDXGISwapChain1** ppSc)
{
    // CRITICAL FOR 4x MFG:
    // AMD's FrameInterpolationSwapChainDX12 already saved the game's BufferCount (3) into m_proxyBufferCount,
    // and bumped realDesc.BufferCount to >= 3 (2x = 2 presents + 1 free buffer).
    // For 4x MFG (3 presents in GEN + 1 in REAL = 4 presents/frame), realSC MUST have >= 6 buffers so
    // AMD's Presenter Thread NEVER stalls on CompositionFence waiting for an unretired flip-discard buffer!
    DXGI_SWAP_CHAIN_DESC1 modDesc{};
    const DXGI_SWAP_CHAIN_DESC1* passDesc = pDesc;
    UINT origBufs = pDesc ? pDesc->BufferCount : 0;
    if (pDesc &&
        (pDesc->SwapEffect == DXGI_SWAP_EFFECT_FLIP_DISCARD ||
         pDesc->SwapEffect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL) &&
        pDesc->BufferCount < MIN_REAL_SWAPCHAIN_BUFFERS)
    {
        modDesc = *pDesc;
        modDesc.BufferCount = MIN_REAL_SWAPCHAIN_BUFFERS;
        passDesc = &modDesc;
    }
    if (passDesc && g_mfg.log) {
        g_mfg.log("[RDNA-MLFG] MFG: CreateSwapChainForHwnd %ux%u fmt=%d bufCount=%u->%u swapEffect=%u flags=0x%X\n",
            passDesc->Width, passDesc->Height, (int)passDesc->Format, origBufs, passDesc->BufferCount,
            (unsigned)passDesc->SwapEffect, passDesc->Flags);
    }
    HRESULT hr = g_mfg.origCreateScForHwnd(fac, pDevice, hWnd, passDesc, pFsDesc, pRestrict, ppSc);
    if (FAILED(hr) && passDesc != pDesc && pDesc && modDesc.BufferCount > 8) {
        if (g_mfg.log) {
            g_mfg.log("[RDNA-MLFG] MFG: CreateSwapChainForHwnd with bufCount=%u failed (hr=0x%08lX), retrying with bufCount=8\n",
                modDesc.BufferCount, hr);
        }
        modDesc.BufferCount = 8;
        hr = g_mfg.origCreateScForHwnd(fac, pDevice, hWnd, &modDesc, pFsDesc, pRestrict, ppSc);
    }
    if (FAILED(hr) && passDesc != pDesc && pDesc) {
        if (g_mfg.log) {
            g_mfg.log("[RDNA-MLFG] MFG: CreateSwapChainForHwnd with bufCount=%u failed (hr=0x%08lX), retrying with original bufCount=%u\n",
                modDesc.BufferCount, hr, pDesc->BufferCount);
        }
        hr = g_mfg.origCreateScForHwnd(fac, pDevice, hWnd, pDesc, pFsDesc, pRestrict, ppSc);
    }
    if (SUCCEEDED(hr) && ppSc && *ppSc) {
        IDXGISwapChain4* sc4 = nullptr;
        ID3D12CommandQueue* pq = nullptr;
        if (SUCCEEDED((*ppSc)->QueryInterface(IID_PPV_ARGS(&sc4))) && sc4) {
            if (pDevice) pDevice->QueryInterface(IID_PPV_ARGS(&pq));
            hookRealSwapChain(sc4, pq, hWnd);
            if (pq) pq->Release();
            sc4->Release();
        }
    }
    return hr;
}

static bool tryHandleSwapChainCreate(
    void* context, void* desc, const void* memCb,
    uint32_t (*origCreateContext)(void*, void*, const void*),
    uint32_t& outRc)
{
    auto* hdr = (FfxSwapChainHeader*)desc;
    for (auto* p = hdr; p != nullptr; p = p->pNext) {
        IDXGIFactory2* fac2 = nullptr;
        IDXGISwapChain4** ppSwapchain = nullptr;
        bool matched = false;

        if (p->type == DESC_SC_FOR_HWND_DX12) {
            matched = true;
            auto* scd = (FfxCreateSwapChainForHwndDX12*)p;
            ppSwapchain = scd->swapchain;
            if (scd->dxgiFactory) scd->dxgiFactory->QueryInterface(IID_PPV_ARGS(&fac2));
        } else if (p->type == DESC_SC_NEW_DX12) {
            matched = true;
            auto* ncd = (FfxCreateSwapChainNewDX12*)p;
            ppSwapchain = ncd->swapchain;
            if (ncd->dxgiFactory) ncd->dxgiFactory->QueryInterface(IID_PPV_ARGS(&fac2));
        } else if (p->type == DESC_SC_WRAP_DX12) {
            // CRITICAL: FSR 4.0.2 WRAP_DX12 (0x00030001, e.g. Cyberpunk 2077) calls oldSc->GetParent(IDXGIFactory2),
            // IMMEDIATELY calls oldSc->Release() (destroying oldSc!), and creates a brand-new real DXGI SwapChain
            // via factory->CreateSwapChainForHwnd()! NEVER dereference oldSc after origCreateContext()!
            matched = true;
            auto* wcd = (FfxCreateSwapChainWrapDX12*)p;
            ppSwapchain = wcd->swapchain;
            IDXGISwapChain4* oldSc = (wcd->swapchain && *wcd->swapchain) ? *wcd->swapchain : nullptr;
            if (oldSc) {
                if (FAILED(oldSc->GetParent(IID_PPV_ARGS(&fac2))) || !fac2) {
                    IDXGIFactory* fac1 = nullptr;
                    if (SUCCEEDED(oldSc->GetParent(IID_PPV_ARGS(&fac1))) && fac1) {
                        fac1->QueryInterface(IID_PPV_ARGS(&fac2));
                        fac1->Release();
                    }
                }
            }
        }

        if (!matched) continue;

        if (fac2) {
            // Normalize via QI to match the exact IDXGIFactory2 vtable AMD's createFrameinterpolationSwapchainForHwndDX12 calls
            IDXGIFactory2* fac2qi = nullptr;
            if (SUCCEEDED(fac2->QueryInterface(IID_PPV_ARGS(&fac2qi))) && fac2qi) {
                fac2->Release();
                fac2 = fac2qi;
            }
            void** vt = *(void***)fac2;
            DWORD oldP = 0;
            VirtualProtect(&vt[15], sizeof(void*), PAGE_READWRITE, &oldP);
            auto saved = (decltype(g_mfg.origCreateScForHwnd))vt[15];
            g_mfg.origCreateScForHwnd = saved;
            InterlockedExchangePointer(&vt[15], (void*)hook_CreateSwapChainForHwnd);

            outRc = origCreateContext(context, desc, memCb);

            InterlockedExchangePointer(&vt[15], (void*)saved);
            VirtualProtect(&vt[15], sizeof(void*), oldP, &oldP);
            fac2->Release();
        } else {
            outRc = origCreateContext(context, desc, memCb);
        }

        if (outRc == 0) {
            if (context) g_mfg.scContext = *(void**)context;
            if (ppSwapchain && *ppSwapchain) hookProxySwapChain(*ppSwapchain);
        }
        return true;
    }
    return false;
}

// Called from ffxDispatch(0x00020003) on Game Thread (sync) or Worker Thread (async)
static uint32_t dispatchFrameGenMfg(
    void* contextPtr, const void* desc,
    uint32_t (*origDispatch)(void*, const void*))
{
    g_mfg.lastFgDispatchTick.store(GetTickCount64(), std::memory_order_release);
    g_mfg.curFrameDispatched = true;

    const int mult = g_mfg.multiplier.load(std::memory_order_acquire);
    auto pushFgPair = [&](int m, int sl, int ex) {
        std::lock_guard<std::mutex> qlk(g_mfg.queueMtx);
        // Always trim in WHOLE PAIRS (2 entries) so {isGen=true, isGen=false} phase can NEVER invert!
        while (g_mfg.presentQueueFifo.size() >= 8) {
            g_mfg.presentQueueFifo.pop_front();
            if (!g_mfg.presentQueueFifo.empty()) g_mfg.presentQueueFifo.pop_front();
        }
        g_mfg.presentQueueFifo.push_back({true,  m, sl, ex});
        g_mfg.presentQueueFifo.push_back({false, m, -1, 0});
    };

    const uint8_t* raw = (const uint8_t*)desc;
    const bool isResetFrame = (raw[268] != 0);
    // Capture HDR transfer function & luminance metadata cleanly once/when changed
    {
        static uint32_t sLastTf = 0xFFFFFFFFu;
        static float sLastMaxL = -1.0f;
        uint32_t tf = *(const uint32_t*)(raw + 272);
        float minL  = *(const float*)(raw + 276);
        float maxL  = *(const float*)(raw + 280);
        if (tf != sLastTf || fabsf(maxL - sLastMaxL) > 1.0f) {
            sLastTf = tf; sLastMaxL = maxL;
            g_mfg.tele.onFgDispatchMeta(tf, minL, maxL);
        }
    }

    auto* cl = *(ID3D12GraphicsCommandList* const*)(raw + 16);
    auto* out0 = *(ID3D12Resource* const*)(raw + 72);

    if (mult <= 2 || isResetFrame || !contextPtr || !cl || !out0 ||
        g_mfg.scShuttingDown.load(std::memory_order_acquire) ||
        g_mfg.scResizing.load(std::memory_order_acquire)) {
        ID3D12Device* tsDev = g_mfg.lastFgDevice.load(std::memory_order_acquire);
        int tsSlot = (!isResetFrame && tsDev && cl && !g_mfg.scShuttingDown.load(std::memory_order_acquire) &&
                      !g_mfg.scResizing.load(std::memory_order_acquire))
            ? g_mfg.tele.gpuTs.beginMlfg(tsDev, g_mfg.presentQueue, cl) : -1;
        LARGE_INTEGER d0{}, d1{};
        QueryPerformanceCounter(&d0);
        uint32_t rc = origDispatch(contextPtr, desc);
        QueryPerformanceCounter(&d1);
        g_mfg.tele.gpuTs.endMlfg(cl, tsSlot);
        if (g_mfg.qpcFreq.QuadPart > 0) {
            g_mfg.lastDispatchMs.store(1000.0 * double(d1.QuadPart - d0.QuadPart) / double(g_mfg.qpcFreq.QuadPart), std::memory_order_relaxed);
        }
        if (rc == 0) pushFgPair(2, -1, 0);
        return rc;
    }

    void* ctx = *(void**)contextPtr;
    std::lock_guard<std::mutex> lk(g_mfg.mtx);
    auto it = g_mfg.ctxPsos.find(ctx);
    if (it == g_mfg.ctxPsos.end() || !it->second.psoStock190 || !it->second.fgDevice ||
        g_mfg.scShuttingDown.load(std::memory_order_acquire) ||
        g_mfg.scResizing.load(std::memory_order_acquire) ||
        !ensureExtraTextures(it->second.fgDevice, out0, mult - 2))
    {
        LARGE_INTEGER d0{}, d1{};
        QueryPerformanceCounter(&d0);
        uint32_t rc = origDispatch(contextPtr, desc);
        QueryPerformanceCounter(&d1);
        if (g_mfg.qpcFreq.QuadPart > 0) {
            g_mfg.lastDispatchMs.store(1000.0 * double(d1.QuadPart - d0.QuadPart) / double(g_mfg.qpcFreq.QuadPart), std::memory_order_relaxed);
        }
        if (rc == 0) pushFgPair(2, -1, 0);
        return rc;
    }

    const int slot = (int)(g_mfg.writeSlotSeq.fetch_add(1, std::memory_order_relaxed) % RING_SLOTS);
    g_mfg.activeDispatchPsos = it->second;
    const bool clHooked = ensureClVtableHookedLocked(cl);
    g_mfg.curClPso = nullptr;
    g_mfg.curDispatchOut = out0;
    g_mfg.curDispatchMult = mult;
    g_mfg.curDispatchSlot = slot;
    g_mfg.dispatchedExtra = false;
    if (clHooked) {
        g_mfg.curDispatchCl.store(cl, std::memory_order_release);
    }

    int tsSlot = g_mfg.tele.gpuTs.beginMlfg(it->second.fgDevice, g_mfg.presentQueue, cl);
    LARGE_INTEGER d0{}, d1{};
    QueryPerformanceCounter(&d0);
    uint32_t rc = origDispatch(contextPtr, desc);
    QueryPerformanceCounter(&d1);
    g_mfg.tele.gpuTs.endMlfg(cl, tsSlot);

    g_mfg.curDispatchCl.store(nullptr, std::memory_order_release);

    if (g_mfg.qpcFreq.QuadPart > 0) {
        g_mfg.lastDispatchMs.store(1000.0 * double(d1.QuadPart - d0.QuadPart) / double(g_mfg.qpcFreq.QuadPart), std::memory_order_relaxed);
    }

    if (rc == 0) {
        if (g_mfg.dispatchedExtra) pushFgPair(mult, slot, mult - 2);
        else                       pushFgPair(2, -1, 0);
    }
    return rc;
}

} // namespace mfg

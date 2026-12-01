#include <cstdio>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

static uint32_t initFp16Off(uint32_t origOff) {
    return 10657152u + 2u * (origOff - 10385664u);
}

// 32-Pixel-Wide Wave-Uniform SCALAR-SMEM Weight GEMM + Native dot2add (v_dot2_f32_f16) for RDNA 2 (Pure SM 6.6)
// Every lane (0..31) owns 1 complete pixel across all 16 output channels (WM16):
//  - 100% wave-uniform weight loads -> s_buffer_load_dwordx4 (SMEM scalar cache, 0 VGPRs, 2x fewer loads!)
//  - 1x TileB per lane (8 VGPRs instead of 16!)
//  - Native dot2add (v_dot2_f32_f16) dual-accumulates directly in FP32
//  - ZERO ds_bpermute, ZERO alloca, <15 KB DXBC (100% L1 I-cache fit)
static const char* kRdna2ConvHeader = R"HLSL(cbuffer CsTensorSizes : register(b1) { uint4 tensorSizes[92]; };
ByteAddressBuffer InitializerBuffer : register(t0);
RWByteAddressBuffer ScratchBuffer : register(u0);

struct WM {
    float r0, r1, r2, r3, r4, r5, r6, r7;
};

struct WM16 {
    float r0, r1, r2, r3, r4, r5, r6, r7;
    float r8, r9, r10, r11, r12, r13, r14, r15;
};

struct H8 {
    float16_t2 v0, v1, v2, v3;
};

struct TileB {
    H8 lo;
    H8 hi;
};

float16_t2 U2H2(uint u) {
    return float16_t2(asfloat16(uint16_t(u & 0xFFFFu)), asfloat16(uint16_t(u >> 16u)));
}

H8 UnpackU4ToH8(uint4 u) {
    H8 h;
    h.v0 = U2H2(u.x); h.v1 = U2H2(u.y); h.v2 = U2H2(u.z); h.v3 = U2H2(u.w);
    return h;
}

TileB LoadScratchTileB(uint byteOff, uint col) {
    uint base = byteOff + col * 32u;
    TileB t;
    t.lo = UnpackU4ToH8(ScratchBuffer.Load4(base));
    t.hi = UnpackU4ToH8(ScratchBuffer.Load4(base + 16u));
    return t;
}

TileB LoadScratchTileB_s(uint byteOff, uint stride, uint col) {
    uint base = byteOff + col * stride;
    TileB t;
    t.lo = UnpackU4ToH8(ScratchBuffer.Load4(base));
    t.hi = UnpackU4ToH8(ScratchBuffer.Load4(base + 16u));
    return t;
}

WM LoadBiasAcc(uint initBiasByteOff, uint lane) {
    uint addr = initBiasByteOff + (lane >> 4u) * 32u;
    float4 lo = asfloat(InitializerBuffer.Load4(addr));
    float4 hi = asfloat(InitializerBuffer.Load4(addr + 16u));
    WM m;
    m.r0 = lo.x; m.r1 = lo.y; m.r2 = lo.z; m.r3 = lo.w;
    m.r4 = hi.x; m.r5 = hi.y; m.r6 = hi.z; m.r7 = hi.w;
    return m;
}

WM16 LoadBiasAcc16(uint initBiasByteOff) {
    float4 v0 = asfloat(InitializerBuffer.Load4(initBiasByteOff +  0u));
    float4 v1 = asfloat(InitializerBuffer.Load4(initBiasByteOff + 16u));
    float4 v2 = asfloat(InitializerBuffer.Load4(initBiasByteOff + 32u));
    float4 v3 = asfloat(InitializerBuffer.Load4(initBiasByteOff + 48u));
    WM16 m;
    m.r0 = v0.x; m.r1 = v0.y; m.r2 = v0.z; m.r3 = v0.w;
    m.r4 = v1.x; m.r5 = v1.y; m.r6 = v1.z; m.r7 = v1.w;
    m.r8 = v2.x; m.r9 = v2.y; m.r10 = v2.z; m.r11 = v2.w;
    m.r12 = v3.x; m.r13 = v3.y; m.r14 = v3.z; m.r15 = v3.w;
    return m;
}

WM16 ZeroAcc16() {
    WM16 m;
    m.r0=0; m.r1=0; m.r2=0; m.r3=0; m.r4=0; m.r5=0; m.r6=0; m.r7=0;
    m.r8=0; m.r9=0; m.r10=0; m.r11=0; m.r12=0; m.r13=0; m.r14=0; m.r15=0;
    return m;
}

float Dot16Acc(uint4 aLoU, uint4 aHiU, TileB b, float acc) {
    float s0 = dot2add(U2H2(aLoU.x), b.lo.v0, acc);
    float s1 = dot2add(U2H2(aLoU.y), b.lo.v1, 0.0f);
    s0 = dot2add(U2H2(aLoU.z), b.lo.v2, s0);
    s1 = dot2add(U2H2(aLoU.w), b.lo.v3, s1);
    s0 = dot2add(U2H2(aHiU.x), b.hi.v0, s0);
    s1 = dot2add(U2H2(aHiU.y), b.hi.v1, s1);
    s0 = dot2add(U2H2(aHiU.z), b.hi.v2, s0);
    s1 = dot2add(U2H2(aHiU.w), b.hi.v3, s1);
    return s0 + s1;
}

WM WmmaAccDirect(uint initFp16ByteOff, TileB b, WM c, uint mBase) {
    uint wAddr = initFp16ByteOff + mBase * 32u;
    WM o;
    o.r0 = Dot16Acc(InitializerBuffer.Load4(wAddr +   0u), InitializerBuffer.Load4(wAddr +  16u), b, c.r0);
    o.r1 = Dot16Acc(InitializerBuffer.Load4(wAddr +  32u), InitializerBuffer.Load4(wAddr +  48u), b, c.r1);
    o.r2 = Dot16Acc(InitializerBuffer.Load4(wAddr +  64u), InitializerBuffer.Load4(wAddr +  80u), b, c.r2);
    o.r3 = Dot16Acc(InitializerBuffer.Load4(wAddr +  96u), InitializerBuffer.Load4(wAddr + 112u), b, c.r3);
    o.r4 = Dot16Acc(InitializerBuffer.Load4(wAddr + 128u), InitializerBuffer.Load4(wAddr + 144u), b, c.r4);
    o.r5 = Dot16Acc(InitializerBuffer.Load4(wAddr + 160u), InitializerBuffer.Load4(wAddr + 176u), b, c.r5);
    o.r6 = Dot16Acc(InitializerBuffer.Load4(wAddr + 192u), InitializerBuffer.Load4(wAddr + 208u), b, c.r6);
    o.r7 = Dot16Acc(InitializerBuffer.Load4(wAddr + 224u), InitializerBuffer.Load4(wAddr + 240u), b, c.r7);
    return o;
}

// 4-Row-Interleaved Scalar-SMEM dot2add block: zero v_add_f32 overhead, zero 4-cycle RAW stalls!
void Dot4Rows(uint w0, uint w1, uint w2, uint w3, TileB b,
              inout float c0, inout float c1, inout float c2, inout float c3) {
    uint4 a0L = InitializerBuffer.Load4(w0);
    uint4 a1L = InitializerBuffer.Load4(w1);
    uint4 a2L = InitializerBuffer.Load4(w2);
    uint4 a3L = InitializerBuffer.Load4(w3);
    c0 = dot2add(U2H2(a0L.x), b.lo.v0, c0);
    c1 = dot2add(U2H2(a1L.x), b.lo.v0, c1);
    c2 = dot2add(U2H2(a2L.x), b.lo.v0, c2);
    c3 = dot2add(U2H2(a3L.x), b.lo.v0, c3);
    c0 = dot2add(U2H2(a0L.y), b.lo.v1, c0);
    c1 = dot2add(U2H2(a1L.y), b.lo.v1, c1);
    c2 = dot2add(U2H2(a2L.y), b.lo.v1, c2);
    c3 = dot2add(U2H2(a3L.y), b.lo.v1, c3);
    c0 = dot2add(U2H2(a0L.z), b.lo.v2, c0);
    c1 = dot2add(U2H2(a1L.z), b.lo.v2, c1);
    c2 = dot2add(U2H2(a2L.z), b.lo.v2, c2);
    c3 = dot2add(U2H2(a3L.z), b.lo.v2, c3);
    c0 = dot2add(U2H2(a0L.w), b.lo.v3, c0);
    c1 = dot2add(U2H2(a1L.w), b.lo.v3, c1);
    c2 = dot2add(U2H2(a2L.w), b.lo.v3, c2);
    c3 = dot2add(U2H2(a3L.w), b.lo.v3, c3);

    uint4 a0H = InitializerBuffer.Load4(w0 + 16u);
    uint4 a1H = InitializerBuffer.Load4(w1 + 16u);
    uint4 a2H = InitializerBuffer.Load4(w2 + 16u);
    uint4 a3H = InitializerBuffer.Load4(w3 + 16u);
    c0 = dot2add(U2H2(a0H.x), b.hi.v0, c0);
    c1 = dot2add(U2H2(a1H.x), b.hi.v0, c1);
    c2 = dot2add(U2H2(a2H.x), b.hi.v0, c2);
    c3 = dot2add(U2H2(a3H.x), b.hi.v0, c3);
    c0 = dot2add(U2H2(a0H.y), b.hi.v1, c0);
    c1 = dot2add(U2H2(a1H.y), b.hi.v1, c1);
    c2 = dot2add(U2H2(a2H.y), b.hi.v1, c2);
    c3 = dot2add(U2H2(a3H.y), b.hi.v1, c3);
    c0 = dot2add(U2H2(a0H.z), b.hi.v2, c0);
    c1 = dot2add(U2H2(a1H.z), b.hi.v2, c1);
    c2 = dot2add(U2H2(a2H.z), b.hi.v2, c2);
    c3 = dot2add(U2H2(a3H.z), b.hi.v2, c3);
    c0 = dot2add(U2H2(a0H.w), b.hi.v3, c0);
    c1 = dot2add(U2H2(a1H.w), b.hi.v3, c1);
    c2 = dot2add(U2H2(a2H.w), b.hi.v3, c2);
    c3 = dot2add(U2H2(a3H.w), b.hi.v3, c3);
}

// 100% Wave-Uniform Scalar-SMEM Weight GEMM across 32 pixels x 16 channels!
void Gemm16Scalar(uint wAddr, TileB b, inout WM16 c) {
    Dot4Rows(wAddr +   0u, wAddr +  32u, wAddr +  64u, wAddr +  96u, b, c.r0,  c.r1,  c.r2,  c.r3);
    Dot4Rows(wAddr + 128u, wAddr + 160u, wAddr + 192u, wAddr + 224u, b, c.r4,  c.r5,  c.r6,  c.r7);
    Dot4Rows(wAddr + 256u, wAddr + 288u, wAddr + 320u, wAddr + 352u, b, c.r8,  c.r9,  c.r10, c.r11);
    Dot4Rows(wAddr + 384u, wAddr + 416u, wAddr + 448u, wAddr + 480u, b, c.r12, c.r13, c.r14, c.r15);
}

uint4 AccToU4(WM c) {
    return uint4(
        f32tof16(c.r0) | (f32tof16(c.r1) << 16u),
        f32tof16(c.r2) | (f32tof16(c.r3) << 16u),
        f32tof16(c.r4) | (f32tof16(c.r5) << 16u),
        f32tof16(c.r6) | (f32tof16(c.r7) << 16u));
}

void StoreScratch16(uint byteOff, uint lane, WM16 c) {
    uint base = byteOff + lane * 32u;
    ScratchBuffer.Store4(base, uint4(
        f32tof16(c.r0) | (f32tof16(c.r1) << 16u),
        f32tof16(c.r2) | (f32tof16(c.r3) << 16u),
        f32tof16(c.r4) | (f32tof16(c.r5) << 16u),
        f32tof16(c.r6) | (f32tof16(c.r7) << 16u)));
    ScratchBuffer.Store4(base + 16u, uint4(
        f32tof16(c.r8)  | (f32tof16(c.r9)  << 16u),
        f32tof16(c.r10) | (f32tof16(c.r11) << 16u),
        f32tof16(c.r12) | (f32tof16(c.r13) << 16u),
        f32tof16(c.r14) | (f32tof16(c.r15) << 16u)));
}

WM16 LoadScratchAcc16(uint byteOff, uint lane) {
    uint base = byteOff + lane * 32u;
    uint4 u0 = ScratchBuffer.Load4(base);
    uint4 u1 = ScratchBuffer.Load4(base + 16u);
    float16_t2 a0=U2H2(u0.x), a1=U2H2(u0.y), a2=U2H2(u0.z), a3=U2H2(u0.w);
    float16_t2 b0=U2H2(u1.x), b1=U2H2(u1.y), b2=U2H2(u1.z), b3=U2H2(u1.w);
    WM16 o;
    o.r0=float(a0.x); o.r1=float(a0.y); o.r2=float(a1.x); o.r3=float(a1.y);
    o.r4=float(a2.x); o.r5=float(a2.y); o.r6=float(a3.x); o.r7=float(a3.y);
    o.r8=float(b0.x); o.r9=float(b0.y); o.r10=float(b1.x); o.r11=float(b1.y);
    o.r12=float(b2.x); o.r13=float(b2.y); o.r14=float(b3.x); o.r15=float(b3.y);
    return o;
}

WM16 ReluAcc16(WM16 c) {
    WM16 o;
    o.r0=max(c.r0,0.0f); o.r1=max(c.r1,0.0f); o.r2=max(c.r2,0.0f); o.r3=max(c.r3,0.0f);
    o.r4=max(c.r4,0.0f); o.r5=max(c.r5,0.0f); o.r6=max(c.r6,0.0f); o.r7=max(c.r7,0.0f);
    o.r8=max(c.r8,0.0f); o.r9=max(c.r9,0.0f); o.r10=max(c.r10,0.0f); o.r11=max(c.r11,0.0f);
    o.r12=max(c.r12,0.0f); o.r13=max(c.r13,0.0f); o.r14=max(c.r14,0.0f); o.r15=max(c.r15,0.0f);
    return o;
}

float lrelu02(float x) { return (x > 0.0f) ? x : (x * 0.2f); }
WM16 LeakyRelu02Acc16(WM16 c) {
    WM16 o;
    o.r0=lrelu02(c.r0); o.r1=lrelu02(c.r1); o.r2=lrelu02(c.r2); o.r3=lrelu02(c.r3);
    o.r4=lrelu02(c.r4); o.r5=lrelu02(c.r5); o.r6=lrelu02(c.r6); o.r7=lrelu02(c.r7);
    o.r8=lrelu02(c.r8); o.r9=lrelu02(c.r9); o.r10=lrelu02(c.r10); o.r11=lrelu02(c.r11);
    o.r12=lrelu02(c.r12); o.r13=lrelu02(c.r13); o.r14=lrelu02(c.r14); o.r15=lrelu02(c.r15);
    return o;
}

WM16 AddAcc16(WM16 a, WM16 b) {
    WM16 o;
    o.r0=a.r0+b.r0; o.r1=a.r1+b.r1; o.r2=a.r2+b.r2; o.r3=a.r3+b.r3;
    o.r4=a.r4+b.r4; o.r5=a.r5+b.r5; o.r6=a.r6+b.r6; o.r7=a.r7+b.r7;
    o.r8=a.r8+b.r8; o.r9=a.r9+b.r9; o.r10=a.r10+b.r10; o.r11=a.r11+b.r11;
    o.r12=a.r12+b.r12; o.r13=a.r13+b.r13; o.r14=a.r14+b.r14; o.r15=a.r15+b.r15;
    return o;
}

WM16 MaskZeroAcc16(WM16 c, bool oob) {
    WM16 o;
    o.r0=oob?0:c.r0; o.r1=oob?0:c.r1; o.r2=oob?0:c.r2; o.r3=oob?0:c.r3;
    o.r4=oob?0:c.r4; o.r5=oob?0:c.r5; o.r6=oob?0:c.r6; o.r7=oob?0:c.r7;
    o.r8=oob?0:c.r8; o.r9=oob?0:c.r9; o.r10=oob?0:c.r10; o.r11=oob?0:c.r11;
    o.r12=oob?0:c.r12; o.r13=oob?0:c.r13; o.r14=oob?0:c.r14; o.r15=oob?0:c.r15;
    return o;
}

WM MaskZeroAcc(WM c, bool oob) {
    WM o;
    o.r0 = oob ? 0.0f : c.r0; o.r1 = oob ? 0.0f : c.r1; o.r2 = oob ? 0.0f : c.r2; o.r3 = oob ? 0.0f : c.r3;
    o.r4 = oob ? 0.0f : c.r4; o.r5 = oob ? 0.0f : c.r5; o.r6 = oob ? 0.0f : c.r6; o.r7 = oob ? 0.0f : c.r7;
    return o;
}

void StoreScratch16_s(uint byteOff, uint stride, uint lane, WM16 c) {
    uint base = byteOff + lane * stride;
    ScratchBuffer.Store4(base, uint4(
        f32tof16(c.r0) | (f32tof16(c.r1) << 16u),
        f32tof16(c.r2) | (f32tof16(c.r3) << 16u),
        f32tof16(c.r4) | (f32tof16(c.r5) << 16u),
        f32tof16(c.r6) | (f32tof16(c.r7) << 16u)));
    ScratchBuffer.Store4(base + 16u, uint4(
        f32tof16(c.r8)  | (f32tof16(c.r9)  << 16u),
        f32tof16(c.r10) | (f32tof16(c.r11) << 16u),
        f32tof16(c.r12) | (f32tof16(c.r13) << 16u),
        f32tof16(c.r14) | (f32tof16(c.r15) << 16u)));
}

void StoreScratchB_s(uint byteOff, uint stride, uint lane, uint4 b) {
    ScratchBuffer.Store4(byteOff + (lane & 15u) * stride + (lane >> 4u) * 16u, b);
}

WM LeakyRelu02Acc(WM c) {
    WM o;
    o.r0 = lrelu02(c.r0); o.r1 = lrelu02(c.r1); o.r2 = lrelu02(c.r2); o.r3 = lrelu02(c.r3);
    o.r4 = lrelu02(c.r4); o.r5 = lrelu02(c.r5); o.r6 = lrelu02(c.r6); o.r7 = lrelu02(c.r7);
    return o;
}

uint ScrFp16(uint origOff) { return 58397248u + (origOff << 1u); }
)HLSL";

static std::string gen154() {
    std::ostringstream os;
    os << "// 2-Wave 32-Wide Scalar-SMEM + 0-Bank-Conflict LDS Horizontal-Reuse dot2add RDNA 2 shader for mlfi_4k_pass154\n";
    os << kRdna2ConvHeader << "\ngroupshared uint sTile[8][34];\n\n[WaveSize(32)]\n[numthreads(32, 1, 2)]\n";
    os << "void mlfi_4k_pass154(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x, gy = _gid.y, gz = _gid.z, lane = _gtid.x & 31u, z = WaveReadLaneFirst(_gtid.z);\n";
    os << "    uint oc = (gz << 1u) + z;\n";
    os << "    WM16 c = LoadBiasAcc16(10372992u + (oc << 6u));\n";
    os << "    uint xBase = gx * 1536u;\n";
    os << "    uint wBase = 10354560u + oc * 9216u;\n";
    os << "    uint pIdx = (z << 5u) + lane;\n";
    os << "    [loop] for (uint dy = 0u; dy < 3u; ++dy) {\n";
    os << "        uint row = 46176u * (gy + dy) + xBase;\n";
    os << "        uint wRow = wBase + dy * 1536u;\n";
    os << "        [loop] for (uint ic = 0u; ic < 2u; ++ic) {\n";
    os << "            if (pIdx < 34u) {\n";
    os << "                uint sOff = row + ic * 32u + pIdx * 48u;\n";
    os << "                uint4 u0 = ScratchBuffer.Load4(sOff);\n";
    os << "                uint4 u1 = ScratchBuffer.Load4(sOff + 16u);\n";
    os << "                sTile[0][pIdx] = u0.x; sTile[1][pIdx] = u0.y; sTile[2][pIdx] = u0.z; sTile[3][pIdx] = u0.w;\n";
    os << "                sTile[4][pIdx] = u1.x; sTile[5][pIdx] = u1.y; sTile[6][pIdx] = u1.z; sTile[7][pIdx] = u1.w;\n";
    os << "            }\n";
    os << "            GroupMemoryBarrierWithGroupSync();\n";
    os << "            uint wIc = wRow + ic * 4608u;\n";
    os << "            [loop] for (uint dx = 0u; dx < 3u; ++dx) {\n";
    os << "                uint p = lane + dx;\n";
    os << "                TileB b;\n";
    os << "                b.lo.v0 = U2H2(sTile[0][p]); b.lo.v1 = U2H2(sTile[1][p]);\n";
    os << "                b.lo.v2 = U2H2(sTile[2][p]); b.lo.v3 = U2H2(sTile[3][p]);\n";
    os << "                b.hi.v0 = U2H2(sTile[4][p]); b.hi.v1 = U2H2(sTile[5][p]);\n";
    os << "                b.hi.v2 = U2H2(sTile[6][p]); b.hi.v3 = U2H2(sTile[7][p]);\n";
    os << "                Gemm16Scalar(wIc + dx * 512u, b, c);\n";
    os << "            }\n";
    os << "            GroupMemoryBarrierWithGroupSync();\n";
    os << "        }\n";
    os << "    }\n";
    os << "    uint4 tsz = tensorSizes[73u];\n";
    os << "    uint px = (gx << 5u) | lane;\n";
    os << "    bool oob = (px >= tsz.x) || (gy >= tsz.y);\n";
    os << "    uint outRow = 25027392u + 30784u * (gy + 1u) + ((gx << 10u) | 32u) + oc * 16684928u;\n";
    os << "    StoreScratch16(outRow, lane, MaskZeroAcc16(ReluAcc16(c), oob));\n";
    os << "}\n";
    return os.str();
}

static std::string gen156() {
    std::ostringstream os;
    os << "// 32-Wide Scalar-SMEM Weight + dot2add Multi-Wave-OC RDNA 2 shader for mlfi_4k_pass156\n";
    os << kRdna2ConvHeader << "\n[WaveSize(32)]\n[numthreads(32, 1, 3)]\n";
    os << "void mlfi_4k_pass156(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x, gy = _gid.y, gz = _gid.z, lane = _gtid.x & 31u;\n";
    os << "    uint oc = gz * 3u + WaveReadLaneFirst(_gtid.z);\n";
    os << "    WM16 c = LoadBiasAcc16(10385408u + oc * 64u);\n";
    os << "    uint y0 = (gy << 1u) | 1u;\n";
    os << "    uint x0 = (gx << 11u) | 32u;\n";
    os << "    uint wBase = 10373120u + oc * 4096u;\n";
    os << "    [loop] for (uint dy = 0u; dy < 2u; ++dy) {\n";
    os << "        uint r = 30784u * (y0 + dy) + x0;\n";
    os << "        uint wDy = wBase + dy * 1024u;\n";
    os << "        [loop] for (uint dx = 0u; dx < 2u; ++dx) {\n";
    os << "            [loop] for (uint ic = 0u; ic < 2u; ++ic) {\n";
    os << "                uint sOff = r + (ic == 0u ? 25027392u : 41712320u) + dx * 32u;\n";
    os << "                uint wOff = wDy + ic * 2048u + dx * 512u;\n";
    os << "                TileB b = LoadScratchTileB_s(sOff, 64u, lane);\n";
    os << "                Gemm16Scalar(wOff, b, c);\n";
    os << "            }\n";
    os << "        }\n";
    os << "    }\n";
    os << "    uint4 tsz = tensorSizes[74u];\n";
    os << "    uint px = (gx << 5u) | lane;\n";
    os << "    bool oob = (px >= tsz.x) || (gy >= tsz.y);\n";
    os << "    uint outRow = 7712u * (gy + 1u) + ((gx << 9u) | 16u) + oc * 2097664u;\n";
    os << "    StoreScratch16(ScrFp16(outRow), lane, MaskZeroAcc16(c, oob));\n";
    os << "}\n";
    return os.str();
}

static std::string gen166() {
    std::ostringstream os;
    os << "// 32-Wide Scalar-SMEM Weight + dot2add Multi-Wave-OC RDNA 2 shader for mlfi_4k_pass166\n";
    os << kRdna2ConvHeader << "\n[WaveSize(32)]\n[numthreads(32, 1, 4)]\n";
    os << "void mlfi_4k_pass166(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x, gy = _gid.y, gz = _gid.z, lane = _gtid.x & 31u;\n";
    os << "    uint oc = (gz << 2u) + WaveReadLaneFirst(_gtid.z);\n";
    os << "    WM16 c = LoadBiasAcc16(10447104u + oc * 64u);\n";
    os << "    uint y0 = (gy << 1u) | 1u;\n";
    os << "    uint x0 = (gx << 10u) | 16u;\n";
    os << "    uint wBase = " << initFp16Off(10434816u) << "u + oc * 6144u;\n";
    os << "    [loop] for (uint dy = 0u; dy < 2u; ++dy) {\n";
    os << "        uint r = 7712u * (y0 + dy) + x0;\n";
    os << "        uint wDy = wBase + dy * 1024u;\n";
    os << "        [loop] for (uint dx = 0u; dx < 2u; ++dx) {\n";
    os << "            [loop] for (uint ic = 0u; ic < 3u; ++ic) {\n";
    os << "                uint sOff = r + ic * 2097664u + dx * 16u;\n";
    os << "                uint wStep = wDy + ic * 2048u + dx * 512u;\n";
    os << "                TileB b = LoadScratchTileB_s(ScrFp16(sOff), 64u, lane);\n";
    os << "                Gemm16Scalar(wStep, b, c);\n";
    os << "            }\n";
    os << "        }\n";
    os << "    }\n";
    os << "    uint4 tsz = tensorSizes[79u];\n";
    os << "    uint px = (gx << 5u) | lane;\n";
    os << "    bool oob = (px >= tsz.x) || (gy >= tsz.y);\n";
    os << "    uint outRow = 6292992u + 4128u * (gy + 1u) + ((gx << 9u) | 16u) + oc * 565536u;\n";
    os << "    StoreScratch16(ScrFp16(outRow), lane, MaskZeroAcc16(c, oob));\n";
    os << "}\n";
    return os.str();
}

struct PlanarConv3x3 {
    int passId, cbIdx, nOc, nIc;
    uint32_t W0, Bias0, inBase, outBase, planeStride, rowStride;
};
static const std::vector<PlanarConv3x3> kPlanar3x3 = {
    {59, 27, 4, 4, 5922048u, 5995776u,  9611568u, 5032080u,  307840u, 4160u},
    {88, 42, 3, 3, 8512128u, 8553600u, 18557488u, 7355696u, 1205376u, 8256u},
};

static std::string genPlanar3x3(const PlanarConv3x3& p) {
    std::ostringstream os;
    uint32_t wOcStride = (uint32_t)p.nIc * 4608u;
    os << "// 32-Wide Scalar-SMEM Weight + dot2add Multi-Wave-OC(" << p.nOc << ") RDNA 2 3x3 Conv for mlfi_4k_pass" << p.passId << "\n";
    os << kRdna2ConvHeader << "\n[WaveSize(32)]\n[numthreads(32, 1, " << p.nOc << ")]\n";
    os << "void mlfi_4k_pass" << p.passId << "(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x, gy = _gid.y, gz = _gid.z, lane = _gtid.x & 31u;\n";
    os << "    uint oc = gz * " << p.nOc << "u + WaveReadLaneFirst(_gtid.z);\n";
    os << "    WM16 c = LoadBiasAcc16(" << p.Bias0 << "u + oc * 64u);\n";
    os << "    uint row0 = " << p.rowStride << "u * gy + (gx << 10u);\n";
    os << "    uint wBase = " << p.W0 << "u + oc * " << wOcStride << "u;\n";
    os << "    [loop] for (uint dy = 0u; dy < 3u; ++dy) {\n";
    os << "        uint row = row0 + dy * " << p.rowStride << "u + " << p.inBase << "u;\n";
    os << "        uint wDy = wBase + dy * 1536u;\n";
    os << "        [loop] for (uint ic = 0u; ic < " << p.nIc << "u; ++ic) {\n";
    os << "            uint sIc = row + ic * " << p.planeStride << "u;\n";
    os << "            uint wIc = wDy + ic * 4608u;\n";
    os << "            [loop] for (uint dx = 0u; dx < 3u; ++dx) {\n";
    os << "                TileB b = LoadScratchTileB(sIc + dx * 32u, lane);\n";
    os << "                Gemm16Scalar(wIc + dx * 512u, b, c);\n";
    os << "            }\n";
    os << "        }\n";
    os << "    }\n";
    os << "    uint4 tsz = tensorSizes[" << p.cbIdx << "u];\n";
    os << "    uint px = (gx << 5u) | lane;\n";
    os << "    bool oob = (px >= tsz.x) || (gy >= tsz.y);\n";
    os << "    uint outRow = " << p.outBase << "u + row0 + " << p.rowStride << "u + 32u + oc * " << p.planeStride << "u;\n";
    os << "    StoreScratch16(outRow, lane, MaskZeroAcc16(LeakyRelu02Acc16(c), oob));\n";
    os << "}\n";
    return os.str();
}

struct Stride2Conv2x2 {
    int passId, cbIdx, nOc;
    uint32_t W0, Bias0, inBase, inRowStride, outBase, outPlaneStride, outRowStride;
};
static const std::vector<Stride2Conv2x2> kStride2 = {
    { 57, 26, 4, 5905408u,  5921792u, 6082576u, 16512u,  9611568u,  307840u, 4160u},
    { 86, 41, 3, 8499584u,  8511872u, 9611568u, 30848u, 18557488u, 1205376u, 8256u},
    {119, 58, 3, 9991552u, 10003840u, 8561072u, 16512u,  6150320u,  307840u, 4160u},
};

static std::string genStride2(const Stride2Conv2x2& p) {
    std::ostringstream os;
    os << "// 32-Wide Scalar-SMEM Weight + dot2add Multi-Wave-OC(" << p.nOc << ") RDNA 2 Stride-2 2x2 Conv for mlfi_4k_pass" << p.passId << "\n";
    os << kRdna2ConvHeader << "\n[WaveSize(32)]\n[numthreads(32, 1, " << p.nOc << ")]\n";
    os << "void mlfi_4k_pass" << p.passId << "(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x, gy = _gid.y, gz = _gid.z, lane = _gtid.x & 31u;\n";
    os << "    uint oc = gz * " << p.nOc << "u + WaveReadLaneFirst(_gtid.z);\n";
    os << "    WM16 c = LoadBiasAcc16(" << p.Bias0 << "u + oc * 64u);\n";
    os << "    uint y0 = (gy << 1u) | 1u;\n";
    os << "    uint x0 = (gx << 12u) | 64u;\n";
    os << "    uint wBase = " << p.W0 << "u + oc * 4096u;\n";
    os << "    [loop] for (uint dy = 0u; dy < 2u; ++dy) {\n";
    os << "        uint r = " << p.inRowStride << "u * (y0 + dy) + x0 + " << p.inBase << "u;\n";
    os << "        uint wDy = wBase + dy * 1024u;\n";
    os << "        [loop] for (uint dx = 0u; dx < 2u; ++dx) {\n";
    os << "            [loop] for (uint ic = 0u; ic < 2u; ++ic) {\n";
    os << "                uint sOff = r + dx * 64u + ic * 32u;\n";
    os << "                uint wOff = wDy + ic * 2048u + dx * 512u;\n";
    os << "                TileB b = LoadScratchTileB_s(sOff, 128u, lane);\n";
    os << "                Gemm16Scalar(wOff, b, c);\n";
    os << "            }\n";
    os << "        }\n";
    os << "    }\n";
    os << "    uint4 tsz = tensorSizes[" << p.cbIdx << "u];\n";
    os << "    uint px = (gx << 5u) | lane;\n";
    os << "    bool oob = (px >= tsz.x) || (gy >= tsz.y);\n";
    os << "    uint outRow = " << p.outBase << "u + " << p.outRowStride << "u * (gy + 1u) + ((gx << 10u) | 32u) + oc * " << p.outPlaneStride << "u;\n";
    os << "    StoreScratch16(outRow, lane, MaskZeroAcc16(LeakyRelu02Acc16(c), oob));\n";
    os << "}\n";
    return os.str();
}

static std::string gen186() {
    std::ostringstream os;
    os << "// 32-Wide Scalar-SMEM 4-Wave Parallel Subpixel + dot2add RDNA 2 2x2 Upsample for mlfi_4k_pass186\n";
    os << kRdna2ConvHeader << "\n[WaveSize(32)]\n[numthreads(32, 1, 4)]\n";
    os << "void mlfi_4k_pass186(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x;\n";
    os << "    if ((gx & 1u) != 0u) return;\n";
    os << "    uint gy = _gid.y, gz = _gid.z, lane = _gtid.x & 31u, sub = WaveReadLaneFirst(_gtid.z);\n";
    os << "    uint inOff = 7712u * (gy + 1u) + ((gx << 8u) | 16u) + 6292992u;\n";
    os << "    WM16 a = LoadBiasAcc16(10647680u + (gz << 6u));\n";
    os << "    uint wSub = (sub == 0u) ? 0u : ((sub == 1u) ? 1024u : ((sub == 2u) ? 512u : 1536u));\n";
    os << "    uint wBase = " << initFp16Off(10641536u) << "u + gz * 6144u + wSub;\n";
    os << "    [loop] for (uint ic = 0u; ic < 3u; ++ic) {\n";
    os << "        Gemm16Scalar(wBase + ic * 2048u, LoadScratchTileB(ScrFp16(inOff + ic * 2097664u), lane), a);\n";
    os << "    }\n";
    os << "    uint4 tsz = tensorSizes[89u];\n";
    os << "    bool inGrid = (lane < 16u) || (((gx + 1u) << 5u) < tsz.x);\n";
    os << "    if (inGrid) {\n";
    os << "        uint px = ((gx << 5u) + (lane << 1u)) | (sub >> 1u);\n";
    os << "        uint py = (gy << 1u) + (sub & 1u);\n";
    os << "        bool oob = (px >= tsz.x) || (py >= tsz.y);\n";
    os << "        uint outOff = 12585984u + gz * 16684928u + 30784u * (py + 1u) + ((gx << 10u) | 32u) + ((sub >> 1u) * 32u);\n";
    os << "        StoreScratch16_s(outOff, 64u, lane, MaskZeroAcc16(a, oob));\n";
    os << "    }\n";
    os << "}\n";
    return os.str();
}

static void emitSplitKStore16(std::ostringstream& os, const char* ind, const std::string& baseExpr) {
    os << ind << "uint base = " << baseExpr << ";\n";
    os << ind << "g_splitK[base +   0u] = c.r0;  g_splitK[base +  32u] = c.r1;  g_splitK[base +  64u] = c.r2;  g_splitK[base +  96u] = c.r3;\n";
    os << ind << "g_splitK[base + 128u] = c.r4;  g_splitK[base + 160u] = c.r5;  g_splitK[base + 192u] = c.r6;  g_splitK[base + 224u] = c.r7;\n";
    os << ind << "g_splitK[base + 256u] = c.r8;  g_splitK[base + 288u] = c.r9;  g_splitK[base + 320u] = c.r10; g_splitK[base + 352u] = c.r11;\n";
    os << ind << "g_splitK[base + 384u] = c.r12; g_splitK[base + 416u] = c.r13; g_splitK[base + 448u] = c.r14; g_splitK[base + 480u] = c.r15;\n";
}

static void emitSplitKAdd16(std::ostringstream& os, const char* ind, const std::string& baseExpr) {
    os << ind << "uint base = " << baseExpr << ";\n";
    os << ind << "c.r0  += g_splitK[base +   0u]; c.r1  += g_splitK[base +  32u]; c.r2  += g_splitK[base +  64u]; c.r3  += g_splitK[base +  96u];\n";
    os << ind << "c.r4  += g_splitK[base + 128u]; c.r5  += g_splitK[base + 160u]; c.r6  += g_splitK[base + 192u]; c.r7  += g_splitK[base + 224u];\n";
    os << ind << "c.r8  += g_splitK[base + 256u]; c.r9  += g_splitK[base + 288u]; c.r10 += g_splitK[base + 320u]; c.r11 += g_splitK[base + 352u];\n";
    os << ind << "c.r12 += g_splitK[base + 384u]; c.r13 += g_splitK[base + 416u]; c.r14 += g_splitK[base + 448u]; c.r15 += g_splitK[base + 480u];\n";
}

struct Upsample2x2 {
    int passId, cbIdx, nIc;
    uint32_t W0, Bias0, inBase, inRowStride, inPlaneStride, outBase, outRowStride, outPlaneStride;
};
static const std::vector<Upsample2x2> kUpsample2x2 = {
    { 50, 22, 12, 5745152u, 5892608u, 5032080u, 1088u,  21760u,  5293200u, 2112u,   80256u},
    { 79, 37,  8, 8425472u, 8491008u, 5674128u, 2112u,  80256u,  6316176u, 4160u,  307840u},
    {108, 52,  6, 9921280u, 9958144u, 9202736u, 4160u, 307840u, 11049776u, 8256u, 1205376u},
};

static std::string genUpsample2x2(const Upsample2x2& p) {
    std::ostringstream os;
    uint32_t wOcStride = (uint32_t)p.nIc * 2048u;
    os << "// 32-Wide Scalar-SMEM 4-Wave Parallel Subpixel + dot2add RDNA 2 2x2 Upsample for mlfi_4k_pass" << p.passId << "\n";
    os << kRdna2ConvHeader << "\n[WaveSize(32)]\n[numthreads(32, 1, 4)]\n";
    os << "void mlfi_4k_pass" << p.passId << "(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x;\n";
    os << "    if ((gx & 1u) != 0u) return;\n";
    os << "    uint gy = _gid.y, gz = _gid.z, lane = _gtid.x & 31u, sub = WaveReadLaneFirst(_gtid.z);\n";
    os << "    WM16 a = LoadBiasAcc16(" << p.Bias0 << "u + (gz << 6u));\n";
    os << "    uint wSub = (sub == 0u) ? 0u : ((sub == 1u) ? 1024u : ((sub == 2u) ? 512u : 1536u));\n";
    os << "    uint wBase = " << p.W0 << "u + gz * " << wOcStride << "u + wSub;\n";
    os << "    uint inBase = " << p.inBase << "u + " << p.inRowStride << "u * (gy + 1u) + ((gx << 9u) | 32u);\n";
    os << "    [loop] for (uint ic = 0u; ic < " << p.nIc << "u; ++ic) {\n";
    os << "        TileB b = LoadScratchTileB(inBase + ic * " << p.inPlaneStride << "u, lane);\n";
    os << "        Gemm16Scalar(wBase + ic * 2048u, b, a);\n";
    os << "    }\n";
    os << "    a = LeakyRelu02Acc16(a);\n";
    os << "    uint4 tsz = tensorSizes[" << p.cbIdx << "u];\n";
    os << "    bool inGrid = (lane < 16u) || (((gx + 1u) << 5u) < tsz.x);\n";
    os << "    if (inGrid) {\n";
    os << "        uint px = ((gx << 5u) + (lane << 1u)) | (sub >> 1u);\n";
    os << "        uint py = (gy << 1u) + (sub & 1u);\n";
    os << "        bool oob = (px >= tsz.x) || (py >= tsz.y);\n";
    os << "        uint outOff = " << p.outBase << "u + " << p.outPlaneStride << "u * gz + " << p.outRowStride << "u * (py + 1u) + ((gx << 10u) | 32u) + ((sub >> 1u) * 32u);\n";
    os << "        StoreScratch16_s(outOff, 64u, lane, MaskZeroAcc16(a, oob));\n";
    os << "    }\n";
    os << "}\n";
    return os.str();
}

struct ResBlock48 { int passId, cbIdx; uint32_t W0, Bias0, inBase, outBase; };
static const std::vector<ResBlock48> kRes48 = {
    {121, 59, 10004096u, 10045568u, 6150320u, 7073840u},
    {124, 60, 10045824u, 10087296u, 7073840u, 6150320u},
    {127, 61, 10087552u, 10129024u, 6150320u, 7073840u},
    {130, 62, 10129280u, 10170752u, 7073840u, 6150320u},
    {133, 63, 10171008u, 10212480u, 6150320u, 7073840u},
    {136, 64, 10212736u, 10254208u, 7073840u, 6150320u},
    {139, 65, 10254464u, 10295936u, 6150320u, 7073840u},
    {142, 66, 10296192u, 10337664u, 7073840u, 6150320u},
};

static std::string genRes48(const ResBlock48& p) {
    std::ostringstream os;
    os << "// 32-Wide Scalar-SMEM Weight + dot2add Split-K=3 RDNA 2 48->48 3x3 ResBlock for mlfi_4k_pass" << p.passId << "\n";
    os << kRdna2ConvHeader << "\ngroupshared float g_splitK[1024];\n\n[WaveSize(32)]\n[numthreads(32, 1, 3)]\n";
    os << "void mlfi_4k_pass" << p.passId << "(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x, gy = _gid.y, gz = _gid.z, lane = _gtid.x & 31u, kz = WaveReadLaneFirst(_gtid.z);\n";
    os << "    WM16 c = ZeroAcc16();\n";
    os << "    uint sIc = 4160u * gy + (gx << 10u) + " << p.inBase << "u + kz * 307840u;\n";
    os << "    uint wIc = " << p.W0 << "u + gz * 13824u + kz * 4608u;\n";
    os << "    [loop] for (uint dy = 0u; dy < 3u; ++dy) {\n";
    os << "        uint sRow = sIc + dy * 4160u;\n";
    os << "        uint wRow = wIc + dy * 1536u;\n";
    os << "        [loop] for (uint dx = 0u; dx < 3u; ++dx) {\n";
    os << "            TileB b = LoadScratchTileB(sRow + dx * 32u, lane);\n";
    os << "            Gemm16Scalar(wRow + dx * 512u, b, c);\n";
    os << "        }\n";
    os << "    }\n";
    os << "    if (kz > 0u) {\n";
    emitSplitKStore16(os, "        ", "(kz - 1u) * 512u + lane");
    os << "    }\n";
    os << "    GroupMemoryBarrierWithGroupSync();\n";
    os << "    if (kz == 0u) {\n";
    os << "        [unroll] for (uint s = 0u; s < 2u; ++s) {\n";
    emitSplitKAdd16(os, "            ", "s * 512u + lane");
    os << "        }\n";
    os << "        WM16 bias = LoadBiasAcc16(" << p.Bias0 << "u + (gz << 6u));\n";
    os << "        uint centerRel = 307840u * gz + 4160u * (gy + 1u) + ((gx << 10u) | 32u);\n";
    os << "        c = LeakyRelu02Acc16(AddAcc16(AddAcc16(c, bias), LoadScratchAcc16(centerRel + " << p.inBase << "u, lane)));\n";
    os << "        uint4 tsz = tensorSizes[" << p.cbIdx << "u];\n";
    os << "        uint px = (gx << 5u) | lane;\n";
    os << "        bool oob = (px >= tsz.x) || (gy >= tsz.y);\n";
    os << "        StoreScratch16(centerRel + " << p.outBase << "u, lane, MaskZeroAcc16(c, oob));\n";
    os << "    }\n";
    os << "}\n";
    return os.str();
}

struct Conv32 { int passId, cbIdx; uint32_t W0, Bias0, inBase, outBase; bool interleaved; };
static const std::vector<Conv32> kConv32 = {
    {  4,  3,    4224u,   22656u, 5032080u, 7442832u, false},
    {  6,  4,   22784u,   41216u, 7442832u, 5032080u, false},
    { 12,  7,   49792u,   68224u, 5032080u, 7442832u, false},
    { 14,  8,   68352u,   86784u, 7442832u, 5032080u, false},
    {117, 57, 9972992u, 9991424u, 6150320u, 8561072u, true },
};

static std::string genConv32(const Conv32& p) {
    std::ostringstream os;
    os << "// 32-Wide Scalar-SMEM Weight + dot2add 4-Wave (2-OC x Split-K=2) RDNA 2 32->32 3x3 Conv for mlfi_4k_pass" << p.passId << "\n";
    os << kRdna2ConvHeader << "\ngroupshared float g_splitK[1024];\n\n[WaveSize(32)]\n[numthreads(32, 1, 4)]\n";
    os << "void mlfi_4k_pass" << p.passId << "(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x, gy = _gid.y, gz = _gid.z, lane = _gtid.x & 31u, z = WaveReadLaneFirst(_gtid.z);\n";
    os << "    uint ocRel = z & 1u, kz = z >> 1u;\n";
    os << "    uint oc = (gz << 1u) + ocRel;\n";
    os << "    WM16 c = ZeroAcc16();\n";
    if (!p.interleaved) {
        os << "    uint sIc = 8256u * gy + (gx << 10u) + " << p.inBase << "u + kz * 1205376u;\n";
        os << "    uint wIc = " << p.W0 << "u + oc * 9216u + kz * 4608u;\n";
        os << "    [loop] for (uint dy = 0u; dy < 3u; ++dy) {\n";
        os << "        uint sRow = sIc + dy * 8256u;\n";
        os << "        uint wRow = wIc + dy * 1536u;\n";
        os << "        [loop] for (uint dx = 0u; dx < 3u; ++dx) {\n";
        os << "            TileB b = LoadScratchTileB(sRow + dx * 32u, lane);\n";
        os << "            Gemm16Scalar(wRow + dx * 512u, b, c);\n";
        os << "        }\n";
        os << "    }\n";
    } else {
        os << "    uint sIc = 16512u * gy + (gx << 11u) + " << p.inBase << "u + (kz << 5u);\n";
        os << "    uint wIc = " << p.W0 << "u + oc * 9216u + kz * 4608u;\n";
        os << "    [loop] for (uint dy = 0u; dy < 3u; ++dy) {\n";
        os << "        uint sRow = sIc + dy * 16512u;\n";
        os << "        uint wRow = wIc + dy * 1536u;\n";
        os << "        [loop] for (uint dx = 0u; dx < 3u; ++dx) {\n";
        os << "            TileB b = LoadScratchTileB_s(sRow + dx * 64u, 64u, lane);\n";
        os << "            Gemm16Scalar(wRow + dx * 512u, b, c);\n";
        os << "        }\n";
        os << "    }\n";
    }
    os << "    if (kz == 1u) {\n";
    emitSplitKStore16(os, "        ", "ocRel * 512u + lane");
    os << "    }\n";
    os << "    GroupMemoryBarrierWithGroupSync();\n";
    os << "    if (kz == 0u) {\n";
    emitSplitKAdd16(os, "        ", "ocRel * 512u + lane");
    os << "        WM16 bias = LoadBiasAcc16(" << p.Bias0 << "u + (oc << 6u));\n";
    os << "        c = LeakyRelu02Acc16(AddAcc16(c, bias));\n";
    os << "        uint4 tsz = tensorSizes[" << p.cbIdx << "u];\n";
    os << "        uint px = (gx << 5u) | lane;\n";
    os << "        bool oob = (px >= tsz.x) || (gy >= tsz.y);\n";
    if (!p.interleaved) {
        os << "        uint outRow = " << p.outBase << "u + 1205376u * oc + 8256u * (gy + 1u) + ((gx << 10u) | 32u);\n";
        os << "        StoreScratch16(outRow, lane, MaskZeroAcc16(c, oob));\n";
    } else {
        os << "        uint outRow = " << p.outBase << "u + 16512u * (gy + 1u) + ((gx << 11u) | 64u) + (oc << 5u);\n";
        os << "        StoreScratch16_s(outRow, 64u, lane, MaskZeroAcc16(c, oob));\n";
    }
    os << "    }\n";
    os << "}\n";
    return os.str();
}

static std::string gen22() {
    std::ostringstream os;
    os << "// 32-Wide Scalar-SMEM Weight + dot2add Split-K=6 Paired-GX RDNA 2 96->96 3x3 Conv for mlfi_4k_pass22\n";
    os << kRdna2ConvHeader << "\ngroupshared float g_splitK[2560];\n\n[WaveSize(32)]\n[numthreads(32, 1, 6)]\n";
    os << "void mlfi_4k_pass22(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x;\n";
    os << "    if ((gx & 1u) != 0u) return;\n";
    os << "    uint gy = _gid.y, gz = _gid.z, lane = _gtid.x & 31u, kz = WaveReadLaneFirst(_gtid.z);\n";
    os << "    WM16 c = ZeroAcc16();\n";
    os << "    uint sIc = 2112u * gy + (gx << 9u) + 5378400u + kz * 80256u;\n";
    os << "    uint wIc = 116096u + gz * 27648u + kz * 4608u;\n";
    os << "    [loop] for (uint dy = 0u; dy < 3u; ++dy) {\n";
    os << "        uint sRow = sIc + dy * 2112u;\n";
    os << "        uint wRow = wIc + dy * 1536u;\n";
    os << "        [loop] for (uint dx = 0u; dx < 3u; ++dx) {\n";
    os << "            TileB b = LoadScratchTileB(sRow + dx * 32u, lane);\n";
    os << "            Gemm16Scalar(wRow + dx * 512u, b, c);\n";
    os << "        }\n";
    os << "    }\n";
    os << "    if (kz > 0u) {\n";
    emitSplitKStore16(os, "        ", "(kz - 1u) * 512u + lane");
    os << "    }\n";
    os << "    GroupMemoryBarrierWithGroupSync();\n";
    os << "    if (kz == 0u) {\n";
    os << "        [unroll] for (uint s = 0u; s < 5u; ++s) {\n";
    emitSplitKAdd16(os, "            ", "s * 512u + lane");
    os << "        }\n";
    os << "        WM16 bias = LoadBiasAcc16(281984u + (gz << 6u));\n";
    os << "        c = LeakyRelu02Acc16(AddAcc16(c, bias));\n";
    os << "        uint4 tsz = tensorSizes[12u];\n";
    os << "        bool inGrid = (lane < 16u) || (((gx + 1u) << 4u) < tsz.x);\n";
    os << "        if (inGrid) {\n";
    os << "            uint px = (gx << 4u) + lane;\n";
    os << "            bool oob = (px >= tsz.x) || (gy >= tsz.y);\n";
    os << "            uint outRow = 5859936u + 80256u * gz + 2112u * (gy + 1u) + ((gx << 9u) | 32u);\n";
    os << "            StoreScratch16(outRow, lane, MaskZeroAcc16(c, oob));\n";
    os << "        }\n";
    os << "    }\n";
    os << "}\n";
    return os.str();
}

static std::string gen24() {
    std::ostringstream os;
    os << "// 32-Wide Scalar-SMEM Weight + dot2add Split-K=3 Paired-GX Stride-2 2x2 Conv (96->192) RDNA 2 for mlfi_4k_pass24\n";
    os << kRdna2ConvHeader << "\ngroupshared float g_splitK[1024];\n\n[WaveSize(32)]\n[numthreads(32, 1, 3)]\n";
    os << "void mlfi_4k_pass24(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x;\n";
    os << "    if ((gx & 1u) != 0u) return;\n";
    os << "    uint gy = _gid.y, gz = _gid.z, lane = _gtid.x & 31u, kz = WaveReadLaneFirst(_gtid.z);\n";
    os << "    WM16 c = ZeroAcc16();\n";
    os << "    uint y0 = (gy << 1u) | 1u, y1 = y0 + 1u, x0 = (gx << 10u) | 32u;\n";
    os << "    uint r0 = 2112u * y0 + x0 + 5859936u, r1 = 2112u * y1 + x0 + 5859936u;\n";
    os << "    uint wBase = 282368u + gz * 12288u;\n";
    os << "    uint ic0 = kz << 1u;\n";
    os << "    [loop] for (uint k = 0u; k < 2u; ++k) {\n";
    os << "        uint ic = ic0 + k;\n";
    os << "        uint pOff = ic * 80256u;\n";
    os << "        uint wIc = wBase + ic * 2048u;\n";
    os << "        Gemm16Scalar(wIc +    0u, LoadScratchTileB_s(r0 + pOff +  0u, 64u, lane), c);\n";
    os << "        Gemm16Scalar(wIc +  512u, LoadScratchTileB_s(r0 + pOff + 32u, 64u, lane), c);\n";
    os << "        Gemm16Scalar(wIc + 1024u, LoadScratchTileB_s(r1 + pOff +  0u, 64u, lane), c);\n";
    os << "        Gemm16Scalar(wIc + 1536u, LoadScratchTileB_s(r1 + pOff + 32u, 64u, lane), c);\n";
    os << "    }\n";
    os << "    if (kz > 0u) {\n";
    emitSplitKStore16(os, "        ", "(kz - 1u) * 512u + lane");
    os << "    }\n";
    os << "    GroupMemoryBarrierWithGroupSync();\n";
    os << "    if (kz == 0u) {\n";
    os << "        [unroll] for (uint s = 0u; s < 2u; ++s) {\n";
    emitSplitKAdd16(os, "            ", "s * 512u + lane");
    os << "        }\n";
    os << "        WM16 bias = LoadBiasAcc16(429824u + (gz << 6u));\n";
    os << "        c = LeakyRelu02Acc16(AddAcc16(c, bias));\n";
    os << "        uint4 tsz = tensorSizes[13u];\n";
    os << "        bool inGrid = (lane < 16u) || (((gx + 1u) << 4u) < tsz.x);\n";
    os << "        if (inGrid) {\n";
    os << "            uint px = (gx << 4u) + lane;\n";
    os << "            bool oob = (px >= tsz.x) || (gy >= tsz.y);\n";
    os << "            uint outRow = 5032080u + 21760u * gz + 1088u * (gy + 1u) + ((gx << 9u) | 32u);\n";
    os << "            StoreScratch16(outRow, lane, MaskZeroAcc16(c, oob));\n";
    os << "        }\n";
    os << "    }\n";
    os << "}\n";
    return os.str();
}

static std::string gen115() {
    std::ostringstream os;
    os << "// 32-Wide Scalar-SMEM Weight + dot2add 4-Wave (2-OC x Split-K=2) Stride-2 2x2 Conv RDNA 2 for mlfi_4k_pass115\n";
    os << kRdna2ConvHeader << "\ngroupshared float g_splitK[1024];\n\n[WaveSize(32)]\n[numthreads(32, 1, 4)]\n";
    os << "void mlfi_4k_pass115(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x, gy = _gid.y, gz = _gid.z, lane = _gtid.x & 31u, z = WaveReadLaneFirst(_gtid.z);\n";
    os << "    uint ocRel = z & 1u, kz = z >> 1u;\n";
    os << "    uint oc = (gz << 1u) + ocRel;\n";
    os << "    WM16 c = ZeroAcc16();\n";
    os << "    uint y0 = (gy << 1u) | 1u, y1 = y0 + 1u, x0 = (gx << 12u) | 64u;\n";
    os << "    uint r0 = 30848u * y0 + x0 + 19138864u + (kz << 5u);\n";
    os << "    uint r1 = 30848u * y1 + x0 + 19138864u + (kz << 5u);\n";
    os << "    uint wIc = 9964672u + oc * 4096u + kz * 2048u;\n";
    os << "    Gemm16Scalar(wIc +    0u, LoadScratchTileB_s(r0 +  0u, 128u, lane), c);\n";
    os << "    Gemm16Scalar(wIc +  512u, LoadScratchTileB_s(r0 + 64u, 128u, lane), c);\n";
    os << "    Gemm16Scalar(wIc + 1024u, LoadScratchTileB_s(r1 +  0u, 128u, lane), c);\n";
    os << "    Gemm16Scalar(wIc + 1536u, LoadScratchTileB_s(r1 + 64u, 128u, lane), c);\n";
    os << "    if (kz == 1u) {\n";
    emitSplitKStore16(os, "        ", "ocRel * 512u + lane");
    os << "    }\n";
    os << "    GroupMemoryBarrierWithGroupSync();\n";
    os << "    if (kz == 0u) {\n";
    emitSplitKAdd16(os, "        ", "ocRel * 512u + lane");
    os << "        WM16 bias = LoadBiasAcc16(9972864u + (oc << 6u));\n";
    os << "        c = LeakyRelu02Acc16(AddAcc16(c, bias));\n";
    os << "        uint4 tsz = tensorSizes[56u];\n";
    os << "        uint px = (gx << 5u) | lane;\n";
    os << "        bool oob = (px >= tsz.x) || (gy >= tsz.y);\n";
    os << "        uint outRow = 6150320u + 16512u * (gy + 1u) + ((gx << 11u) | 64u) + (oc << 5u);\n";
    os << "        StoreScratch16_s(outRow, 64u, lane, MaskZeroAcc16(c, oob));\n";
    os << "    }\n";
    os << "}\n";
    return os.str();
}

struct ResBlock96 {
    int passId, cbIdx;
    uint32_t W0, Bias0, inBase, outBase;
};
static const std::vector<ResBlock96> kRes96 = {
    { 92, 44, 8591104u, 8756992u, 10971824u, 7355696u},
    { 94, 45, 8757376u, 8923264u,  7355696u, 9202736u},
    { 96, 46, 8923648u, 9089536u,  9202736u, 7355696u},
    { 98, 47, 9089920u, 9255808u,  7355696u, 9202736u},
    {100, 48, 9256192u, 9422080u,  9202736u, 7355696u},
    {102, 49, 9422464u, 9588352u,  7355696u, 9202736u},
    {104, 50, 9588736u, 9754624u,  9202736u, 7355696u},
    {106, 51, 9755008u, 9920896u,  7355696u, 9202736u},
};

static std::string genRes96(const ResBlock96& p) {
    std::ostringstream os;
    os << "// 32-Wide Scalar-SMEM Weight + dot2add Split-K=2 RDNA 2 96->96 3x3 ResBlock for mlfi_4k_pass" << p.passId << "\n";
    os << kRdna2ConvHeader << "\ngroupshared float g_splitK[512];\n\n[WaveSize(32)]\n[numthreads(32, 1, 2)]\n";
    os << "void mlfi_4k_pass" << p.passId << "(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x, gy = _gid.y, gz = _gid.z, lane = _gtid.x & 31u, kz = WaveReadLaneFirst(_gtid.z);\n";
    os << "    WM16 c = ZeroAcc16();\n";
    os << "    uint row0 = 4160u * gy + (gx << 10u) + " << p.inBase << "u;\n";
    os << "    uint wBase = " << p.W0 << "u + gz * 27648u;\n";
    os << "    uint icStart = kz * 3u;\n";
    os << "    [loop] for (uint k = 0u; k < 3u; ++k) {\n";
    os << "        uint ic = icStart + k;\n";
    os << "        uint sIc = row0 + ic * 307840u;\n";
    os << "        uint wIc = wBase + ic * 4608u;\n";
    os << "        [loop] for (uint dy = 0u; dy < 3u; ++dy) {\n";
    os << "            uint sRow = sIc + dy * 4160u;\n";
    os << "            uint wRow = wIc + dy * 1536u;\n";
    os << "            [loop] for (uint dx = 0u; dx < 3u; ++dx) {\n";
    os << "                TileB b = LoadScratchTileB(sRow + dx * 32u, lane);\n";
    os << "                Gemm16Scalar(wRow + dx * 512u, b, c);\n";
    os << "            }\n";
    os << "        }\n";
    os << "    }\n";
    os << "    if (kz == 1u) {\n";
    os << "        g_splitK[lane +   0u] = c.r0;  g_splitK[lane +  32u] = c.r1;  g_splitK[lane +  64u] = c.r2;  g_splitK[lane +  96u] = c.r3;\n";
    os << "        g_splitK[lane + 128u] = c.r4;  g_splitK[lane + 160u] = c.r5;  g_splitK[lane + 192u] = c.r6;  g_splitK[lane + 224u] = c.r7;\n";
    os << "        g_splitK[lane + 256u] = c.r8;  g_splitK[lane + 288u] = c.r9;  g_splitK[lane + 320u] = c.r10; g_splitK[lane + 352u] = c.r11;\n";
    os << "        g_splitK[lane + 384u] = c.r12; g_splitK[lane + 416u] = c.r13; g_splitK[lane + 448u] = c.r14; g_splitK[lane + 480u] = c.r15;\n";
    os << "    }\n";
    os << "    GroupMemoryBarrierWithGroupSync();\n";
    os << "    if (kz == 0u) {\n";
    os << "        WM16 p;\n";
    os << "        p.r0  = g_splitK[lane +   0u]; p.r1  = g_splitK[lane +  32u]; p.r2  = g_splitK[lane +  64u]; p.r3  = g_splitK[lane +  96u];\n";
    os << "        p.r4  = g_splitK[lane + 128u]; p.r5  = g_splitK[lane + 160u]; p.r6  = g_splitK[lane + 192u]; p.r7  = g_splitK[lane + 224u];\n";
    os << "        p.r8  = g_splitK[lane + 256u]; p.r9  = g_splitK[lane + 288u]; p.r10 = g_splitK[lane + 320u]; p.r11 = g_splitK[lane + 352u];\n";
    os << "        p.r12 = g_splitK[lane + 384u]; p.r13 = g_splitK[lane + 416u]; p.r14 = g_splitK[lane + 448u]; p.r15 = g_splitK[lane + 480u];\n";
    os << "        WM16 bias = LoadBiasAcc16(" << p.Bias0 << "u + (gz << 6u));\n";
    os << "        uint centerRel = 307840u * gz + 4160u * (gy + 1u) + ((gx << 10u) | 32u);\n";
    os << "        c = LeakyRelu02Acc16(AddAcc16(AddAcc16(AddAcc16(c, p), bias), LoadScratchAcc16(centerRel + " << p.inBase << "u, lane)));\n";
    os << "        uint4 tsz = tensorSizes[" << p.cbIdx << "u];\n";
    os << "        uint px = (gx << 5u) | lane;\n";
    os << "        bool oob = (px >= tsz.x) || (gy >= tsz.y);\n";
    os << "        StoreScratch16(centerRel + " << p.outBase << "u, lane, MaskZeroAcc16(c, oob));\n";
    os << "    }\n";
    os << "}\n";
    return os.str();
}

struct ResBlock128 {
    int passId, cbIdx;
    uint32_t W0, Bias0, inBase, outBase;
};
static const std::vector<ResBlock128> kRes128 = {
    {63, 29, 6062080u, 6356992u, 6263440u, 5032080u},
    {65, 30, 6357504u, 6652416u, 5032080u, 5674128u},
    {67, 31, 6652928u, 6947840u, 5674128u, 5032080u},
    {69, 32, 6948352u, 7243264u, 5032080u, 5674128u},
    {71, 33, 7243776u, 7538688u, 5674128u, 5032080u},
    {73, 34, 7539200u, 7834112u, 5032080u, 5674128u},
    {75, 35, 7834624u, 8129536u, 5674128u, 5032080u},
    {77, 36, 8130048u, 8424960u, 5032080u, 5674128u},
};

static std::string genRes128(const ResBlock128& p) {
    std::ostringstream os;
    os << "// 32-Wide Scalar-SMEM Weight + dot2add Split-K=4 RDNA 2 128->128 3x3 ResBlock for mlfi_4k_pass" << p.passId << "\n";
    os << kRdna2ConvHeader << "\ngroupshared float g_splitK[1536];\n\n[WaveSize(32)]\n[numthreads(32, 1, 4)]\n";
    os << "void mlfi_4k_pass" << p.passId << "(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x, gy = _gid.y, gz = _gid.z, lane = _gtid.x & 31u, kz = WaveReadLaneFirst(_gtid.z);\n";
    os << "    WM16 c = ZeroAcc16();\n";
    os << "    uint row0 = 2112u * gy + (gx << 10u) + " << p.inBase << "u;\n";
    os << "    uint wBase = " << p.W0 << "u + gz * 36864u;\n";
    os << "    uint icStart = kz << 1u;\n";
    os << "    [loop] for (uint k = 0u; k < 2u; ++k) {\n";
    os << "        uint ic = icStart + k;\n";
    os << "        uint sIc = row0 + ic * 80256u;\n";
    os << "        uint wIc = wBase + ic * 4608u;\n";
    os << "        [loop] for (uint dy = 0u; dy < 3u; ++dy) {\n";
    os << "            uint sRow = sIc + dy * 2112u;\n";
    os << "            uint wRow = wIc + dy * 1536u;\n";
    os << "            [loop] for (uint dx = 0u; dx < 3u; ++dx) {\n";
    os << "                TileB b = LoadScratchTileB(sRow + dx * 32u, lane);\n";
    os << "                Gemm16Scalar(wRow + dx * 512u, b, c);\n";
    os << "            }\n";
    os << "        }\n";
    os << "    }\n";
    os << "    if (kz > 0u) {\n";
    os << "        uint base = (kz - 1u) * 512u + lane;\n";
    os << "        g_splitK[base +   0u] = c.r0;  g_splitK[base +  32u] = c.r1;  g_splitK[base +  64u] = c.r2;  g_splitK[base +  96u] = c.r3;\n";
    os << "        g_splitK[base + 128u] = c.r4;  g_splitK[base + 160u] = c.r5;  g_splitK[base + 192u] = c.r6;  g_splitK[base + 224u] = c.r7;\n";
    os << "        g_splitK[base + 256u] = c.r8;  g_splitK[base + 288u] = c.r9;  g_splitK[base + 320u] = c.r10; g_splitK[base + 352u] = c.r11;\n";
    os << "        g_splitK[base + 384u] = c.r12; g_splitK[base + 416u] = c.r13; g_splitK[base + 448u] = c.r14; g_splitK[base + 480u] = c.r15;\n";
    os << "    }\n";
    os << "    GroupMemoryBarrierWithGroupSync();\n";
    os << "    if (kz == 0u) {\n";
    os << "        [unroll] for (uint s = 0u; s < 3u; ++s) {\n";
    os << "            uint base = s * 512u + lane;\n";
    os << "            c.r0  += g_splitK[base +   0u]; c.r1  += g_splitK[base +  32u]; c.r2  += g_splitK[base +  64u]; c.r3  += g_splitK[base +  96u];\n";
    os << "            c.r4  += g_splitK[base + 128u]; c.r5  += g_splitK[base + 160u]; c.r6  += g_splitK[base + 192u]; c.r7  += g_splitK[base + 224u];\n";
    os << "            c.r8  += g_splitK[base + 256u]; c.r9  += g_splitK[base + 288u]; c.r10 += g_splitK[base + 320u]; c.r11 += g_splitK[base + 352u];\n";
    os << "            c.r12 += g_splitK[base + 384u]; c.r13 += g_splitK[base + 416u]; c.r14 += g_splitK[base + 448u]; c.r15 += g_splitK[base + 480u];\n";
    os << "        }\n";
    os << "        WM16 bias = LoadBiasAcc16(" << p.Bias0 << "u + (gz << 6u));\n";
    os << "        uint centerRel = 80256u * gz + 2112u * (gy + 1u) + ((gx << 10u) | 32u);\n";
    os << "        c = LeakyRelu02Acc16(AddAcc16(AddAcc16(c, bias), LoadScratchAcc16(centerRel + " << p.inBase << "u, lane)));\n";
    os << "        uint4 tsz = tensorSizes[" << p.cbIdx << "u];\n";
    os << "        uint px = (gx << 5u) | lane;\n";
    os << "        bool oob = (px >= tsz.x) || (gy >= tsz.y);\n";
    os << "        StoreScratch16(centerRel + " << p.outBase << "u, lane, MaskZeroAcc16(c, oob));\n";
    os << "    }\n";
    os << "}\n";
    return os.str();
}

static std::string gen188() {
    std::ostringstream os;
    os << "// Ultra-Fast 32-Wide Scalar-SMEM Weight + dot2add 5-channel Zero-LDS RDNA 2 shader for mlfi_4k_pass188\n";
    os << kRdna2ConvHeader << "\n[WaveSize(32)]\n[numthreads(32, 1, 1)]\n";
    os << "void mlfi_4k_pass188(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x, gy = _gid.y, gz = _gid.z, lane = _gtid.x & 31u;\n";
    os << "    uint biasOff = 10657024u + (gz << 6u);\n";
    os << "    float4 b03 = asfloat(InitializerBuffer.Load4(biasOff));\n";
    os << "    float o0 = b03.x, o1 = b03.y, o2 = b03.z, o3 = b03.w;\n";
    os << "    float o4 = asfloat(InitializerBuffer.Load(biasOff + 16u));\n";
    os << "    uint xLane = (gx << 10u) + (lane << 5u);\n";
    os << "    uint wBase = 10647808u + gz * 9216u;\n";
    os << "    [loop] for (uint dy = 0u; dy < 3u; ++dy) {\n";
    os << "        uint row = 30784u * (gy + dy) + xLane;\n";
    os << "        uint wDy = wBase + dy * 1536u;\n";
    os << "        [loop] for (uint dx = 0u; dx < 3u; ++dx) {\n";
    os << "            [loop] for (uint ic = 0u; ic < 2u; ++ic) {\n";
    os << "                uint sOff = row + (ic == 0u ? 12585984u : 29270912u) + dx * 32u;\n";
    os << "                TileB b;\n";
    os << "                b.lo = UnpackU4ToH8(ScratchBuffer.Load4(sOff));\n";
    os << "                b.hi = UnpackU4ToH8(ScratchBuffer.Load4(sOff + 16u));\n";
    os << "                uint wTap = wDy + ic * 4608u + dx * 512u;\n";
    os << "                o0 = Dot16Acc(InitializerBuffer.Load4(wTap +   0u), InitializerBuffer.Load4(wTap +  16u), b, o0);\n";
    os << "                o1 = Dot16Acc(InitializerBuffer.Load4(wTap +  32u), InitializerBuffer.Load4(wTap +  48u), b, o1);\n";
    os << "                o2 = Dot16Acc(InitializerBuffer.Load4(wTap +  64u), InitializerBuffer.Load4(wTap +  80u), b, o2);\n";
    os << "                o3 = Dot16Acc(InitializerBuffer.Load4(wTap +  96u), InitializerBuffer.Load4(wTap + 112u), b, o3);\n";
    os << "                o4 = Dot16Acc(InitializerBuffer.Load4(wTap + 128u), InitializerBuffer.Load4(wTap + 144u), b, o4);\n";
    os << "            }\n";
    os << "        }\n";
    os << "    }\n";
    os << "    uint4 tsz = tensorSizes[90u];\n";
    os << "    uint px = (gx << 5u) | lane;\n";
    os << "    bool oob = (px >= tsz.x) || (gy >= tsz.y);\n";
    os << "    if (oob) { o0 = 0.0f; o1 = 0.0f; o2 = 0.0f; o3 = 0.0f; o4 = 0.0f; }\n";
    os << "    o0 = f16tof32(f32tof16(o0)); o1 = f16tof32(f32tof16(o1)); o2 = f16tof32(f32tof16(o2));\n";
    os << "    o3 = f16tof32(f32tof16(o3)); o4 = f16tof32(f32tof16(o4));\n";
    os << "    float m = max(max(max(max(max(o0, 0.0f), o1), o2), o3), o4);\n";
    os << "    float e0 = exp2((o0 - m) * 1.442695022e+00f);\n";
    os << "    float e1 = exp2((o1 - m) * 1.442695022e+00f);\n";
    os << "    float e2 = exp2((o2 - m) * 1.442695022e+00f);\n";
    os << "    float e3 = exp2((o3 - m) * 1.442695022e+00f);\n";
    os << "    float e4 = exp2((o4 - m) * 1.442695022e+00f);\n";
    os << "    float inv = 1.0f / (e0 + e1 + e2 + e3 + e4);\n";
    os << "    bool clip = (px > 959u);\n";
    os << "    uint h0 = f32tof16(clip ? 0.0f : f16tof32(f32tof16(inv * e0)));\n";
    os << "    uint h1 = f32tof16(clip ? 0.0f : f16tof32(f32tof16(inv * e1)));\n";
    os << "    uint h2 = f32tof16(clip ? 0.0f : f16tof32(f32tof16(inv * e2)));\n";
    os << "    uint h3 = f32tof16(clip ? 0.0f : f16tof32(f32tof16(inv * e3)));\n";
    os << "    uint h4 = f32tof16(clip ? 0.0f : f16tof32(f32tof16(inv * e4)));\n";
    os << "    uint outOff = 11544u * (gy + 1u) + px * 12u + 12u + (gz << 5u);\n";
    os << "    ScratchBuffer.Store3(outOff, uint3(h0 | (h1 << 16u), h2 | (h3 << 16u), h4));\n";
    os << "}\n";
    return os.str();
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "Usage: %s <out_rdna2_dir>\n", argv[0]);
        return 1;
    }
    std::string outDir = argv[1];
    if (!outDir.empty() && outDir.back() != '\\' && outDir.back() != '/') outDir.push_back('/');
    auto writeS = [&](int pn, const std::string& s) {
        std::ofstream f(outDir + "mlfi_4k_pass" + std::to_string(pn) + "_rdna2.hlsl", std::ios::binary);
        f.write(s.data(), s.size());
    };
    writeS(22,  gen22());
    writeS(24,  gen24());
    writeS(115, gen115());
    writeS(154, gen154());
    writeS(156, gen156());
    writeS(166, gen166());
    writeS(186, gen186());
    writeS(188, gen188());
    for (const auto& p : kUpsample2x2) writeS(p.passId, genUpsample2x2(p));
    for (const auto& p : kConv32)      writeS(p.passId, genConv32(p));
    for (const auto& p : kRes48)       writeS(p.passId, genRes48(p));
    for (const auto& p : kPlanar3x3)   writeS(p.passId, genPlanar3x3(p));
    for (const auto& p : kStride2)     writeS(p.passId, genStride2(p));
    for (const auto& p : kRes96)       writeS(p.passId, genRes96(p));
    for (const auto& p : kRes128)      writeS(p.passId, genRes128(p));
    std::printf("Generated 45 32-Wide Scalar-SMEM + dot2add RDNA 2 Conv/ResBlock/Upsample/Softmax shaders!\n");
    return 0;
}

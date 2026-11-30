#include <cstdio>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

struct FasterNetPass {
    int passId;
    int cbIdx;
    uint32_t W0;
    uint32_t inBase;
    uint32_t outBase;
    bool is64;
};

static const std::vector<FasterNetPass> kPasses = {
    {158, 75, 10385664u,       0u, 6292992u, false},
    {160, 76, 10397952u, 6292992u,       0u, false},
    {162, 77, 10410240u,       0u, 6292992u, false},
    {164, 78, 10422528u, 6292992u,       0u, false},
    {178, 85, 10592384u, 8555136u,       0u, false},
    {180, 86, 10604672u,       0u, 6292992u, false},
    {182, 87, 10616960u, 6292992u,       0u, false},
    {184, 88, 10629248u,       0u, 6292992u, false},
    {168, 80, 10447360u, 6292992u, 8555136u, true},
    {170, 81, 10473856u, 8555136u, 6292992u, true},
    {172, 82, 10500352u, 6292992u, 8555136u, true},
    {174, 83, 10526848u, 8555136u, 6292992u, true},
};

static uint32_t initFp16Off(uint32_t origOff) {
    return 10657152u + 2u * (origOff - 10385664u);
}

// Ultra-Compact (<22 KB L1 I-Cache Fit!) 32-Wide Scalar-SMEM + 4-Row-Interleaved dot2add Multi-Wave FasterNet for RDNA 2
// - Keeps ONLY 1 TileB live at a time (~32 VGPRs -> maximum CU occupancy)
// - Every stage uses tight [loop] so total DXBC is ~18-22 KB (fits 100% in 32 KB L1 I-cache!)
// - 100% wave-uniform weight loads -> s_buffer_load_dwordx4 (SMEM scalar cache, 0 Vector L1 contention!)
// - ZERO WaveReadLaneAt(lane^16) ds_bpermute shuffles!
static const char* kRdna2Header = R"HLSL(cbuffer CsTensorSizes : register(b1) { uint4 tensorSizes[92]; };
ByteAddressBuffer InitializerBuffer : register(t0);
RWByteAddressBuffer ScratchBuffer : register(u0);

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

TileB LoadScratchTileB(uint scrFp16ByteOff, uint lane) {
    uint base = scrFp16ByteOff + lane * 32u;
    TileB t;
    t.lo = UnpackU4ToH8(ScratchBuffer.Load4(base));
    t.hi = UnpackU4ToH8(ScratchBuffer.Load4(base + 16u));
    return t;
}

WM16 LoadScratchAcc16(uint scrFp16ByteOff, uint lane) {
    uint base = scrFp16ByteOff + lane * 32u;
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

WM16 LoadScratchAcc16_s(uint scrFp16ByteOff, uint stride, uint lane) {
    uint base = scrFp16ByteOff + lane * stride;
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

WM16 ZeroAcc16() {
    WM16 m;
    m.r0=0; m.r1=0; m.r2=0; m.r3=0; m.r4=0; m.r5=0; m.r6=0; m.r7=0;
    m.r8=0; m.r9=0; m.r10=0; m.r11=0; m.r12=0; m.r13=0; m.r14=0; m.r15=0;
    return m;
}

WM16 LoadBiasAcc16(uint initBiasByteOff) {
    float4 v0 = asfloat(InitializerBuffer.Load4(initBiasByteOff +  0u));
    float4 v1 = asfloat(InitializerBuffer.Load4(initBiasByteOff + 16u));
    float4 v2 = asfloat(InitializerBuffer.Load4(initBiasByteOff + 32u));
    float4 v3 = asfloat(InitializerBuffer.Load4(initBiasByteOff + 48u));
    WM16 m;
    m.r0=v0.x; m.r1=v0.y; m.r2=v0.z; m.r3=v0.w;
    m.r4=v1.x; m.r5=v1.y; m.r6=v1.z; m.r7=v1.w;
    m.r8=v2.x; m.r9=v2.y; m.r10=v2.z; m.r11=v2.w;
    m.r12=v3.x; m.r13=v3.y; m.r14=v3.z; m.r15=v3.w;
    return m;
}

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

void Gemm16Scalar(uint wAddr, TileB b, inout WM16 c) {
    Dot4Rows(wAddr +   0u, wAddr +  32u, wAddr +  64u, wAddr +  96u, b, c.r0,  c.r1,  c.r2,  c.r3);
    Dot4Rows(wAddr + 128u, wAddr + 160u, wAddr + 192u, wAddr + 224u, b, c.r4,  c.r5,  c.r6,  c.r7);
    Dot4Rows(wAddr + 256u, wAddr + 288u, wAddr + 320u, wAddr + 352u, b, c.r8,  c.r9,  c.r10, c.r11);
    Dot4Rows(wAddr + 384u, wAddr + 416u, wAddr + 448u, wAddr + 480u, b, c.r12, c.r13, c.r14, c.r15);
}

void Gemm16Scalar_s(uint wAddr, uint stride, TileB b, inout WM16 c) {
    Dot4Rows(wAddr +  0u*stride, wAddr +  1u*stride, wAddr +  2u*stride, wAddr +  3u*stride, b, c.r0,  c.r1,  c.r2,  c.r3);
    Dot4Rows(wAddr +  4u*stride, wAddr +  5u*stride, wAddr +  6u*stride, wAddr +  7u*stride, b, c.r4,  c.r5,  c.r6,  c.r7);
    Dot4Rows(wAddr +  8u*stride, wAddr +  9u*stride, wAddr + 10u*stride, wAddr + 11u*stride, b, c.r8,  c.r9,  c.r10, c.r11);
    Dot4Rows(wAddr + 12u*stride, wAddr + 13u*stride, wAddr + 14u*stride, wAddr + 15u*stride, b, c.r12, c.r13, c.r14, c.r15);
}

uint4 PackLo(WM16 c) {
    return uint4(
        f32tof16(c.r0) | (f32tof16(c.r1) << 16u),
        f32tof16(c.r2) | (f32tof16(c.r3) << 16u),
        f32tof16(c.r4) | (f32tof16(c.r5) << 16u),
        f32tof16(c.r6) | (f32tof16(c.r7) << 16u));
}

uint4 PackHi(WM16 c) {
    return uint4(
        f32tof16(c.r8)  | (f32tof16(c.r9)  << 16u),
        f32tof16(c.r10) | (f32tof16(c.r11) << 16u),
        f32tof16(c.r12) | (f32tof16(c.r13) << 16u),
        f32tof16(c.r14) | (f32tof16(c.r15) << 16u));
}

WM16 ReluAcc16(WM16 c) {
    WM16 o;
    o.r0=max(c.r0,0.0f); o.r1=max(c.r1,0.0f); o.r2=max(c.r2,0.0f); o.r3=max(c.r3,0.0f);
    o.r4=max(c.r4,0.0f); o.r5=max(c.r5,0.0f); o.r6=max(c.r6,0.0f); o.r7=max(c.r7,0.0f);
    o.r8=max(c.r8,0.0f); o.r9=max(c.r9,0.0f); o.r10=max(c.r10,0.0f); o.r11=max(c.r11,0.0f);
    o.r12=max(c.r12,0.0f); o.r13=max(c.r13,0.0f); o.r14=max(c.r14,0.0f); o.r15=max(c.r15,0.0f);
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

void StoreScratch16(uint scrFp16ByteOff, uint lane, WM16 c) {
    uint base = scrFp16ByteOff + lane * 32u;
    ScratchBuffer.Store4(base,       PackLo(c));
    ScratchBuffer.Store4(base + 16u, PackHi(c));
}

void StoreScratch16_s(uint scrFp16ByteOff, uint stride, uint lane, WM16 c) {
    uint base = scrFp16ByteOff + lane * stride;
    ScratchBuffer.Store4(base,       PackLo(c));
    ScratchBuffer.Store4(base + 16u, PackHi(c));
}

uint ScrFp16(uint origOff) { return 58397248u + (origOff << 1u); }
)HLSL";

static std::string gen48(const FasterNetPass& p) {
    std::ostringstream os;
    os << "// Compact (<20KB I-cache) 32-Wide Scalar-SMEM 3-Wave FasterNet 48->96->48 for mlfi_4k_pass" << p.passId << "\n";
    os << kRdna2Header << "\n";
    os << "groupshared uint4 sY[3][32][2];\n";
    os << "groupshared uint4 sH[6][32][2];\n\n";
    os << "[WaveSize(32)]\n[numthreads(32, 1, 3)]\n";
    os << "void mlfi_4k_pass" << p.passId << "(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x;\n";
    os << "    if ((gx & 1u) != 0u) return;\n";
    os << "    uint gy = _gid.y, lane = _gtid.x & 31u, z = WaveReadLaneFirst(_gtid.z);\n";
    os << "    uint xBase = gx << 8u;\n";
    os << "    uint row0 = 7712u * gy + xBase;\n";
    os << "    uint centerOff = row0 + 7712u + 16u, inCenter = centerOff + " << p.inBase << "u;\n";
    // Stage 1: 3-wave parallel dy=z partial 3x3 conv (tight [loop] dx=0..2 -> 1 Gemm16Scalar!)
    os << "    WM16 p0 = ZeroAcc16();\n";
    os << "    if (z == 0u) p0 = LoadBiasAcc16(" << (p.W0 + 2304u) << "u);\n";
    os << "    {\n";
    os << "        uint r = row0 + z * 7712u + " << p.inBase << "u;\n";
    os << "        uint wRow = " << initFp16Off(p.W0) << "u + z * 1536u;\n";
    os << "        [loop] for (uint dx = 0u; dx < 3u; ++dx) {\n";
    os << "            Gemm16Scalar(wRow + dx * 512u, LoadScratchTileB(ScrFp16(r + dx * 16u), lane), p0);\n";
    os << "        }\n";
    os << "    }\n";
    os << "    if (z > 0u) {\n";
    os << "        uint s = (z - 1u) << 1u;\n";
    os << "        sH[s + 0u][lane][0] = asuint(float4(p0.r0, p0.r1, p0.r2, p0.r3));\n";
    os << "        sH[s + 0u][lane][1] = asuint(float4(p0.r4, p0.r5, p0.r6, p0.r7));\n";
    os << "        sH[s + 1u][lane][0] = asuint(float4(p0.r8, p0.r9, p0.r10, p0.r11));\n";
    os << "        sH[s + 1u][lane][1] = asuint(float4(p0.r12, p0.r13, p0.r14, p0.r15));\n";
    os << "    }\n";
    os << "    GroupMemoryBarrierWithGroupSync();\n";
    os << "    if (z == 0u) {\n";
    os << "        float4 a0 = asfloat(sH[0][lane][0]) + asfloat(sH[2][lane][0]);\n";
    os << "        float4 a1 = asfloat(sH[0][lane][1]) + asfloat(sH[2][lane][1]);\n";
    os << "        float4 a2 = asfloat(sH[1][lane][0]) + asfloat(sH[3][lane][0]);\n";
    os << "        float4 a3 = asfloat(sH[1][lane][1]) + asfloat(sH[3][lane][1]);\n";
    os << "        p0.r0 += a0.x; p0.r1 += a0.y; p0.r2 += a0.z; p0.r3 += a0.w;\n";
    os << "        p0.r4 += a1.x; p0.r5 += a1.y; p0.r6 += a1.z; p0.r7 += a1.w;\n";
    os << "        p0.r8 += a2.x; p0.r9 += a2.y; p0.r10 += a2.z; p0.r11 += a2.w;\n";
    os << "        p0.r12 += a3.x; p0.r13 += a3.y; p0.r14 += a3.z; p0.r15 += a3.w;\n";
    os << "        sY[0][lane][0] = PackLo(p0);\n";
    os << "        sY[0][lane][1] = PackHi(p0);\n";
    os << "    } else {\n";
    os << "        uint bOff = ScrFp16(inCenter + z * 2097664u) + lane * 32u;\n";
    os << "        sY[z][lane][0] = ScratchBuffer.Load4(bOff);\n";
    os << "        sY[z][lane][1] = ScratchBuffer.Load4(bOff + 16u);\n";
    os << "    }\n";
    os << "    GroupMemoryBarrierWithGroupSync();\n";
    // Stage 2: 3-wave parallel PW1 (48->96) with tight [loop] k=0..1, ic=0..2 -> ds_read_b128!
    os << "    [loop] for (uint k = 0u; k < 2u; ++k) {\n";
    os << "        uint oc = (z << 1u) + k;\n";
    os << "        WM16 h = LoadBiasAcc16(" << (p.W0 + 7040u) << "u + oc * 64u);\n";
    os << "        uint w1Base = " << initFp16Off(p.W0 + 2432u) << "u + oc * 1536u;\n";
    os << "        [loop] for (uint ic = 0u; ic < 3u; ++ic) {\n";
    os << "            TileB y;\n";
    os << "            y.lo = UnpackU4ToH8(sY[ic][lane][0]);\n";
    os << "            y.hi = UnpackU4ToH8(sY[ic][lane][1]);\n";
    os << "            Gemm16Scalar(w1Base + ic * 512u, y, h);\n";
    os << "        }\n";
    os << "        h = ReluAcc16(h);\n";
    os << "        sH[oc][lane][0] = PackLo(h);\n";
    os << "        sH[oc][lane][1] = PackHi(h);\n";
    os << "    }\n";
    os << "    GroupMemoryBarrierWithGroupSync();\n";
    // Stage 3: 3-wave parallel PW2 (96->48) -> ds_read_b128!
    os << "    WM16 outZ = LoadBiasAcc16(" << (p.W0 + 12032u) << "u + z * 64u);\n";
    os << "    uint w2Plane = " << initFp16Off(p.W0 + 7424u) << "u + z * 3072u;\n";
    os << "    [loop] for (uint oc = 0u; oc < 6u; ++oc) {\n";
    os << "        TileB m;\n";
    os << "        m.lo = UnpackU4ToH8(sH[oc][lane][0]);\n";
    os << "        m.hi = UnpackU4ToH8(sH[oc][lane][1]);\n";
    os << "        Gemm16Scalar(w2Plane + oc * 512u, m, outZ);\n";
    os << "    }\n";
    os << "    uint4 tsz = tensorSizes[" << p.cbIdx << "u];\n";
    os << "    uint px = (gx << 4u) | lane;\n";
    os << "    bool inGrid = (lane < 16u) || (((gx + 1u) << 4u) < tsz.x);\n";
    os << "    if (inGrid) {\n";
    os << "        bool oob = (px >= tsz.x) || (gy >= tsz.y);\n";
    os << "        uint plOff = z * 2097664u;\n";
    os << "        outZ = MaskZeroAcc16(AddAcc16(outZ, LoadScratchAcc16(ScrFp16(inCenter + plOff), lane)), oob);\n";
    os << "        StoreScratch16(ScrFp16(centerOff + " << p.outBase << "u + plOff), lane, outZ);\n";
    os << "    }\n";
    os << "}\n";
    return os.str();
}

static void emitBody64Scalar32(std::ostringstream& os, uint32_t W0, uint32_t inBase) {
    os << "    uint xBase = gx << 8u;\n";
    os << "    uint row0 = 4128u * gy + xBase;\n";
    os << "    uint centerOff = row0 + 4128u + 16u, inCenter = centerOff + " << inBase << "u;\n";
    // Stage 1: 4-wave parallel 3x3 partial conv (tight [loop] dy, dx -> 1 Gemm16Scalar!)
    os << "    uint ocIdx = z >> 1u, icIdx = z & 1u;\n";
    os << "    WM16 p = ZeroAcc16();\n";
    os << "    if (icIdx == 0u) p = LoadBiasAcc16(" << (W0 + 9216u) << "u + ocIdx * 64u);\n";
    os << "    {\n";
    os << "        uint inPl = icIdx * 565536u + " << inBase << "u;\n";
    os << "        uint wZ = " << initFp16Off(W0) << "u + z * 4608u;\n";
    os << "        [loop] for (uint dy = 0u; dy < 3u; ++dy) {\n";
    os << "            uint r = row0 + dy * 4128u + inPl;\n";
    os << "            uint wRow = wZ + dy * 1536u;\n";
    os << "            [loop] for (uint dx = 0u; dx < 3u; ++dx) {\n";
    os << "                Gemm16Scalar(wRow + dx * 512u, LoadScratchTileB(ScrFp16(r + dx * 16u), lane), p);\n";
    os << "            }\n";
    os << "        }\n";
    os << "    }\n";
    os << "    if (icIdx == 1u) {\n";
    os << "        uint s = ocIdx << 1u;\n";
    os << "        sH[s + 0u][lane][0] = asuint(float4(p.r0, p.r1, p.r2, p.r3));\n";
    os << "        sH[s + 0u][lane][1] = asuint(float4(p.r4, p.r5, p.r6, p.r7));\n";
    os << "        sH[s + 1u][lane][0] = asuint(float4(p.r8, p.r9, p.r10, p.r11));\n";
    os << "        sH[s + 1u][lane][1] = asuint(float4(p.r12, p.r13, p.r14, p.r15));\n";
    os << "    }\n";
    os << "    GroupMemoryBarrierWithGroupSync();\n";
    os << "    if (icIdx == 0u) {\n";
    os << "        uint s = ocIdx << 1u;\n";
    os << "        float4 a0 = asfloat(sH[s + 0u][lane][0]);\n";
    os << "        float4 a1 = asfloat(sH[s + 0u][lane][1]);\n";
    os << "        float4 a2 = asfloat(sH[s + 1u][lane][0]);\n";
    os << "        float4 a3 = asfloat(sH[s + 1u][lane][1]);\n";
    os << "        p.r0 += a0.x; p.r1 += a0.y; p.r2 += a0.z; p.r3 += a0.w;\n";
    os << "        p.r4 += a1.x; p.r5 += a1.y; p.r6 += a1.z; p.r7 += a1.w;\n";
    os << "        p.r8 += a2.x; p.r9 += a2.y; p.r10 += a2.z; p.r11 += a2.w;\n";
    os << "        p.r12 += a3.x; p.r13 += a3.y; p.r14 += a3.z; p.r15 += a3.w;\n";
    os << "        sY[ocIdx][lane][0] = PackLo(p);\n";
    os << "        sY[ocIdx][lane][1] = PackHi(p);\n";
    os << "    } else {\n";
    os << "        uint dstIdx = 2u + ocIdx;\n";
    os << "        uint bOff = ScrFp16(inCenter + dstIdx * 565536u) + lane * 32u;\n";
    os << "        sY[dstIdx][lane][0] = ScratchBuffer.Load4(bOff);\n";
    os << "        sY[dstIdx][lane][1] = ScratchBuffer.Load4(bOff + 16u);\n";
    os << "    }\n";
    os << "    GroupMemoryBarrierWithGroupSync();\n";
    // Stage 2: 4-wave parallel PW1 (64->128) -> ds_read_b128!
    os << "    [loop] for (uint k = 0u; k < 2u; ++k) {\n";
    os << "        uint oc = (z << 1u) + k;\n";
    os << "        WM16 h = LoadBiasAcc16(" << (W0 + 17536u) << "u + oc * 64u);\n";
    os << "        uint w1Base = " << initFp16Off(W0 + 9344u) << "u + oc * 2048u;\n";
    os << "        [loop] for (uint ic = 0u; ic < 4u; ++ic) {\n";
    os << "            TileB y;\n";
    os << "            y.lo = UnpackU4ToH8(sY[ic][lane][0]);\n";
    os << "            y.hi = UnpackU4ToH8(sY[ic][lane][1]);\n";
    os << "            Gemm16Scalar(w1Base + ic * 512u, y, h);\n";
    os << "        }\n";
    os << "        h = ReluAcc16(h);\n";
    os << "        sH[oc][lane][0] = PackLo(h);\n";
    os << "        sH[oc][lane][1] = PackHi(h);\n";
    os << "    }\n";
    os << "    GroupMemoryBarrierWithGroupSync();\n";
    // Stage 3: 4-wave parallel PW2 (128->64) -> ds_read_b128!
    os << "    WM16 outZ = LoadBiasAcc16(" << (W0 + 26240u) << "u + z * 64u);\n";
    os << "    uint w2Plane = " << initFp16Off(W0 + 18048u) << "u + z * 4096u;\n";
    os << "    [loop] for (uint oc = 0u; oc < 8u; ++oc) {\n";
    os << "        TileB m;\n";
    os << "        m.lo = UnpackU4ToH8(sH[oc][lane][0]);\n";
    os << "        m.hi = UnpackU4ToH8(sH[oc][lane][1]);\n";
    os << "        Gemm16Scalar(w2Plane + oc * 512u, m, outZ);\n";
    os << "    }\n";
    os << "    outZ = AddAcc16(outZ, LoadScratchAcc16(ScrFp16(inCenter + z * 565536u), lane));\n";
}

static std::string gen64(const FasterNetPass& p) {
    std::ostringstream os;
    os << "// Compact (<20KB I-cache) 32-Wide Scalar-SMEM 4-Wave FasterNet 64->128->64 for mlfi_4k_pass" << p.passId << "\n";
    os << kRdna2Header << "\n";
    os << "groupshared uint4 sY[4][32][2];\n";
    os << "groupshared uint4 sH[8][32][2];\n\n";
    os << "[WaveSize(32)]\n[numthreads(32, 1, 4)]\n";
    os << "void mlfi_4k_pass" << p.passId << "(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x;\n";
    os << "    if ((gx & 1u) != 0u) return;\n";
    os << "    uint gy = _gid.y, lane = _gtid.x & 31u, z = WaveReadLaneFirst(_gtid.z);\n";
    emitBody64Scalar32(os, p.W0, p.inBase);
    os << "    uint4 tsz = tensorSizes[" << p.cbIdx << "u];\n";
    os << "    uint px = (gx << 4u) | lane;\n";
    os << "    bool inGrid = (lane < 16u) || (((gx + 1u) << 4u) < tsz.x);\n";
    os << "    if (inGrid) {\n";
    os << "        bool oob = (px >= tsz.x) || (gy >= tsz.y);\n";
    os << "        StoreScratch16(ScrFp16(centerOff + " << p.outBase << "u + z * 565536u), lane, MaskZeroAcc16(outZ, oob));\n";
    os << "    }\n";
    os << "}\n";
    return os.str();
}

static std::string gen176() {
    std::ostringstream os;
    os << "// Compact (<24KB I-cache) 32-Wide Scalar-SMEM 4-Wave FasterNet + 2x2 Upsample for mlfi_4k_pass176\n";
    os << kRdna2Header << "\n";
    os << "groupshared uint4 sY[4][32][2];\n";
    os << "groupshared uint4 sH[8][32][2];\n\n";
    os << "[WaveSize(32)]\n[numthreads(32, 1, 4)]\n";
    os << "void mlfi_4k_pass176(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x;\n";
    os << "    if ((gx & 1u) != 0u) return;\n";
    os << "    uint gy = _gid.y, lane = _gtid.x & 31u, z = WaveReadLaneFirst(_gtid.z);\n";
    emitBody64Scalar32(os, 10553344u, 6292992u);
    os << "    sY[z][lane][0] = PackLo(outZ);\n";
    os << "    sY[z][lane][1] = PackHi(outZ);\n";
    os << "    GroupMemoryBarrierWithGroupSync();\n";
    // Stage 4: 4-wave parallel 2x2 upsample with tight [loop] pl=0..2, ic=0..3 -> ds_read_b128!
    os << "    uint4 tsz = tensorSizes[84u];\n";
    os << "    uint uxBase = (gx << 5u), uyBase = (gy << 1u);\n";
    os << "    uint sx = z >> 1u, sy = z & 1u;\n";
    os << "    uint pxSub = (uxBase + (lane << 1u)) | sx;\n";
    os << "    uint pySub = uyBase + sy;\n";
    os << "    bool inGrid = (lane < 16u) || (((gx + 1u) << 5u) < tsz.x);\n";
    os << "    bool oobSub = (pxSub >= tsz.x) || (pySub >= tsz.y);\n";
    os << "    uint rSub = 7712u * (uyBase + 1u + sy) + ((gx << 9u) | 16u) + sx * 16u;\n";
    os << "    uint wSub = sy * 12288u + sx * 6144u;\n";
    os << "    [loop] for (uint pl = 0u; pl < 3u; ++pl) {\n";
    os << "        uint plOff = pl * 2097664u;\n";
    os << "        WM16 a = LoadBiasAcc16(10592128u + pl * 64u);\n";
    os << "        uint wPl = " << initFp16Off(10579840u) << "u + pl * 2048u + wSub;\n";
    os << "        [loop] for (uint ic = 0u; ic < 4u; ++ic) {\n";
    os << "            TileB zi;\n";
    os << "            zi.lo = UnpackU4ToH8(sY[ic][lane][0]);\n";
    os << "            zi.hi = UnpackU4ToH8(sY[ic][lane][1]);\n";
    os << "            Gemm16Scalar_s(wPl + ic * 32u, 128u, zi, a);\n";
    os << "        }\n";
    os << "        if (inGrid) {\n";
    os << "            a = MaskZeroAcc16(AddAcc16(a, LoadScratchAcc16_s(ScrFp16(rSub + plOff), 64u, lane)), oobSub);\n";
    os << "            StoreScratch16_s(ScrFp16(rSub + plOff + 8555136u), 64u, lane, a);\n";
    os << "        }\n";
    os << "    }\n";
    os << "}\n";
    return os.str();
}

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <out_rdna2_dir>\n", argv[0]);
        return 1;
    }
    std::string outDir = argv[1];
    if (!outDir.empty() && outDir.back() != '\\' && outDir.back() != '/') outDir.push_back('/');
    for (const auto& p : kPasses) {
        std::string code = p.is64 ? gen64(p) : gen48(p);
        std::ofstream f(outDir + "mlfi_4k_pass" + std::to_string(p.passId) + "_rdna2.hlsl", std::ios::binary);
        f.write(code.data(), code.size());
    }
    {
        std::string code = gen176();
        std::ofstream f(outDir + "mlfi_4k_pass176_rdna2.hlsl", std::ios::binary);
        f.write(code.data(), code.size());
    }
    printf("Generated 13 Compact (<22KB I-cache) 32-Wide Scalar-SMEM Multi-Wave RDNA 2 FasterNet shaders!\n");
    return 0;
}

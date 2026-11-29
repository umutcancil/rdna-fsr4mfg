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

// Compact I-Cache-Fit, Zero-A/B-bpermute, 16-byte Load4 + Native dot2add (v_dot2_f32_f16) for RDNA 2 (Pure SM 6.6)
static const char* kRdna2Header = R"HLSL(cbuffer CsTensorSizes : register(b1) { uint4 tensorSizes[92]; };
ByteAddressBuffer InitializerBuffer : register(t0);
RWByteAddressBuffer ScratchBuffer : register(u0);

struct WM {
    float r0, r1, r2, r3, r4, r5, r6, r7;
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

TileB LoadScratchTileB(uint scrFp16ByteOff, uint col) {
    uint base = scrFp16ByteOff + col * 32u;
    TileB t;
    t.lo = UnpackU4ToH8(ScratchBuffer.Load4(base));
    t.hi = UnpackU4ToH8(ScratchBuffer.Load4(base + 16u));
    return t;
}

H8 LoadScratchHalfB(uint scrFp16ByteOff, uint lane) {
    return UnpackU4ToH8(ScratchBuffer.Load4(scrFp16ByteOff + (lane & 15u) * 32u + (lane >> 4u) * 16u));
}

H8 LoadScratchHalfB_s(uint scrFp16ByteOff, uint stride, uint lane) {
    return UnpackU4ToH8(ScratchBuffer.Load4(scrFp16ByteOff + (lane & 15u) * stride + (lane >> 4u) * 16u));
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

WM WmmaAccDirect_s(uint initFp16ByteOff, uint stride, TileB b, WM c, uint mBase) {
    uint wAddr = initFp16ByteOff + mBase * stride;
    WM o;
    o.r0 = Dot16Acc(InitializerBuffer.Load4(wAddr + 0u * stride), InitializerBuffer.Load4(wAddr + 0u * stride + 16u), b, c.r0);
    o.r1 = Dot16Acc(InitializerBuffer.Load4(wAddr + 1u * stride), InitializerBuffer.Load4(wAddr + 1u * stride + 16u), b, c.r1);
    o.r2 = Dot16Acc(InitializerBuffer.Load4(wAddr + 2u * stride), InitializerBuffer.Load4(wAddr + 2u * stride + 16u), b, c.r2);
    o.r3 = Dot16Acc(InitializerBuffer.Load4(wAddr + 3u * stride), InitializerBuffer.Load4(wAddr + 3u * stride + 16u), b, c.r3);
    o.r4 = Dot16Acc(InitializerBuffer.Load4(wAddr + 4u * stride), InitializerBuffer.Load4(wAddr + 4u * stride + 16u), b, c.r4);
    o.r5 = Dot16Acc(InitializerBuffer.Load4(wAddr + 5u * stride), InitializerBuffer.Load4(wAddr + 5u * stride + 16u), b, c.r5);
    o.r6 = Dot16Acc(InitializerBuffer.Load4(wAddr + 6u * stride), InitializerBuffer.Load4(wAddr + 6u * stride + 16u), b, c.r6);
    o.r7 = Dot16Acc(InitializerBuffer.Load4(wAddr + 7u * stride), InitializerBuffer.Load4(wAddr + 7u * stride + 16u), b, c.r7);
    return o;
}

uint4 AccToU4(WM c) {
    return uint4(
        f32tof16(c.r0) | (f32tof16(c.r1) << 16u),
        f32tof16(c.r2) | (f32tof16(c.r3) << 16u),
        f32tof16(c.r4) | (f32tof16(c.r5) << 16u),
        f32tof16(c.r6) | (f32tof16(c.r7) << 16u));
}

TileB AccToTileB(WM c, uint lane, uint wbase) {
    uint4 mine = AccToU4(c);
    uint4 other = WaveReadLaneAt(mine, wbase + (lane ^ 16u));
    bool isLo = (lane < 16u);
    TileB t;
    t.lo = UnpackU4ToH8(isLo ? mine : other);
    t.hi = UnpackU4ToH8(isLo ? other : mine);
    return t;
}

WM H8ToAcc(H8 h) {
    WM o;
    o.r0 = float(h.v0.x); o.r1 = float(h.v0.y);
    o.r2 = float(h.v1.x); o.r3 = float(h.v1.y);
    o.r4 = float(h.v2.x); o.r5 = float(h.v2.y);
    o.r6 = float(h.v3.x); o.r7 = float(h.v3.y);
    return o;
}

WM TileBHalfToAcc(TileB t, uint lane) {
    if (lane < 16u) return H8ToAcc(t.lo);
    return H8ToAcc(t.hi);
}

WM ReluAcc(WM c) {
    WM o;
    o.r0 = max(c.r0, 0.0f); o.r1 = max(c.r1, 0.0f);
    o.r2 = max(c.r2, 0.0f); o.r3 = max(c.r3, 0.0f);
    o.r4 = max(c.r4, 0.0f); o.r5 = max(c.r5, 0.0f);
    o.r6 = max(c.r6, 0.0f); o.r7 = max(c.r7, 0.0f);
    return o;
}

WM AddAcc(WM a, WM b) {
    WM o;
    o.r0 = a.r0 + b.r0; o.r1 = a.r1 + b.r1;
    o.r2 = a.r2 + b.r2; o.r3 = a.r3 + b.r3;
    o.r4 = a.r4 + b.r4; o.r5 = a.r5 + b.r5;
    o.r6 = a.r6 + b.r6; o.r7 = a.r7 + b.r7;
    return o;
}

WM MaskZeroAcc(WM c, bool oob) {
    WM o;
    o.r0 = oob ? 0.0f : c.r0; o.r1 = oob ? 0.0f : c.r1; o.r2 = oob ? 0.0f : c.r2; o.r3 = oob ? 0.0f : c.r3;
    o.r4 = oob ? 0.0f : c.r4; o.r5 = oob ? 0.0f : c.r5; o.r6 = oob ? 0.0f : c.r6; o.r7 = oob ? 0.0f : c.r7;
    return o;
}

void StoreScratchB(uint scrFp16ByteOff, uint lane, uint4 b) {
    ScratchBuffer.Store4(scrFp16ByteOff + (lane & 15u) * 32u + (lane >> 4u) * 16u, b);
}
void StoreScratchB_s(uint scrFp16ByteOff, uint stride, uint lane, uint4 b) {
    ScratchBuffer.Store4(scrFp16ByteOff + (lane & 15u) * stride + (lane >> 4u) * 16u, b);
}
uint ScrFp16(uint origOff) { return 58397248u + (origOff << 1u); }
)HLSL";

static std::string gen48(const FasterNetPass& p) {
    std::ostringstream os;
    os << "// Compact I-cache-fit Zero-bpermute Load4 dot2add RDNA 2 FasterNet 48->96->48 for mlfi_4k_pass" << p.passId << "\n";
    os << kRdna2Header << "\n";
    os << "[numthreads(32, 1, 1)]\n";
    os << "void mlfi_4k_pass" << p.passId << "(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x, gy = _gid.y, gtid = _gtid.x;\n";
    os << "    uint lane = gtid & 31u, col = lane & 15u, mBase = (lane >> 4u) * 8u, wbase = WaveGetLaneIndex() & ~31u;\n";
    os << "    uint xBase = gx << 8u;\n";
    os << "    uint row0 = 7712u * gy + xBase;\n";
    os << "    uint centerOff = row0 + 7712u + 16u, inCenter = centerOff + " << p.inBase << "u;\n";
    os << "    WM p0 = LoadBiasAcc(" << (p.W0 + 2304u) << "u, lane);\n";
    os << "    [loop] for (uint dy = 0u; dy < 3u; ++dy) {\n";
    os << "        uint r = row0 + dy * 7712u + " << p.inBase << "u;\n";
    os << "        uint wRow = " << initFp16Off(p.W0) << "u + dy * 1536u;\n";
    os << "        p0 = WmmaAccDirect(wRow +    0u, LoadScratchTileB(ScrFp16(r +  0u), col), p0, mBase);\n";
    os << "        p0 = WmmaAccDirect(wRow +  512u, LoadScratchTileB(ScrFp16(r + 16u), col), p0, mBase);\n";
    os << "        p0 = WmmaAccDirect(wRow + 1024u, LoadScratchTileB(ScrFp16(r + 32u), col), p0, mBase);\n";
    os << "    }\n";
    os << "    TileB y0 = AccToTileB(p0, lane, wbase);\n";
    os << "    TileB y1 = LoadScratchTileB(ScrFp16(inCenter + 2097664u), col);\n";
    os << "    TileB y2 = LoadScratchTileB(ScrFp16(inCenter + 4195328u), col);\n";
    for (int c = 0; c < 3; ++c) os << "    WM out" << c << " = LoadBiasAcc(" << (p.W0 + 12032u + c * 64u) << "u, lane);\n";
    os << "    [loop] for (uint oc = 0u; oc < 6u; ++oc) {\n";
    os << "        WM h = LoadBiasAcc(" << (p.W0 + 7040u) << "u + oc * 64u, lane);\n";
    os << "        uint w1Base = " << initFp16Off(p.W0 + 2432u) << "u + oc * 1536u;\n";
    os << "        h = WmmaAccDirect(w1Base +    0u, y0, h, mBase);\n";
    os << "        h = WmmaAccDirect(w1Base +  512u, y1, h, mBase);\n";
    os << "        h = WmmaAccDirect(w1Base + 1024u, y2, h, mBase);\n";
    os << "        TileB m = AccToTileB(ReluAcc(h), lane, wbase);\n";
    os << "        uint w2Base = " << initFp16Off(p.W0 + 7424u) << "u + oc * 512u;\n";
    os << "        out0 = WmmaAccDirect(w2Base +    0u, m, out0, mBase);\n";
    os << "        out1 = WmmaAccDirect(w2Base + 3072u, m, out1, mBase);\n";
    os << "        out2 = WmmaAccDirect(w2Base + 6144u, m, out2, mBase);\n";
    os << "    }\n";
    os << "    uint4 tsz = tensorSizes[" << p.cbIdx << "u];\n";
    os << "    bool oob = (((gtid & 15u) | (gx << 4u)) >= tsz.x) || (gy >= tsz.y);\n";
    os << "    H8 x0 = LoadScratchHalfB(ScrFp16(inCenter), lane);\n";
    os << "    out0 = MaskZeroAcc(AddAcc(out0, H8ToAcc(x0)), oob);\n";
    os << "    out1 = MaskZeroAcc(AddAcc(out1, TileBHalfToAcc(y1, lane)), oob);\n";
    os << "    out2 = MaskZeroAcc(AddAcc(out2, TileBHalfToAcc(y2, lane)), oob);\n";
    os << "    uint outCenter = centerOff + " << p.outBase << "u;\n";
    os << "    StoreScratchB(ScrFp16(outCenter), lane, AccToU4(out0));\n";
    os << "    StoreScratchB(ScrFp16(outCenter + 2097664u), lane, AccToU4(out1));\n";
    os << "    StoreScratchB(ScrFp16(outCenter + 4195328u), lane, AccToU4(out2));\n";
    os << "}\n";
    return os.str();
}

static void emitBody64(std::ostringstream& os, uint32_t W0, uint32_t inBase) {
    os << "    uint xBase = gx << 8u;\n";
    os << "    uint row0 = 4128u * gy + xBase;\n";
    os << "    uint centerOff = row0 + 4128u + 16u, inCenter = centerOff + " << inBase << "u;\n";
    os << "    WM p0 = LoadBiasAcc(" << (W0 + 9216u) << "u, lane);\n";
    os << "    WM p1 = LoadBiasAcc(" << (W0 + 9280u) << "u, lane);\n";
    os << "    [loop] for (uint dy = 0u; dy < 3u; ++dy) {\n";
    os << "        uint r = row0 + dy * 4128u + " << inBase << "u;\n";
    os << "        uint wRow = " << initFp16Off(W0) << "u + dy * 1536u;\n";
    os << "        [unroll] for (uint dx = 0u; dx < 3u; ++dx) {\n";
    os << "            TileB t0 = LoadScratchTileB(ScrFp16(r + dx * 16u), col);\n";
    os << "            p0 = WmmaAccDirect(wRow + dx * 512u,         t0, p0, mBase);\n";
    os << "            p1 = WmmaAccDirect(wRow + dx * 512u + 9216u, t0, p1, mBase);\n";
    os << "            TileB t1 = LoadScratchTileB(ScrFp16(r + 565536u + dx * 16u), col);\n";
    os << "            p0 = WmmaAccDirect(wRow + dx * 512u +  4608u, t1, p0, mBase);\n";
    os << "            p1 = WmmaAccDirect(wRow + dx * 512u + 13824u, t1, p1, mBase);\n";
    os << "        }\n";
    os << "    }\n";
    os << "    TileB y0 = AccToTileB(p0, lane, wbase), y1 = AccToTileB(p1, lane, wbase);\n";
    os << "    TileB y2 = LoadScratchTileB(ScrFp16(inCenter + 1131072u), col);\n";
    os << "    TileB y3 = LoadScratchTileB(ScrFp16(inCenter + 1696608u), col);\n";
    for (int c = 0; c < 4; ++c) os << "    WM out" << c << " = LoadBiasAcc(" << (W0 + 26240u + c * 64u) << "u, lane);\n";
    os << "    [loop] for (uint oc = 0u; oc < 8u; ++oc) {\n";
    os << "        WM h = LoadBiasAcc(" << (W0 + 17536u) << "u + oc * 64u, lane);\n";
    os << "        uint w1Base = " << initFp16Off(W0 + 9344u) << "u + oc * 2048u;\n";
    os << "        h = WmmaAccDirect(w1Base +    0u, y0, h, mBase);\n";
    os << "        h = WmmaAccDirect(w1Base +  512u, y1, h, mBase);\n";
    os << "        h = WmmaAccDirect(w1Base + 1024u, y2, h, mBase);\n";
    os << "        h = WmmaAccDirect(w1Base + 1536u, y3, h, mBase);\n";
    os << "        TileB m = AccToTileB(ReluAcc(h), lane, wbase);\n";
    os << "        uint w2Base = " << initFp16Off(W0 + 18048u) << "u + oc * 512u;\n";
    os << "        out0 = WmmaAccDirect(w2Base +     0u, m, out0, mBase);\n";
    os << "        out1 = WmmaAccDirect(w2Base +  4096u, m, out1, mBase);\n";
    os << "        out2 = WmmaAccDirect(w2Base +  8192u, m, out2, mBase);\n";
    os << "        out3 = WmmaAccDirect(w2Base + 12288u, m, out3, mBase);\n";
    os << "    }\n";
    os << "    H8 x0 = LoadScratchHalfB(ScrFp16(inCenter), lane);\n";
    os << "    H8 x1 = LoadScratchHalfB(ScrFp16(inCenter + 565536u), lane);\n";
    os << "    out0 = AddAcc(out0, H8ToAcc(x0)); out1 = AddAcc(out1, H8ToAcc(x1));\n";
    os << "    out2 = AddAcc(out2, TileBHalfToAcc(y2, lane));\n";
    os << "    out3 = AddAcc(out3, TileBHalfToAcc(y3, lane));\n";
}

static std::string gen64(const FasterNetPass& p) {
    std::ostringstream os;
    os << "// Compact I-cache-fit Zero-bpermute Load4 dot2add RDNA 2 FasterNet 64->128->64 for mlfi_4k_pass" << p.passId << "\n";
    os << kRdna2Header << "\n";
    os << "[numthreads(32, 1, 1)]\n";
    os << "void mlfi_4k_pass" << p.passId << "(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x, gy = _gid.y, gtid = _gtid.x;\n";
    os << "    uint lane = gtid & 31u, col = lane & 15u, mBase = (lane >> 4u) * 8u, wbase = WaveGetLaneIndex() & ~31u;\n";
    emitBody64(os, p.W0, p.inBase);
    os << "    uint4 tsz = tensorSizes[" << p.cbIdx << "u];\n";
    os << "    bool oob = (((gtid & 15u) | (gx << 4u)) >= tsz.x) || (gy >= tsz.y);\n";
    os << "    out0 = MaskZeroAcc(out0, oob); out1 = MaskZeroAcc(out1, oob);\n";
    os << "    out2 = MaskZeroAcc(out2, oob); out3 = MaskZeroAcc(out3, oob);\n";
    os << "    uint outCenter = centerOff + " << p.outBase << "u;\n";
    os << "    StoreScratchB(ScrFp16(outCenter), lane, AccToU4(out0));\n";
    os << "    StoreScratchB(ScrFp16(outCenter + 565536u), lane, AccToU4(out1));\n";
    os << "    StoreScratchB(ScrFp16(outCenter + 1131072u), lane, AccToU4(out2));\n";
    os << "    StoreScratchB(ScrFp16(outCenter + 1696608u), lane, AccToU4(out3));\n";
    os << "}\n";
    return os.str();
}

static std::string gen176() {
    std::ostringstream os;
    os << "// Compact I-cache-fit Zero-bpermute Load4 dot2add RDNA 2 FasterNet + 2x2 Upsample for mlfi_4k_pass176\n";
    os << kRdna2Header << "\n";
    os << "[numthreads(32, 1, 1)]\n";
    os << "void mlfi_4k_pass176(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x, gy = _gid.y, gtid = _gtid.x;\n";
    os << "    uint lane = gtid & 31u, col = lane & 15u, mBase = (lane >> 4u) * 8u, wbase = WaveGetLaneIndex() & ~31u;\n";
    emitBody64(os, 10553344u, 6292992u);
    os << "    TileB z0 = AccToTileB(out0, lane, wbase), z1 = AccToTileB(out1, lane, wbase);\n";
    os << "    TileB z2 = AccToTileB(out2, lane, wbase), z3 = AccToTileB(out3, lane, wbase);\n";
    os << "    uint4 tsz = tensorSizes[84u];\n";
    os << "    uint uxBase = (gx << 5u), uyBase = (gy << 1u);\n";
    os << "    uint xEven = ((gtid << 1u) & 30u) | uxBase, xOdd = xEven | 1u;\n";
    os << "    uint uy0 = uyBase | 1u, uy1 = uy0 + 1u;\n";
    os << "    uint col0 = (gx << 9u) | 16u, col1 = col0 + 16u;\n";
    os << "    uint r00 = 7712u * uy0 + col0, r01 = 7712u * uy1 + col0;\n";
    os << "    uint r10 = 7712u * uy0 + col1, r11 = 7712u * uy1 + col1;\n";
    os << "    bool oob00 = (xEven >= tsz.x) || (uyBase >= tsz.y);\n";
    os << "    bool oob01 = (xEven >= tsz.x) || (uy0 >= tsz.y);\n";
    os << "    bool oob10 = (xOdd  >= tsz.x) || (uyBase >= tsz.y);\n";
    os << "    bool oob11 = (xOdd  >= tsz.x) || (uy0 >= tsz.y);\n";
    os << "    [loop] for (uint pl = 0u; pl < 3u; ++pl) {\n";
    os << "        uint plOff = pl * 2097664u;\n";
    os << "        WM bp = LoadBiasAcc(10592128u + pl * 64u, lane);\n";
    os << "        uint wPl = " << initFp16Off(10579840u) << "u + pl * 2048u;\n";
    const char* rNames[4] = {"r00", "r01", "r10", "r11"};
    const char* oobNames[4] = {"oob00", "oob01", "oob10", "oob11"};
    const uint32_t wSub[4] = {0u, 12288u, 6144u, 18432u};
    for (int s = 0; s < 4; ++s) {
        os << "        { WM a = bp;\n";
        os << "          a = WmmaAccDirect_s(wPl + " << (wSub[s] +  0u) << "u, 128u, z0, a, mBase);\n";
        os << "          a = WmmaAccDirect_s(wPl + " << (wSub[s] + 32u) << "u, 128u, z1, a, mBase);\n";
        os << "          a = WmmaAccDirect_s(wPl + " << (wSub[s] + 64u) << "u, 128u, z2, a, mBase);\n";
        os << "          a = WmmaAccDirect_s(wPl + " << (wSub[s] + 96u) << "u, 128u, z3, a, mBase);\n";
        os << "          H8 sk = LoadScratchHalfB_s(ScrFp16(" << rNames[s] << " + plOff), 64u, lane);\n";
        os << "          a = MaskZeroAcc(AddAcc(a, H8ToAcc(sk)), " << oobNames[s] << ");\n";
        os << "          StoreScratchB_s(ScrFp16(" << rNames[s] << " + plOff + 8555136u), 64u, lane, AccToU4(a)); }\n";
    }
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
    printf("Generated 13 Compact I-Cache-Fit Zero-bpermute Load4 dot2add RDNA 2 FasterNet shaders!\n");
    return 0;
}

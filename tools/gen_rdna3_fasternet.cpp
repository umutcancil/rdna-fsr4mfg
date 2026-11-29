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
    bool is64; // false = 48->96->48, true = 64->128->64
};

static const std::vector<FasterNetPass> kPasses = {
    // Group 1: 8 x 48->96->48 FasterNet blocks
    {158, 75, 10385664u,       0u, 6292992u, false},
    {160, 76, 10397952u, 6292992u,       0u, false},
    {162, 77, 10410240u,       0u, 6292992u, false},
    {164, 78, 10422528u, 6292992u,       0u, false},
    {178, 85, 10592384u, 8555136u,       0u, false},
    {180, 86, 10604672u,       0u, 6292992u, false},
    {182, 87, 10616960u, 6292992u,       0u, false},
    {184, 88, 10629248u,       0u, 6292992u, false},
    // Group 2: 4 x 64->128->64 FasterNet blocks
    {168, 80, 10447360u, 6292992u, 8555136u, true},
    {170, 81, 10473856u, 8555136u, 6292992u, true},
    {172, 82, 10500352u, 6292992u, 8555136u, true},
    {174, 83, 10526848u, 8555136u, 6292992u, true},
};

static uint32_t initFp16Off(uint32_t origOff) {
    return 10657152u + 2u * (origOff - 10385664u);
}

static const char* kCommonHeader = R"HLSL(cbuffer CsTensorSizes : register(b1) { uint4 tensorSizes[92]; };
ByteAddressBuffer InitializerBuffer : register(t0);
RWByteAddressBuffer ScratchBuffer : register(u0);
RWByteAddressBuffer AmdExtD3DShaderIntrinsicsUAV : register(u0, space2147420894);

uint AmdExtOp(uint op, uint a, uint b) {
    uint prev;
    AmdExtD3DShaderIntrinsicsUAV.InterlockedCompareExchange(op, a, b, prev);
    return prev;
}

struct WM {
    uint r0, r1, r2, r3, r4, r5, r6, r7;
};

WM LoadWeightA(uint initFp16ByteOff) {
    uint h = AmdExtOp(0x50000029u, initFp16ByteOff, 32u);
    uint r = InitializerBuffer.Load(h);
    AmdExtOp(0x51000429u, r, 0u);
    WM m;
    m.r0 = AmdExtOp(0x52000029u, 0u, 0u);
    m.r1 = AmdExtOp(0x52000129u, 0u, 0u);
    m.r2 = AmdExtOp(0x52000229u, 0u, 0u);
    m.r3 = AmdExtOp(0x52000329u, 0u, 0u);
    m.r4 = AmdExtOp(0x52001029u, 0u, 0u);
    m.r5 = AmdExtOp(0x52001129u, 0u, 0u);
    m.r6 = AmdExtOp(0x52001229u, 0u, 0u);
    m.r7 = AmdExtOp(0x52001329u, 0u, 0u);
    return m;
}

WM LoadWeightA_s(uint initFp16ByteOff, uint strideBytes) {
    uint h = AmdExtOp(0x50000029u, initFp16ByteOff, strideBytes);
    uint r = InitializerBuffer.Load(h);
    AmdExtOp(0x51000429u, r, 0u);
    WM m;
    m.r0 = AmdExtOp(0x52000029u, 0u, 0u);
    m.r1 = AmdExtOp(0x52000129u, 0u, 0u);
    m.r2 = AmdExtOp(0x52000229u, 0u, 0u);
    m.r3 = AmdExtOp(0x52000329u, 0u, 0u);
    m.r4 = AmdExtOp(0x52001029u, 0u, 0u);
    m.r5 = AmdExtOp(0x52001129u, 0u, 0u);
    m.r6 = AmdExtOp(0x52001229u, 0u, 0u);
    m.r7 = AmdExtOp(0x52001329u, 0u, 0u);
    return m;
}

WM LoadScratchB(uint scrFp16ByteOff) {
    uint h = AmdExtOp(0x50000029u, scrFp16ByteOff, 32u);
    uint r = ScratchBuffer.Load(h);
    AmdExtOp(0x51009429u, r, 0u);
    WM m;
    m.r0 = AmdExtOp(0x52000029u, 0u, 0u);
    m.r1 = AmdExtOp(0x52000129u, 0u, 0u);
    m.r2 = AmdExtOp(0x52000229u, 0u, 0u);
    m.r3 = AmdExtOp(0x52000329u, 0u, 0u);
    m.r4 = AmdExtOp(0x52001029u, 0u, 0u);
    m.r5 = AmdExtOp(0x52001129u, 0u, 0u);
    m.r6 = AmdExtOp(0x52001229u, 0u, 0u);
    m.r7 = AmdExtOp(0x52001329u, 0u, 0u);
    return m;
}

WM LoadScratchB_s(uint scrFp16ByteOff, uint strideBytes) {
    uint h = AmdExtOp(0x50000029u, scrFp16ByteOff, strideBytes);
    uint r = ScratchBuffer.Load(h);
    AmdExtOp(0x51009429u, r, 0u);
    WM m;
    m.r0 = AmdExtOp(0x52000029u, 0u, 0u);
    m.r1 = AmdExtOp(0x52000129u, 0u, 0u);
    m.r2 = AmdExtOp(0x52000229u, 0u, 0u);
    m.r3 = AmdExtOp(0x52000329u, 0u, 0u);
    m.r4 = AmdExtOp(0x52001029u, 0u, 0u);
    m.r5 = AmdExtOp(0x52001129u, 0u, 0u);
    m.r6 = AmdExtOp(0x52001229u, 0u, 0u);
    m.r7 = AmdExtOp(0x52001329u, 0u, 0u);
    return m;
}

WM LoadBiasAcc(uint initBiasByteOff) {
    uint h = AmdExtOp(0x50000029u, initBiasByteOff, 0u);
    uint r = InitializerBuffer.Load(h);
    AmdExtOp(0x5100A629u, r, 0u);
    uint b0 = AmdExtOp(0x52000029u, 0u, 0u);
    uint b1 = AmdExtOp(0x52000129u, 0u, 0u);
    uint b2 = AmdExtOp(0x52000229u, 0u, 0u);
    uint b3 = AmdExtOp(0x52000329u, 0u, 0u);
    uint b4 = AmdExtOp(0x52001029u, 0u, 0u);
    uint b5 = AmdExtOp(0x52001129u, 0u, 0u);
    uint b6 = AmdExtOp(0x52001229u, 0u, 0u);
    uint b7 = AmdExtOp(0x52001329u, 0u, 0u);
    AmdExtOp(0x50000032u, b0, b1);
    AmdExtOp(0x50000132u, b2, b3);
    AmdExtOp(0x50001032u, b4, b5);
    AmdExtOp(0x50001132u, b6, b7);
    AmdExtOp(0x51002632u, 38u, 0u);
    WM m;
    m.r0 = AmdExtOp(0x52000032u, 0u, 0u);
    m.r1 = AmdExtOp(0x52000132u, 0u, 0u);
    m.r2 = AmdExtOp(0x52000232u, 0u, 0u);
    m.r3 = AmdExtOp(0x52000332u, 0u, 0u);
    m.r4 = AmdExtOp(0x52001032u, 0u, 0u);
    m.r5 = AmdExtOp(0x52001132u, 0u, 0u);
    m.r6 = AmdExtOp(0x52001232u, 0u, 0u);
    m.r7 = AmdExtOp(0x52001332u, 0u, 0u);
    return m;
}

WM WmmaAcc(WM a, WM b, WM c) {
    AmdExtOp(0x50010028u, a.r0, a.r1);
    AmdExtOp(0x50010128u, a.r2, a.r3);
    AmdExtOp(0x50011028u, a.r4, a.r5);
    AmdExtOp(0x50011128u, a.r6, a.r7);
    AmdExtOp(0x50020028u, b.r0, b.r1);
    AmdExtOp(0x50020128u, b.r2, b.r3);
    AmdExtOp(0x50021028u, b.r4, b.r5);
    AmdExtOp(0x50021128u, b.r6, b.r7);
    AmdExtOp(0x50030028u, c.r0, c.r1);
    AmdExtOp(0x50030128u, c.r2, c.r3);
    AmdExtOp(0x50031028u, c.r4, c.r5);
    AmdExtOp(0x50031128u, c.r6, c.r7);
    AmdExtOp(0x51000528u, 0u, 0u);
    WM o;
    o.r0 = AmdExtOp(0x52000028u, 0u, 0u);
    o.r1 = AmdExtOp(0x52000128u, 0u, 0u);
    o.r2 = AmdExtOp(0x52000228u, 0u, 0u);
    o.r3 = AmdExtOp(0x52000328u, 0u, 0u);
    o.r4 = AmdExtOp(0x52001028u, 0u, 0u);
    o.r5 = AmdExtOp(0x52001128u, 0u, 0u);
    o.r6 = AmdExtOp(0x52001228u, 0u, 0u);
    o.r7 = AmdExtOp(0x52001328u, 0u, 0u);
    return o;
}

WM AccToB(WM c) {
    AmdExtOp(0x50000032u, c.r0, c.r1);
    AmdExtOp(0x50000132u, c.r2, c.r3);
    AmdExtOp(0x50001032u, c.r4, c.r5);
    AmdExtOp(0x50001132u, c.r6, c.r7);
    AmdExtOp(0x51002632u, 20u, 1u);
    WM o;
    o.r0 = AmdExtOp(0x52000032u, 0u, 0u);
    o.r1 = AmdExtOp(0x52000132u, 0u, 0u);
    o.r2 = AmdExtOp(0x52000232u, 0u, 0u);
    o.r3 = AmdExtOp(0x52000332u, 0u, 0u);
    o.r4 = AmdExtOp(0x52001032u, 0u, 0u);
    o.r5 = AmdExtOp(0x52001132u, 0u, 0u);
    o.r6 = AmdExtOp(0x52001232u, 0u, 0u);
    o.r7 = AmdExtOp(0x52001332u, 0u, 0u);
    return o;
}

WM BToAcc(WM b) {
    AmdExtOp(0x50000032u, b.r0, b.r1);
    AmdExtOp(0x50000132u, b.r2, b.r3);
    AmdExtOp(0x50001032u, b.r4, b.r5);
    AmdExtOp(0x50001132u, b.r6, b.r7);
    AmdExtOp(0x51001432u, 38u, 0u);
    WM o;
    o.r0 = AmdExtOp(0x52000032u, 0u, 0u);
    o.r1 = AmdExtOp(0x52000132u, 0u, 0u);
    o.r2 = AmdExtOp(0x52000232u, 0u, 0u);
    o.r3 = AmdExtOp(0x52000332u, 0u, 0u);
    o.r4 = AmdExtOp(0x52001032u, 0u, 0u);
    o.r5 = AmdExtOp(0x52001132u, 0u, 0u);
    o.r6 = AmdExtOp(0x52001232u, 0u, 0u);
    o.r7 = AmdExtOp(0x52001332u, 0u, 0u);
    return o;
}

WM ReluAcc(WM c) {
    WM o;
    o.r0 = asuint(max(asfloat(c.r0), 0.0f));
    o.r1 = asuint(max(asfloat(c.r1), 0.0f));
    o.r2 = asuint(max(asfloat(c.r2), 0.0f));
    o.r3 = asuint(max(asfloat(c.r3), 0.0f));
    o.r4 = asuint(max(asfloat(c.r4), 0.0f));
    o.r5 = asuint(max(asfloat(c.r5), 0.0f));
    o.r6 = asuint(max(asfloat(c.r6), 0.0f));
    o.r7 = asuint(max(asfloat(c.r7), 0.0f));
    return o;
}

WM AddAcc(WM a, WM b) {
    WM o;
    o.r0 = asuint(asfloat(a.r0) + asfloat(b.r0));
    o.r1 = asuint(asfloat(a.r1) + asfloat(b.r1));
    o.r2 = asuint(asfloat(a.r2) + asfloat(b.r2));
    o.r3 = asuint(asfloat(a.r3) + asfloat(b.r3));
    o.r4 = asuint(asfloat(a.r4) + asfloat(b.r4));
    o.r5 = asuint(asfloat(a.r5) + asfloat(b.r5));
    o.r6 = asuint(asfloat(a.r6) + asfloat(b.r6));
    o.r7 = asuint(asfloat(a.r7) + asfloat(b.r7));
    return o;
}

WM MaskZeroAcc(WM c, bool oob) {
    WM o;
    o.r0 = oob ? 0u : c.r0;
    o.r1 = oob ? 0u : c.r1;
    o.r2 = oob ? 0u : c.r2;
    o.r3 = oob ? 0u : c.r3;
    o.r4 = oob ? 0u : c.r4;
    o.r5 = oob ? 0u : c.r5;
    o.r6 = oob ? 0u : c.r6;
    o.r7 = oob ? 0u : c.r7;
    return o;
}

void StoreScratchB(uint scrFp16ByteOff, WM b) {
    uint h = AmdExtOp(0x5000002Au, scrFp16ByteOff, 32u);
    uint r = ScratchBuffer.Load(h);
    AmdExtOp(0x5100002Au, b.r0, b.r1);
    AmdExtOp(0x5100012Au, b.r2, b.r3);
    AmdExtOp(0x5100102Au, b.r4, b.r5);
    AmdExtOp(0x5100112Au, b.r6, b.r7);
    AmdExtOp(0x5200942Au, r, 0u);
}

void StoreScratchB_s(uint scrFp16ByteOff, uint strideBytes, WM b) {
    uint h = AmdExtOp(0x5000002Au, scrFp16ByteOff, strideBytes);
    uint r = ScratchBuffer.Load(h);
    AmdExtOp(0x5100002Au, b.r0, b.r1);
    AmdExtOp(0x5100012Au, b.r2, b.r3);
    AmdExtOp(0x5100102Au, b.r4, b.r5);
    AmdExtOp(0x5100112Au, b.r6, b.r7);
    AmdExtOp(0x5200942Au, r, 0u);
}

uint ScrFp16(uint origOff) {
    return 58397248u + (origOff << 1u);
}
)HLSL";

static std::string gen48(const FasterNetPass& p, bool cacheX, bool twoWay) {
    std::ostringstream os;
    os << "// Zero-alloca RDNA 3 FP16 WMMA FasterNet 48->96->48 shader (cacheX=" << cacheX << " twoWay=" << twoWay << ") for mlfi_4k_pass" << p.passId << "\n";
    os << kCommonHeader << "\n";
    os << "[numthreads(32, 1, 1)]\n";
    os << "void mlfi_4k_pass" << p.passId << "(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x;\n";
    os << "    uint gy = _gid.y;\n";
    os << "    uint gtid = _gtid.x;\n";
    os << "    uint xBase = gx << 8u;\n";
    os << "    uint row0 = 7712u * gy + xBase;\n";
    os << "    uint row1 = row0 + 7712u;\n";
    os << "    uint row2 = row1 + 7712u;\n";
    os << "    uint centerOff = row1 + 16u;\n";
    os << "    uint inCenter = centerOff + " << p.inBase << "u;\n\n";

    os << "    // Stage 1: Partial Conv3x3 (16ch -> 16ch)\n";
    os << "    WM p0 = LoadBiasAcc(" << (p.W0 + 2304u) << "u);\n";
    if (cacheX) os << "    WM x0;\n";
    const char* rows[3] = {"row0", "row1", "row2"};
    const uint32_t dxs[3] = {0u, 16u, 32u};
    for (int dy = 0; dy < 3; ++dy) {
        for (int dx = 0; dx < 3; ++dx) {
            int tap = dy * 3 + dx;
            uint32_t wOff = initFp16Off(p.W0 + tap * 256u);
            if (cacheX && dy == 1 && dx == 1) {
                os << "    x0 = LoadScratchB(ScrFp16(inCenter));\n";
                os << "    p0 = WmmaAcc(LoadWeightA(" << wOff << "u), x0, p0);\n";
            } else {
                os << "    p0 = WmmaAcc(LoadWeightA(" << wOff << "u), LoadScratchB(ScrFp16("
                   << rows[dy] << " + " << (p.inBase + dxs[dx]) << "u)), p0);\n";
            }
        }
    }
    os << "    WM y0 = AccToB(p0);\n";
    os << "    WM y1 = LoadScratchB(ScrFp16(inCenter + 2097664u));\n";
    os << "    WM y2 = LoadScratchB(ScrFp16(inCenter + 4195328u));\n\n";

    for (int c = 0; c < 3; ++c) {
        os << "    WM out" << c << " = LoadBiasAcc(" << (p.W0 + 12032u + c * 64u) << "u);\n";
    }
    if (twoWay) {
        os << "    // Stage 2+3 Fused (2-way oc pipelined)\n";
        for (int oc = 0; oc < 6; oc += 2) {
            os << "    {\n";
            os << "        WM h0 = LoadBiasAcc(" << (p.W0 + 7040u + oc * 64u) << "u);\n";
            os << "        WM h1 = LoadBiasAcc(" << (p.W0 + 7040u + (oc + 1) * 64u) << "u);\n";
            for (int ic = 0; ic < 3; ++ic) {
                uint32_t w1a = initFp16Off(p.W0 + 2432u + oc * 768u + ic * 256u);
                uint32_t w1b = initFp16Off(p.W0 + 2432u + (oc + 1) * 768u + ic * 256u);
                os << "        h0 = WmmaAcc(LoadWeightA(" << w1a << "u), y" << ic << ", h0);\n";
                os << "        h1 = WmmaAcc(LoadWeightA(" << w1b << "u), y" << ic << ", h1);\n";
            }
            os << "        WM m0 = AccToB(ReluAcc(h0));\n";
            os << "        WM m1 = AccToB(ReluAcc(h1));\n";
            for (int o2 = 0; o2 < 3; ++o2) {
                uint32_t w2a = initFp16Off(p.W0 + 7424u + o2 * 1536u + oc * 256u);
                uint32_t w2b = initFp16Off(p.W0 + 7424u + o2 * 1536u + (oc + 1) * 256u);
                os << "        out" << o2 << " = WmmaAcc(LoadWeightA(" << w2a << "u), m0, out" << o2 << ");\n";
                os << "        out" << o2 << " = WmmaAcc(LoadWeightA(" << w2b << "u), m1, out" << o2 << ");\n";
            }
            os << "    }\n";
        }
    } else {
        os << "    // Stage 2+3 Fused (1-way min-VGPR)\n";
        for (int oc = 0; oc < 6; ++oc) {
            os << "    {\n";
            os << "        WM h = LoadBiasAcc(" << (p.W0 + 7040u + oc * 64u) << "u);\n";
            for (int ic = 0; ic < 3; ++ic) {
                uint32_t w1Off = initFp16Off(p.W0 + 2432u + oc * 768u + ic * 256u);
                os << "        h = WmmaAcc(LoadWeightA(" << w1Off << "u), y" << ic << ", h);\n";
            }
            os << "        WM m = AccToB(ReluAcc(h));\n";
            for (int o2 = 0; o2 < 3; ++o2) {
                uint32_t w2Off = initFp16Off(p.W0 + 7424u + o2 * 1536u + oc * 256u);
                os << "        out" << o2 << " = WmmaAcc(LoadWeightA(" << w2Off << "u), m, out" << o2 << ");\n";
            }
            os << "    }\n";
        }
    }

    os << "\n    // Stage 4: Residual add + OOB zero + Store\n";
    os << "    uint4 tsz = tensorSizes[" << p.cbIdx << "u];\n";
    os << "    bool oob = (((gtid & 15u) | (gx << 4u)) >= tsz.x) || (gy >= tsz.y);\n";
    if (!cacheX) os << "    WM x0 = LoadScratchB(ScrFp16(inCenter));\n";
    os << "    out0 = MaskZeroAcc(AddAcc(out0, BToAcc(x0)), oob);\n";
    os << "    out1 = MaskZeroAcc(AddAcc(out1, BToAcc(y1)), oob);\n";
    os << "    out2 = MaskZeroAcc(AddAcc(out2, BToAcc(y2)), oob);\n";
    os << "    uint outCenter = centerOff + " << p.outBase << "u;\n";
    os << "    StoreScratchB(ScrFp16(outCenter), AccToB(out0));\n";
    os << "    StoreScratchB(ScrFp16(outCenter + 2097664u), AccToB(out1));\n";
    os << "    StoreScratchB(ScrFp16(outCenter + 4195328u), AccToB(out2));\n";
    os << "}\n";
    return os.str();
}

static void emitFasterNet64Body(std::ostringstream& os, uint32_t W0, uint32_t inBase, bool cacheX, bool twoWay) {
    os << "    uint xBase = gx << 8u;\n";
    os << "    uint row0 = 4128u * gy + xBase;\n";
    os << "    uint row1 = row0 + 4128u;\n";
    os << "    uint row2 = row1 + 4128u;\n";
    os << "    uint centerOff = row1 + 16u;\n";
    os << "    uint inCenter = centerOff + " << inBase << "u;\n\n";

    os << "    // Stage 1: Partial Conv3x3 (32ch -> 32ch, each input tile loaded ONCE for p0 & p1)\n";
    os << "    WM p0 = LoadBiasAcc(" << (W0 + 9216u) << "u);\n";
    os << "    WM p1 = LoadBiasAcc(" << (W0 + 9280u) << "u);\n";
    if (cacheX) os << "    WM x0, x1;\n";
    const char* rows[3] = {"row0", "row1", "row2"};
    const uint32_t dxs[3] = {0u, 16u, 32u};
    for (int dy = 0; dy < 3; ++dy) {
        for (int dx = 0; dx < 3; ++dx) {
            int tap = dy * 3 + dx;
            for (int ib = 0; ib < 2; ++ib) {
                uint32_t scrAdd = inBase + ib * 565536u + dxs[dx];
                uint32_t w00 = initFp16Off(W0 + (0 * 18 + ib * 9 + tap) * 256u);
                uint32_t w10 = initFp16Off(W0 + (1 * 18 + ib * 9 + tap) * 256u);
                if (cacheX && dy == 1 && dx == 1) {
                    os << "    x" << ib << " = LoadScratchB(ScrFp16(inCenter + " << (ib * 565536u) << "u));\n";
                    os << "    p0 = WmmaAcc(LoadWeightA(" << w00 << "u), x" << ib << ", p0);\n";
                    os << "    p1 = WmmaAcc(LoadWeightA(" << w10 << "u), x" << ib << ", p1);\n";
                } else {
                    os << "    {\n";
                    os << "        WM t = LoadScratchB(ScrFp16(" << rows[dy] << " + " << scrAdd << "u));\n";
                    os << "        p0 = WmmaAcc(LoadWeightA(" << w00 << "u), t, p0);\n";
                    os << "        p1 = WmmaAcc(LoadWeightA(" << w10 << "u), t, p1);\n";
                    os << "    }\n";
                }
            }
        }
    }
    os << "    WM y0 = AccToB(p0);\n";
    os << "    WM y1 = AccToB(p1);\n";
    os << "    WM y2 = LoadScratchB(ScrFp16(inCenter + 1131072u));\n";
    os << "    WM y3 = LoadScratchB(ScrFp16(inCenter + 1696608u));\n\n";

    for (int c = 0; c < 4; ++c) {
        os << "    WM out" << c << " = LoadBiasAcc(" << (W0 + 26240u + c * 64u) << "u);\n";
    }
    if (twoWay) {
        os << "    // Stage 2+3 Fused (2-way oc pipelined)\n";
        for (int oc = 0; oc < 8; oc += 2) {
            os << "    {\n";
            os << "        WM h0 = LoadBiasAcc(" << (W0 + 17536u + oc * 64u) << "u);\n";
            os << "        WM h1 = LoadBiasAcc(" << (W0 + 17536u + (oc + 1) * 64u) << "u);\n";
            for (int ic = 0; ic < 4; ++ic) {
                uint32_t w1a = initFp16Off(W0 + 9344u + oc * 1024u + ic * 256u);
                uint32_t w1b = initFp16Off(W0 + 9344u + (oc + 1) * 1024u + ic * 256u);
                os << "        h0 = WmmaAcc(LoadWeightA(" << w1a << "u), y" << ic << ", h0);\n";
                os << "        h1 = WmmaAcc(LoadWeightA(" << w1b << "u), y" << ic << ", h1);\n";
            }
            os << "        WM m0 = AccToB(ReluAcc(h0));\n";
            os << "        WM m1 = AccToB(ReluAcc(h1));\n";
            for (int o2 = 0; o2 < 4; ++o2) {
                uint32_t w2a = initFp16Off(W0 + 18048u + o2 * 2048u + oc * 256u);
                uint32_t w2b = initFp16Off(W0 + 18048u + o2 * 2048u + (oc + 1) * 256u);
                os << "        out" << o2 << " = WmmaAcc(LoadWeightA(" << w2a << "u), m0, out" << o2 << ");\n";
                os << "        out" << o2 << " = WmmaAcc(LoadWeightA(" << w2b << "u), m1, out" << o2 << ");\n";
            }
            os << "    }\n";
        }
    } else {
        os << "    // Stage 2+3 Fused (1-way min-VGPR)\n";
        for (int oc = 0; oc < 8; ++oc) {
            os << "    {\n";
            os << "        WM h = LoadBiasAcc(" << (W0 + 17536u + oc * 64u) << "u);\n";
            for (int ic = 0; ic < 4; ++ic) {
                uint32_t w1Off = initFp16Off(W0 + 9344u + oc * 1024u + ic * 256u);
                os << "        h = WmmaAcc(LoadWeightA(" << w1Off << "u), y" << ic << ", h);\n";
            }
            os << "        WM m = AccToB(ReluAcc(h));\n";
            for (int o2 = 0; o2 < 4; ++o2) {
                uint32_t w2Off = initFp16Off(W0 + 18048u + o2 * 2048u + oc * 256u);
                os << "        out" << o2 << " = WmmaAcc(LoadWeightA(" << w2Off << "u), m, out" << o2 << ");\n";
            }
            os << "    }\n";
        }
    }
    os << "\n    // Residual add\n";
    if (!cacheX) {
        os << "    WM x0 = LoadScratchB(ScrFp16(inCenter));\n";
        os << "    WM x1 = LoadScratchB(ScrFp16(inCenter + 565536u));\n";
    }
    os << "    out0 = AddAcc(out0, BToAcc(x0));\n";
    os << "    out1 = AddAcc(out1, BToAcc(x1));\n";
    os << "    out2 = AddAcc(out2, BToAcc(y2));\n";
    os << "    out3 = AddAcc(out3, BToAcc(y3));\n";
}

static std::string gen64(const FasterNetPass& p, bool cacheX, bool twoWay) {
    std::ostringstream os;
    os << "// Zero-alloca RDNA 3 FP16 WMMA FasterNet 64->128->64 shader (cacheX=" << cacheX << " twoWay=" << twoWay << ") for mlfi_4k_pass" << p.passId << "\n";
    os << kCommonHeader << "\n";
    os << "[numthreads(32, 1, 1)]\n";
    os << "void mlfi_4k_pass" << p.passId << "(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x;\n";
    os << "    uint gy = _gid.y;\n";
    os << "    uint gtid = _gtid.x;\n";
    emitFasterNet64Body(os, p.W0, p.inBase, cacheX, twoWay);
    os << "    uint4 tsz = tensorSizes[" << p.cbIdx << "u];\n";
    os << "    bool oob = (((gtid & 15u) | (gx << 4u)) >= tsz.x) || (gy >= tsz.y);\n";
    os << "    out0 = MaskZeroAcc(out0, oob);\n";
    os << "    out1 = MaskZeroAcc(out1, oob);\n";
    os << "    out2 = MaskZeroAcc(out2, oob);\n";
    os << "    out3 = MaskZeroAcc(out3, oob);\n";
    os << "    uint outCenter = centerOff + " << p.outBase << "u;\n";
    os << "    StoreScratchB(ScrFp16(outCenter), AccToB(out0));\n";
    os << "    StoreScratchB(ScrFp16(outCenter + 565536u), AccToB(out1));\n";
    os << "    StoreScratchB(ScrFp16(outCenter + 1131072u), AccToB(out2));\n";
    os << "    StoreScratchB(ScrFp16(outCenter + 1696608u), AccToB(out3));\n";
    os << "}\n";
    return os.str();
}

static std::string gen176(bool cacheX, bool twoWay) {
    std::ostringstream os;
    os << "// Zero-alloca streaming RDNA 3 FP16 WMMA FasterNet 64->128->64 + 2x2 Upsample + Skip shader for mlfi_4k_pass176\n";
    os << kCommonHeader << "\n";
    os << "[numthreads(32, 1, 1)]\n";
    os << "void mlfi_4k_pass176(uint3 _gid : SV_GroupID, uint3 _tid : SV_DispatchThreadID, uint3 _gtid : SV_GroupThreadID) {\n";
    os << "    uint gx = _gid.x;\n";
    os << "    uint gy = _gid.y;\n";
    os << "    uint gtid = _gtid.x;\n";
    emitFasterNet64Body(os, 10553344u, 6292992u, cacheX, twoWay);
    os << "\n    // Convert FasterNet output to FP16 B for Upsample\n";
    os << "    WM z0 = AccToB(out0);\n";
    os << "    WM z1 = AccToB(out1);\n";
    os << "    WM z2 = AccToB(out2);\n";
    os << "    WM z3 = AccToB(out3);\n\n";
    os << "    // Part B: 1-tile-at-a-time min-VGPR Streaming 2x2 Upsample + Encoder Skip + OOB Zero + Store\n";
    os << "    uint4 tsz = tensorSizes[84u];\n";
    os << "    uint uxBase = (gx << 5u);\n";
    os << "    uint uyBase = (gy << 1u);\n";
    os << "    uint xEven = ((gtid << 1u) & 30u) | uxBase;\n";
    os << "    uint xOdd  = xEven | 1u;\n";
    os << "    uint uy0   = uyBase | 1u;\n";
    os << "    uint uy1   = uy0 + 1u;\n";
    os << "    uint col0  = (gx << 9u) | 16u;\n";
    os << "    uint col1  = col0 + 16u;\n";
    os << "    uint r00   = 7712u * uy0 + col0;\n";
    os << "    uint r01   = 7712u * uy1 + col0;\n";
    os << "    uint r10   = 7712u * uy0 + col1;\n";
    os << "    uint r11   = 7712u * uy1 + col1;\n";
    os << "    bool oob00 = (xEven >= tsz.x) || (uyBase >= tsz.y);\n";
    os << "    bool oob01 = (xEven >= tsz.x) || (uy0 >= tsz.y);\n";
    os << "    bool oob10 = (xOdd  >= tsz.x) || (uyBase >= tsz.y);\n";
    os << "    bool oob11 = (xOdd  >= tsz.x) || (uy0 >= tsz.y);\n\n";

    const char* rNames[2][2] = {{"r00", "r01"}, {"r10", "r11"}};
    const char* oobNames[2][2] = {{"oob00", "oob01"}, {"oob10", "oob11"}};
    for (int pl = 0; pl < 3; ++pl) {
        uint32_t bOff = 10592128u + pl * 64u;
        uint32_t plOff = pl * 2097664u;
        os << "    // Plane " << pl << "\n";
        os << "    {\n";
        os << "        WM bp = LoadBiasAcc(" << bOff << "u);\n";
        for (int px = 0; px < 2; ++px) {
            for (int py = 0; py < 2; ++py) {
                os << "        {\n";
                os << "            WM a = bp;\n";
                for (int ic = 0; ic < 4; ++ic) {
                    uint32_t w = initFp16Off(10579840u + py * 6144u + px * 3072u + pl * 1024u + ic * 16u);
                    os << "            a = WmmaAcc(LoadWeightA_s(" << w << "u, 128u), z" << ic << ", a);\n";
                }
                os << "            WM sk = LoadScratchB_s(ScrFp16(" << rNames[px][py] << " + " << plOff << "u), 64u);\n";
                os << "            a = MaskZeroAcc(AddAcc(a, BToAcc(sk)), " << oobNames[px][py] << ");\n";
                os << "            StoreScratchB_s(ScrFp16(" << rNames[px][py] << " + " << (plOff + 8555136u) << "u), 64u, AccToB(a));\n";
                os << "        }\n";
            }
        }
        os << "    }\n";
    }
    os << "}\n";
    return os.str();
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "Usage: %s <out_island_dir> [mode48=1] [mode64=4]\n", argv[0]);
        return 1;
    }
    std::string outDir = argv[1];
    if (!outDir.empty() && outDir.back() != '\\' && outDir.back() != '/') outDir.push_back('/');
    // mode: 1 = 1-way no-cache (baseline), 2 = 2-way + cacheX, 3 = 1-way + cacheX, 4 = 2-way no-cache
    int mode48 = (argc > 2) ? atoi(argv[2]) : 1;
    int mode64 = (argc > 3) ? atoi(argv[3]) : 4;
    auto parseMode = [](int m, bool& cx, bool& tw) {
        cx = (m == 2 || m == 3);
        tw = (m == 2 || m == 4);
    };
    bool cx48=false, tw48=false, cx64=false, tw64=false;
    parseMode(mode48, cx48, tw48);
    parseMode(mode64, cx64, tw64);
    for (const auto& p : kPasses) {
        std::string code = p.is64 ? gen64(p, cx64, tw64) : gen48(p, cx48, tw48);
        std::string path = outDir + "mlfi_4k_pass" + std::to_string(p.passId) + "_fp16.hlsl";
        std::ofstream f(path, std::ios::binary);
        if (!f) { std::fprintf(stderr, "Failed to write %s\n", path.c_str()); return 1; }
        f.write(code.data(), code.size());
    }
    {
        std::string code = gen176(cx64, tw64);
        std::string path = outDir + "mlfi_4k_pass176_fp16.hlsl";
        std::ofstream f(path, std::ios::binary);
        if (!f) { std::fprintf(stderr, "Failed to write %s\n", path.c_str()); return 1; }
        f.write(code.data(), code.size());
    }
    std::printf("Generated 13 shaders (mode48=%d [cx=%d tw=%d], mode64=%d [cx=%d tw=%d])!\n",
        mode48, (int)cx48, (int)tw48, mode64, (int)cx64, (int)tw64);
    return 0;
}

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

// Upgrades all 65 decompiled RDNA 2 shaders from 72 ds_bpermute/WMMA -> 4 ds_bpermute/WMMA:
// - SwmLoadA_Init(byteOff, stride, lane) returns (byteOff, stride) without loading or bpermuting A!
// - SwmMulAccum directly loads A rows (mBase + 0..7) via 16-byte Load4 (half-wave uniform L0 broadcast, ZERO bpermute!)
// - B only exchanges its opposite half via ONE 4-dword WaveReadLaneAt(mine, wbase + (lane ^ 16u)) (4 bpermutes instead of 8!)
// - Dual FP16x2 FMA accumulators (acc0, acc1) hide 4-cycle v_pk_fma_f16 latency!

static const char* kOldLoadA = R"HLSL(SWM SwmLoadA_Init(uint byteOff, uint stride, uint lane) {
    uint addr = byteOff + (lane & 15u) * stride + (lane >> 4u) * 16u;
    uint4 v = InitializerBuffer.Load4(addr);
    return SwmMake(v.x, v.y, v.z, v.w, 0u, 0u, 0u, 0u);
})HLSL";

static const char* kNewLoadA = R"HLSL(SWM SwmLoadA_Init(uint byteOff, uint stride, uint lane) {
    return SwmMake(byteOff, stride, 0u, 0u, 0u, 0u, 0u, 0u);
})HLSL";

static const char* kOldDotAndMulStart = "float SwmDot16H2(uint4 aLo, uint4 aHi,";
static const char* kOldMulEnd = "#endif\n}";

static const char* kNewDotAndMul = R"HLSL(float SwmDot16Acc(uint4 aLo, uint4 aHi,
                  float16_t2 b0, float16_t2 b1, float16_t2 b2, float16_t2 b3,
                  float16_t2 b4, float16_t2 b5, float16_t2 b6, float16_t2 b7, float acc) {
    float s0 = dot2add(SwmUnpackH2(aLo.x), b0, acc);
    float s1 = dot2add(SwmUnpackH2(aLo.y), b1, 0.0f);
    s0 = dot2add(SwmUnpackH2(aLo.z), b2, s0);
    s1 = dot2add(SwmUnpackH2(aLo.w), b3, s1);
    s0 = dot2add(SwmUnpackH2(aHi.x), b4, s0);
    s1 = dot2add(SwmUnpackH2(aHi.y), b5, s1);
    s0 = dot2add(SwmUnpackH2(aHi.z), b6, s0);
    s1 = dot2add(SwmUnpackH2(aHi.w), b7, s1);
    return s0 + s1;
}

SWM SwmMulAccum(SWM aM, SWM bM, SWM c, uint lane, uint wbase) {
    uint mBase = (lane >> 4u) * 8u;
    uint wBase = aM.r0 + mBase * aM.r1;
    uint wStr  = aM.r1;
    uint4 mine  = uint4(bM.r0, bM.r1, bM.r2, bM.r3);
    uint4 other = WaveReadLaneAt(mine, wbase + (lane ^ 16u));
    bool isLo   = (lane < 16u);
    uint4 bLo   = isLo ? mine : other;
    uint4 bHi   = isLo ? other : mine;
    float16_t2 b0 = SwmUnpackH2(bLo.x); float16_t2 b1 = SwmUnpackH2(bLo.y);
    float16_t2 b2 = SwmUnpackH2(bLo.z); float16_t2 b3 = SwmUnpackH2(bLo.w);
    float16_t2 b4 = SwmUnpackH2(bHi.x); float16_t2 b5 = SwmUnpackH2(bHi.y);
    float16_t2 b6 = SwmUnpackH2(bHi.z); float16_t2 b7 = SwmUnpackH2(bHi.w);
#ifdef SWM_COMPACT_LOOP
    SWM o = c;
    [loop] for (uint r = 0u; r < 8u; ++r) {
        uint rowOff = wBase + r * wStr;
        float s = SwmDot16Acc(InitializerBuffer.Load4(rowOff), InitializerBuffer.Load4(rowOff + 16u), b0, b1, b2, b3, b4, b5, b6, b7, asfloat(SwmGetElem(o, r)));
        o = SwmSetElem(o, r, asuint(s));
    }
    return o;
#else
    float s0 = SwmDot16Acc(InitializerBuffer.Load4(wBase + 0u * wStr), InitializerBuffer.Load4(wBase + 0u * wStr + 16u), b0, b1, b2, b3, b4, b5, b6, b7, asfloat(c.r0));
    float s1 = SwmDot16Acc(InitializerBuffer.Load4(wBase + 1u * wStr), InitializerBuffer.Load4(wBase + 1u * wStr + 16u), b0, b1, b2, b3, b4, b5, b6, b7, asfloat(c.r1));
    float s2 = SwmDot16Acc(InitializerBuffer.Load4(wBase + 2u * wStr), InitializerBuffer.Load4(wBase + 2u * wStr + 16u), b0, b1, b2, b3, b4, b5, b6, b7, asfloat(c.r2));
    float s3 = SwmDot16Acc(InitializerBuffer.Load4(wBase + 3u * wStr), InitializerBuffer.Load4(wBase + 3u * wStr + 16u), b0, b1, b2, b3, b4, b5, b6, b7, asfloat(c.r3));
    float s4 = SwmDot16Acc(InitializerBuffer.Load4(wBase + 4u * wStr), InitializerBuffer.Load4(wBase + 4u * wStr + 16u), b0, b1, b2, b3, b4, b5, b6, b7, asfloat(c.r4));
    float s5 = SwmDot16Acc(InitializerBuffer.Load4(wBase + 5u * wStr), InitializerBuffer.Load4(wBase + 5u * wStr + 16u), b0, b1, b2, b3, b4, b5, b6, b7, asfloat(c.r5));
    float s6 = SwmDot16Acc(InitializerBuffer.Load4(wBase + 6u * wStr), InitializerBuffer.Load4(wBase + 6u * wStr + 16u), b0, b1, b2, b3, b4, b5, b6, b7, asfloat(c.r6));
    float s7 = SwmDot16Acc(InitializerBuffer.Load4(wBase + 7u * wStr), InitializerBuffer.Load4(wBase + 7u * wStr + 16u), b0, b1, b2, b3, b4, b5, b6, b7, asfloat(c.r7));
    return SwmMake(asuint(s0), asuint(s1), asuint(s2), asuint(s3), asuint(s4), asuint(s5), asuint(s6), asuint(s7));
#endif
})HLSL";

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <rdna2_raw_dir> <rdna2_out_dir>\n", argv[0]);
        return 1;
    }
    std::string bakDir = argv[1];
    std::string outDir = argv[2];
    if (!bakDir.empty() && bakDir.back() != '\\' && bakDir.back() != '/') bakDir.push_back('/');
    if (!outDir.empty() && outDir.back() != '\\' && outDir.back() != '/') outDir.push_back('/');
    static const int kDecompPasses[] = {
        2,4,6,8,10,12,14,16,20,22,24,26,29,32,35,38,41,44,47,50,52,57,59,61,
        63,65,67,69,71,73,75,77,79,81,86,88,90,92,94,96,98,100,102,104,106,108,
        110,115,117,119,121,124,127,130,133,136,139,142,145,147,154,156,166,186,188
    };

    int ok = 0;
    for (int pn : kDecompPasses) {
        std::string fname = "mlfi_4k_pass" + std::to_string(pn) + "_rdna2.hlsl";
        std::ifstream f(bakDir + fname, std::ios::binary);
        if (!f) { fprintf(stderr, "Missing %s\n", fname.c_str()); return 1; }
        std::string s((std::istreambuf_iterator<char>(f)), {});

        // Normalize CRLF -> LF for matching
        std::string norm;
        norm.reserve(s.size());
        for (char c : s) if (c != '\r') norm.push_back(c);

        size_t p1 = norm.find(kOldLoadA);
        if (p1 == std::string::npos) {
            fprintf(stderr, "SwmLoadA_Init not found in pass%d\n", pn);
            return 1;
        }
        norm.replace(p1, strlen(kOldLoadA), kNewLoadA);

        size_t p2 = norm.find(kOldDotAndMulStart);
        size_t p3 = norm.find(kOldMulEnd, p2);
        if (p2 == std::string::npos || p3 == std::string::npos) {
            fprintf(stderr, "SwmMulAccum not found in pass%d\n", pn);
            return 1;
        }
        norm.replace(p2, (p3 + strlen(kOldMulEnd)) - p2, kNewDotAndMul);

        std::ofstream of(outDir + fname, std::ios::binary);
        of.write(norm.data(), norm.size());
        ok++;
    }
    printf("Patched %d decompiled RDNA 2 shaders with Zero-A-bpermute Dual-Accum SwmMulAccum!\n", ok);
    return 0;
}

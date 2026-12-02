#pragma once
// Shared RDNA 2 Experimental INT8 (DP4A / dot4add_i8packed) Weight + Scale Arena Layout.
// Included by BOTH:
//   - src/wrapper.cpp (CPU FP16 -> INT8 per-row quantization inside ffxCreateContext)
//   - tools/gen_rdna2_fasternet.cpp --int8 (HLSL generator)
//   - tools/gen_rdna2_conv.cpp --int8 (HLSL generator)
// Guarantees 100% bit-exact offset agreement between CPU quantization and GPU shaders.

#include <cstdint>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <vector>

namespace rdna2_int8 {

static constexpr uint32_t ORIG_INIT_SIZE      = 10657152u;
static constexpr uint32_t FP16_ISLAND_START   = 10657152u;
static constexpr uint32_t FP16_ISLAND_ORIG    = 10385664u;
static constexpr uint32_t EXTRA_FP16_SIZE     = 524288u;
static constexpr uint32_t BASE_NEW_INIT_SIZE  = ORIG_INIT_SIZE + EXTRA_FP16_SIZE; // 11,181,440 B
static constexpr uint32_t INT8_ARENA_BASE     = 11181568u; // 256-byte aligned right after FP16 island

static constexpr uint32_t initFp16Off(uint32_t origOff) {
    return FP16_ISLAND_START + 2u * (origOff - FP16_ISLAND_ORIG);
}

enum TensorKind : uint32_t {
    KIND_TILED_16x16    = 0, // numGroups sequential scale-groups, each tilesPerGroup x 512B FP16 tiles -> 256B INT8 tiles
    KIND_UPSAMPLE_2x2   = 1, // numOc x (numIc x 4 subpixel) strided FP16 -> reordered (oc, sub, ic) 256B INT8 tiles
    KIND_PASS176_STAGE4 = 2, // pass176 Stage 4: 4 sub x 3 pl x 16 rows x 64 contiguous FP16 -> (sub, pl, ic) 256B INT8 tiles
};

struct TensorSpec {
    int        passId;
    int        stage;        // 0 for conv passes, 1..4 for FasterNet stages
    TensorKind kind;
    uint32_t   srcFp16Off;
    uint32_t   numGroups;     // number of 16-row scale groups (each scale group = 64 B FP32 scales)
    uint32_t   tilesPerGroup; // number of 16x16 tiles per scale group (each INT8 tile = 256 B)
    uint32_t   numOc;         // used by KIND_UPSAMPLE_2x2 (numGroups == numOc * 4, tilesPerGroup == numIc)
};

struct TensorLayout {
    TensorSpec spec;
    uint32_t   dstWeightOff; // byte offset in InitializerBuffer (256-byte aligned)
    uint32_t   dstScaleOff;  // byte offset in InitializerBuffer (64-byte aligned)
    uint32_t   weightBytes;
    uint32_t   scaleBytes;
};

static inline std::vector<TensorSpec> buildTensorSpecs() {
    std::vector<TensorSpec> v;
    v.reserve(128);

    // 1. FasterNet 48 (8 passes)
    static const struct { int id; uint32_t w0; } kFn48[] = {
        {158, 10385664u}, {160, 10397952u}, {162, 10410240u}, {164, 10422528u},
        {178, 10592384u}, {180, 10604672u}, {182, 10616960u}, {184, 10629248u},
    };
    for (const auto& p : kFn48) {
        v.push_back({p.id, 1, KIND_TILED_16x16, initFp16Off(p.w0),          3u, 3u, 1u}); // 3x3 partial (dy=0..2, dx=0..2)
        v.push_back({p.id, 2, KIND_TILED_16x16, initFp16Off(p.w0 + 2432u),  6u, 3u, 6u}); // PW1 48->96
        v.push_back({p.id, 3, KIND_TILED_16x16, initFp16Off(p.w0 + 7424u),  3u, 6u, 3u}); // PW2 96->48
    }

    // 2. FasterNet 64 (5 passes: 168, 170, 172, 174, 176)
    static const struct { int id; uint32_t w0; } kFn64[] = {
        {168, 10447360u}, {170, 10473856u}, {172, 10500352u}, {174, 10526848u},
        {176, 10553344u},
    };
    for (const auto& p : kFn64) {
        v.push_back({p.id, 1, KIND_TILED_16x16, initFp16Off(p.w0),          12u, 3u, 4u}); // 3x3 partial (z=0..3, dy=0..2, dx=0..2)
        v.push_back({p.id, 2, KIND_TILED_16x16, initFp16Off(p.w0 + 9344u),   8u, 4u, 8u}); // PW1 64->128
        v.push_back({p.id, 3, KIND_TILED_16x16, initFp16Off(p.w0 + 18048u),  4u, 8u, 4u}); // PW2 128->64
    }
    // pass176 Stage 4 (2x2 upsample 64->48)
    v.push_back({176, 4, KIND_PASS176_STAGE4, initFp16Off(10579840u), 12u, 4u, 3u});

    // 3. Conv / ResBlocks / Upsample / Stride-2 (all 44 passes except pass188 Softmax)
    // Standalone passes
    v.push_back({ 22, 0, KIND_TILED_16x16, 116096u,                6u * 6u * 3u, 3u,  6u}); // 96->96 3x3
    v.push_back({ 24, 0, KIND_TILED_16x16, 282368u,               12u * 6u,      4u, 12u}); // 96->192 2x2 s2
    v.push_back({115, 0, KIND_TILED_16x16, 9964672u,               2u * 2u,      4u,  2u}); // 32->32 2x2 s2
    v.push_back({154, 0, KIND_TILED_16x16, 10354560u,              2u * 2u * 3u, 3u,  2u}); // 32->32 3x3
    v.push_back({156, 0, KIND_TILED_16x16, 10373120u,              3u * 2u,      4u,  3u}); // 32->48 2x2 s2
    v.push_back({166, 0, KIND_TILED_16x16, initFp16Off(10434816u), 4u * 3u,      4u,  4u}); // 48->64 2x2 s2
    v.push_back({186, 0, KIND_UPSAMPLE_2x2, initFp16Off(10641536u), 2u * 4u,     3u,  2u}); // 48->32 2x2 up

    // kUpsample2x2 (50, 79, 108)
    v.push_back({ 50, 0, KIND_UPSAMPLE_2x2, 5745152u,  6u * 4u, 12u, 6u});
    v.push_back({ 79, 0, KIND_UPSAMPLE_2x2, 8425472u,  4u * 4u,  8u, 4u});
    v.push_back({108, 0, KIND_UPSAMPLE_2x2, 9921280u,  3u * 4u,  6u, 3u});

    // kConv32 (4, 6, 12, 14, 117)
    static const struct { int id; uint32_t w0; } kC32[] = {
        {4, 4224u}, {6, 22784u}, {12, 49792u}, {14, 68352u}, {117, 9972992u},
    };
    for (const auto& p : kC32) {
        v.push_back({p.id, 0, KIND_TILED_16x16, p.w0, 2u * 2u * 3u, 3u, 2u});
    }

    // kPlanar3x3 (59, 88)
    v.push_back({59, 0, KIND_TILED_16x16, 5922048u, 4u * 4u * 3u, 3u, 4u});
    v.push_back({88, 0, KIND_TILED_16x16, 8512128u, 3u * 3u * 3u, 3u, 3u});

    // kStride2 (57, 86, 119)
    v.push_back({ 57, 0, KIND_TILED_16x16, 5905408u, 4u * 2u, 4u, 4u});
    v.push_back({ 86, 0, KIND_TILED_16x16, 8499584u, 3u * 2u, 4u, 3u});
    v.push_back({119, 0, KIND_TILED_16x16, 9991552u, 3u * 2u, 4u, 3u});

    // kRes48 (121..142)
    static const struct { int id; uint32_t w0; } kR48[] = {
        {121, 10004096u}, {124, 10045824u}, {127, 10087552u}, {130, 10129280u},
        {133, 10171008u}, {136, 10212736u}, {139, 10254464u}, {142, 10296192u},
    };
    for (const auto& p : kR48) {
        v.push_back({p.id, 0, KIND_TILED_16x16, p.w0, 3u * 3u * 3u, 3u, 3u});
    }

    // kRes96 (92..106)
    static const struct { int id; uint32_t w0; } kR96[] = {
        { 92, 8591104u}, { 94, 8757376u}, { 96, 8923648u}, { 98, 9089920u},
        {100, 9256192u}, {102, 9422464u}, {104, 9588736u}, {106, 9755008u},
    };
    for (const auto& p : kR96) {
        v.push_back({p.id, 0, KIND_TILED_16x16, p.w0, 6u * 6u * 3u, 3u, 6u});
    }

    // kRes128 (63..77)
    static const struct { int id; uint32_t w0; } kR128[] = {
        {63, 6062080u}, {65, 6357504u}, {67, 6652928u}, {69, 6948352u},
        {71, 7243776u}, {73, 7539200u}, {75, 7834624u}, {77, 8130048u},
    };
    for (const auto& p : kR128) {
        v.push_back({p.id, 0, KIND_TILED_16x16, p.w0, 8u * 8u * 3u, 3u, 8u});
    }

    return v;
}

static inline uint32_t alignUp(uint32_t v, uint32_t a) {
    return (v + (a - 1u)) & ~(a - 1u);
}

struct ArenaLayout {
    std::vector<TensorLayout> tensors;
    uint32_t totalInitSize = 0;

    const TensorLayout* find(int passId, int stage = 0) const {
        for (const auto& t : tensors) {
            if (t.spec.passId == passId && t.spec.stage == stage) return &t;
        }
        return nullptr;
    }
};

static inline ArenaLayout buildArenaLayout() {
    ArenaLayout out;
    auto specs = buildTensorSpecs();
    out.tensors.reserve(specs.size());
    uint32_t cur = INT8_ARENA_BASE;
    for (const auto& s : specs) {
        TensorLayout tl{};
        tl.spec        = s;
        tl.weightBytes = s.numGroups * s.tilesPerGroup * 256u;
        tl.scaleBytes  = s.numGroups * 64u;
        cur            = alignUp(cur, 256u);
        tl.dstWeightOff = cur;
        cur            += tl.weightBytes;
        cur            = alignUp(cur, 64u);
        tl.dstScaleOff  = cur;
        cur            += tl.scaleBytes;
        out.tensors.push_back(tl);
    }
    out.totalInitSize = alignUp(cur, 256u);
    return out;
}

static inline uint32_t getTotalInitSize() {
    static const uint32_t kTotal = buildArenaLayout().totalInitSize;
    return kTotal;
}

// IEEE-754 half (FP16) -> float32 (exact for all normals, subnormals, zero)
static inline float fp16ToFp32(uint16_t h) {
    uint32_t sign = (uint32_t)(h & 0x8000u) << 16;
    uint32_t exp  = (h >> 10) & 0x1Fu;
    uint32_t mant = h & 0x3FFu;
    uint32_t bits = 0;
    if (exp == 0) {
        if (mant == 0) {
            bits = sign;
        } else {
            // subnormal
            float v = (float)mant * (1.0f / 16777216.0f); // mant * 2^-24
            return sign ? -v : v;
        }
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (mant << 13);
    } else {
        bits = sign | ((exp + 112u) << 23) | (mant << 13);
    }
    float f = 0.0f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

static inline int8_t quantSymI8(float w, float invScale) {
    float q = std::round(w * invScale);
    if (q >  127.0f) q =  127.0f;
    if (q < -127.0f) q = -127.0f;
    return (int8_t)((int)q);
}

// Quantizes all configured tensors from FP16 regions in `initBuf` [0..BASE_NEW_INIT_SIZE)
// into the INT8 + FP32 scale arena [INT8_ARENA_BASE..totalInitSize).
// NOTE: `initBuf` is a D3D12 UPLOAD heap (Write-Combined uncached memory); reading strided
// FP16 directly from WC memory is ~30x slower than sequential memcpy -> cached system RAM.
static inline void quantizeAllWeights(uint8_t* initBuf) {
    const ArenaLayout layout = buildArenaLayout();
    std::vector<uint8_t> sysSrc(BASE_NEW_INIT_SIZE);
    memcpy(sysSrc.data(), initBuf, BASE_NEW_INIT_SIZE);
    std::vector<uint8_t> sysArena(layout.totalInitSize - INT8_ARENA_BASE, 0u);

    std::vector<float> rowTmp;
    rowTmp.reserve(256);

    for (const auto& tl : layout.tensors) {
        const auto& s = tl.spec;
        int8_t* dstW = (int8_t*)(sysArena.data() + (tl.dstWeightOff - INT8_ARENA_BASE));
        float*  dstS = (float*) (sysArena.data() + (tl.dstScaleOff  - INT8_ARENA_BASE));

        if (s.kind == KIND_TILED_16x16) {
            const uint8_t* srcBase = sysSrc.data() + s.srcFp16Off;
            for (uint32_t g = 0; g < s.numGroups; ++g) {
                const uint32_t tpg = s.tilesPerGroup;
                const uint8_t* gSrc = srcBase + (g * tpg) * 512u;
                int8_t*        gDst = dstW    + (g * tpg) * 256u;
                float*         gScl = dstS    + g * 16u;

                for (uint32_t r = 0; r < 16u; ++r) {
                    rowTmp.resize(tpg * 16u);
                    float maxAbs = 0.0f;
                    for (uint32_t t = 0; t < tpg; ++t) {
                        const uint16_t* rowFp16 = (const uint16_t*)(gSrc + t * 512u + r * 32u);
                        for (uint32_t k = 0; k < 16u; ++k) {
                            float w = fp16ToFp32(rowFp16[k]);
                            if (!std::isfinite(w)) w = 0.0f;
                            rowTmp[t * 16u + k] = w;
                            float aw = std::fabs(w);
                            if (aw > maxAbs) maxAbs = aw;
                        }
                    }
                    float scale = (maxAbs > 1e-12f) ? (maxAbs / 127.0f) : 0.0f;
                    float invS  = (maxAbs > 1e-12f) ? (127.0f / maxAbs) : 0.0f;
                    gScl[r] = scale;
                    for (uint32_t t = 0; t < tpg; ++t) {
                        int8_t* rowI8 = gDst + t * 256u + r * 16u;
                        for (uint32_t k = 0; k < 16u; ++k) {
                            rowI8[k] = quantSymI8(rowTmp[t * 16u + k], invS);
                        }
                    }
                }
            }
        } else if (s.kind == KIND_UPSAMPLE_2x2) {
            // Source layout: oc * (nIc * 2048) + ic * 2048 + subOff[sub], where subOff = {0, 1024, 512, 1536}
            static const uint32_t kSubOff[4] = {0u, 1024u, 512u, 1536u};
            const uint32_t nOc = s.numOc;
            const uint32_t nIc = s.tilesPerGroup;
            const uint8_t* srcBase = sysSrc.data() + s.srcFp16Off;
            for (uint32_t oc = 0; oc < nOc; ++oc) {
                for (uint32_t sub = 0; sub < 4u; ++sub) {
                    const uint32_t g = oc * 4u + sub;
                    int8_t* gDst = dstW + (g * nIc) * 256u;
                    float*  gScl = dstS + g * 16u;
                    for (uint32_t r = 0; r < 16u; ++r) {
                        rowTmp.resize(nIc * 16u);
                        float maxAbs = 0.0f;
                        for (uint32_t ic = 0; ic < nIc; ++ic) {
                            const uint32_t tileOff = oc * (nIc * 2048u) + ic * 2048u + kSubOff[sub];
                            const uint16_t* rowFp16 = (const uint16_t*)(srcBase + tileOff + r * 32u);
                            for (uint32_t k = 0; k < 16u; ++k) {
                                float w = fp16ToFp32(rowFp16[k]);
                                if (!std::isfinite(w)) w = 0.0f;
                                rowTmp[ic * 16u + k] = w;
                                float aw = std::fabs(w);
                                if (aw > maxAbs) maxAbs = aw;
                            }
                        }
                        float scale = (maxAbs > 1e-12f) ? (maxAbs / 127.0f) : 0.0f;
                        float invS  = (maxAbs > 1e-12f) ? (127.0f / maxAbs) : 0.0f;
                        gScl[r] = scale;
                        for (uint32_t ic = 0; ic < nIc; ++ic) {
                            int8_t* rowI8 = gDst + ic * 256u + r * 16u;
                            for (uint32_t k = 0; k < 16u; ++k) {
                                rowI8[k] = quantSymI8(rowTmp[ic * 16u + k], invS);
                            }
                        }
                    }
                }
            }
        } else if (s.kind == KIND_PASS176_STAGE4) {
            // Source: sy*12288 + sx*6144 + pl*2048 + r*128 + ic*32 + k*2
            // Dest group g = (sy*2 + sx)*3 + pl, tiles ic = 0..3
            const uint8_t* srcBase = sysSrc.data() + s.srcFp16Off;
            for (uint32_t sy = 0; sy < 2u; ++sy) {
                for (uint32_t sx = 0; sx < 2u; ++sx) {
                    for (uint32_t pl = 0; pl < 3u; ++pl) {
                        const uint32_t g = (sy * 2u + sx) * 3u + pl;
                        const uint8_t* plSrc = srcBase + sy * 12288u + sx * 6144u + pl * 2048u;
                        int8_t* gDst = dstW + (g * 4u) * 256u;
                        float*  gScl = dstS + g * 16u;
                        for (uint32_t r = 0; r < 16u; ++r) {
                            rowTmp.resize(64u);
                            float maxAbs = 0.0f;
                            const uint16_t* rowFp16 = (const uint16_t*)(plSrc + r * 128u);
                            for (uint32_t k = 0; k < 64u; ++k) {
                                float w = fp16ToFp32(rowFp16[k]);
                                if (!std::isfinite(w)) w = 0.0f;
                                rowTmp[k] = w;
                                float aw = std::fabs(w);
                                if (aw > maxAbs) maxAbs = aw;
                            }
                            float scale = (maxAbs > 1e-12f) ? (maxAbs / 127.0f) : 0.0f;
                            float invS  = (maxAbs > 1e-12f) ? (127.0f / maxAbs) : 0.0f;
                            gScl[r] = scale;
                            for (uint32_t ic = 0; ic < 4u; ++ic) {
                                int8_t* rowI8 = gDst + ic * 256u + r * 16u;
                                for (uint32_t k = 0; k < 16u; ++k) {
                                    rowI8[k] = quantSymI8(rowTmp[ic * 16u + k], invS);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    memcpy(initBuf + INT8_ARENA_BASE, sysArena.data(), sysArena.size());
}

} // namespace rdna2_int8

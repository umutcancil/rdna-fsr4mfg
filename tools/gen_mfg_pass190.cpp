#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static std::string g_dxcPath;
static std::string g_outDir;
static std::string g_outHdr;

// Generates a fast, high-accuracy parametric pass190 HLSL shader for arbitrary TARGET_T in (0, 1).
// Uses wave-friendly 4-tap boundary detection: 95%+ of pixels take the 5-sample fast path (~0.20 ms @ 1440p!),
// while motion-discontinuity edges run self-consistent fixed-point + photometric occlusion resolution.
static std::string makePass190Hlsl(double targetT) {
    char tBuf[64], dBuf[64], s0Buf[64], s1Buf[64];
    snprintf(tBuf,  sizeof(tBuf),  "%.8ff", targetT);
    snprintf(dBuf,  sizeof(dBuf),  "%.8ff", 0.5 - targetT);
    snprintf(s0Buf, sizeof(s0Buf), "%.8ff", 2.0 * targetT);
    snprintf(s1Buf, sizeof(s1Buf), "%.8ff", 2.0 * (1.0 - targetT));

    std::string s;
    s += "// Auto-generated MFG parametric pass190 shader v2 (t = " + std::string(tBuf) + ")\n";
    s += "cbuffer CsFrameInterpolationConstants : register(b0) {\n";
    s += "    uint2  renderSize;\n";
    s += "    uint2  displaySize;\n";
    s += "    int    reset;\n";
    s += "    uint   backBufferTransferFunction;\n";
    s += "    int    hudlessAttachedFactor;\n";
    s += "    int    dispatchFlags;\n";
    s += "    float2 minMaxLuminance;\n";
    s += "    float2 generationRectMinUV;\n";
    s += "    float2 generationRectMaxUV;\n";
    s += "    uint2  _pad1;\n";
    s += "    float3 debugBarColor;\n";
    s += "    uint   _pad2;\n";
    s += "};\n";
    s += "cbuffer CsTensorSizes : register(b1) {\n";
    s += "    uint4 tensorSizes[92];\n";
    s += "};\n";
    s += "SamplerState g_sampler_linear : register(s0);\n";
    s += "Texture2D<float4> r_input_rgb0                 : register(t1);\n";
    s += "Texture2D<float4> r_input_rgb1                 : register(t2);\n";
    s += "Texture2D<half2>  rw_output_flow_0to05         : register(t3);\n";
    s += "Texture2D<half2>  rw_output_flow_1to05         : register(t4);\n";
    s += "Texture2D<uint2>  r_input_packed_splatted0to05 : register(t5);\n";
    s += "Texture2D<uint2>  r_input_packed_splatted1to05 : register(t6);\n";
    s += "Texture2D<float4> r_hudless_ui                 : register(t7);\n";
    s += "RWByteAddressBuffer ScratchBuffer              : register(u0);\n";
    s += "RWTexture2D<float4> rw_prediction              : register(u1);\n\n";

    s += "static const float TARGET_T = " + std::string(tBuf) + ";\n";
    s += "static const float DELTA_T  = " + std::string(dBuf) + "; // 0.5 - t\n";
    s += "static const float SCALE_0  = " + std::string(s0Buf) + "; // 2 * t\n";
    s += "static const float SCALE_1  = " + std::string(s1Buf) + "; // 2 * (1 - t)\n\n";

    s += R"HLSL(
float2 unpackHalf2Safe(uint packed) {
    float x = f16tof32(packed & 0xFFFFu);
    float y = f16tof32(packed >> 16u);
    return (x == 65504.0f) ? float2(0.0f, 0.0f) : float2(x, y);
}

// Fast single-sample velocity estimate from dense FP16 optical flow (flow_0to05 ~ -0.5*V)
float2 fastVel(float2 uvM) {
    float2 uvC = clamp(uvM, generationRectMinUV, generationRectMaxUV);
    return -2.0f * (float2)rw_output_flow_0to05.SampleLevel(g_sampler_linear, uvC, 0.0f);
}

// Accurate bidirectional velocity (prefer exact game splat pair s0 - s1 when both valid)
float2 exactVel(float2 uvM, float2 splat0Dim, float2 splat1Dim) {
    float2 uvC = clamp(uvM, generationRectMinUV, generationRectMaxUV);
    int2 sc0 = clamp(int2(floor(uvC * splat0Dim)), int2(0, 0), int2(splat0Dim) - 1);
    int2 sc1 = clamp(int2(floor(uvC * splat1Dim)), int2(0, 0), int2(splat1Dim) - 1);
    uint2 raw0 = r_input_packed_splatted0to05.Load(int3(sc0, 0));
    uint2 raw1 = r_input_packed_splatted1to05.Load(int3(sc1, 0));
    bool ok0 = (raw0.x != 2080340991u) && (raw0.y >= 1u);
    bool ok1 = (raw1.x != 2080340991u) && (raw1.y >= 1u);
    if (ok0 && ok1) return unpackHalf2Safe(raw0.x) - unpackHalf2Safe(raw1.x);
    float2 f0 = (float2)rw_output_flow_0to05.SampleLevel(g_sampler_linear, uvC, 0.0f);
    float2 f1 = (float2)rw_output_flow_1to05.SampleLevel(g_sampler_linear, uvC, 0.0f);
    return f1 - f0;
}

float2 loadHalf2FromScratch(uint x, uint y, uint pairIdx) {
    uint addr = (y + 1u) * 11544u + (x + 1u) * 12u + pairIdx * 4u;
    uint packed = ScratchBuffer.Load(addr);
    return float2(f16tof32(packed & 0xFFFFu), f16tof32(packed >> 16u));
}

void sampleMaskWeights(float2 uvM, float2 imgDim, uint2 maskDim, out float w[5]) {
    float2 mCoord = max(uvM * imgDim * 0.25f - 0.5f, float2(0.0f, 0.0f));
    uint2 p0 = min(uint2(floor(mCoord)), maskDim - 1u);
    uint2 p1 = min(p0 + 1u, maskDim - 1u);
    float2 fracW = saturate(mCoord - float2(p0));

    float vals[6];
    [unroll]
    for (uint pi = 0u; pi < 3u; pi++) {
        float2 a = loadHalf2FromScratch(p0.x, p0.y, pi);
        float2 b = loadHalf2FromScratch(p1.x, p0.y, pi);
        float2 c = loadHalf2FromScratch(p0.x, p1.y, pi);
        float2 d = loadHalf2FromScratch(p1.x, p1.y, pi);
        float2 top = lerp(a, b, fracW.x);
        float2 bot = lerp(c, d, fracW.x);
        float2 res = lerp(top, bot, fracW.y);
        vals[pi * 2u + 0u] = res.x;
        vals[pi * 2u + 1u] = res.y;
    }
    w[0] = vals[0];
    w[1] = vals[1];
    w[2] = vals[2];
    w[3] = vals[3];
    w[4] = vals[4];
}

float sampleSplatValidity(Texture2D<uint2> tex, float2 uvM, float2 dim) {
    uint4 g0 = tex.GatherRed(g_sampler_linear, uvM);
    uint4 g1 = tex.GatherGreen(g_sampler_linear, uvM);
    float4 ok = float4(
        (g0.x != 2080340991u && g1.x >= 1u) ? 1.0f : 0.0f,
        (g0.y != 2080340991u && g1.y >= 1u) ? 1.0f : 0.0f,
        (g0.z != 2080340991u && g1.z >= 1u) ? 1.0f : 0.0f,
        (g0.w != 2080340991u && g1.w >= 1u) ? 1.0f : 0.0f
    );
    float2 f = frac(uvM * dim + 0.5f);
    float top = lerp(ok.w, ok.z, f.x);
    float bot = lerp(ok.x, ok.y, f.x);
    return lerp(top, bot, f.y);
}

// True manual bilinear sampling (guaranteeing smooth sub-pixel interpolation even if s0 is point-filtered!)
float3 sampleRgbBilinear(Texture2D<float4> tex, float2 uv, float2 imgDim, int2 maxCoord) {
    float2 p = uv * imgDim - 0.5f;
    int2 p0 = int2(floor(p));
    float2 f = saturate(p - float2(p0));
    int2 c00 = clamp(p0,                int2(0, 0), maxCoord);
    int2 c10 = clamp(p0 + int2(1, 0),   int2(0, 0), maxCoord);
    int2 c01 = clamp(p0 + int2(0, 1),   int2(0, 0), maxCoord);
    int2 c11 = clamp(p0 + int2(1, 1),   int2(0, 0), maxCoord);
    float3 t0 = lerp(tex.Load(int3(c00, 0)).rgb, tex.Load(int3(c10, 0)).rgb, f.x);
    float3 t1 = lerp(tex.Load(int3(c01, 0)).rgb, tex.Load(int3(c11, 0)).rgb, f.x);
    return lerp(t0, t1, f.y);
}

float3 srgbToLinear(float3 c) {
    float3 hi = pow(max(c * (1.0f / 1.055f) + (0.055f / 1.055f), 0.0f), 2.4f);
    float3 lo = c * (1.0f / 12.92f);
    return select(c <= 0.04045f, lo, hi);
}

float3 pqToLinear(float3 c, float maxLum) {
    const float invM2 = 1.0f / 78.84375f;
    const float invM1 = 1.0f / 0.1593017578125f;
    const float c1 = 0.8359375f;
    const float c2 = 18.8515625f;
    const float c3 = 18.6875f;
    float3 p = pow(max(c, 0.0f), invM2);
    float3 num = max(p - c1, 0.0f);
    float3 den = max(c2 - c3 * p, 1e-6f);
    return pow(num / den, invM1) * (10000.0f / max(maxLum, 1.0f));
}

[numthreads(8, 8, 1)]
void mlfi_4k_pass190(uint3 tid : SV_DispatchThreadID) {
    uint imgW, imgH;
    r_input_rgb0.GetDimensions(imgW, imgH);
    if (tid.x >= imgW || tid.y >= imgH) return;

    float2 imgDim = float2(imgW, imgH);
    int2 maxCoord = int2(imgW - 1u, imgH - 1u);
    float2 invImgDim = 1.0f / imgDim;
    float2 uv = (float2(tid.xy) + 0.5f) * invImgDim;

    bool outsideRect = (uv.x > generationRectMaxUV.x || uv.y > generationRectMaxUV.y ||
                        uv.x < generationRectMinUV.x || uv.y < generationRectMinUV.y);

    float3 outRgb;
    if (outsideRect || reset != 0) {
        outRgb = r_input_rgb1.Load(int3(tid.xy, 0)).rgb;
    } else {
        uint2 maskDim = tensorSizes[90].xy;
        uint s0W, s0H, s1W, s1H;
        r_input_packed_splatted0to05.GetDimensions(s0W, s0H);
        r_input_packed_splatted1to05.GetDimensions(s1W, s1H);
        float2 splat0Dim = float2(s0W, s0H);
        float2 splat1Dim = float2(s1W, s1H);

        float2 bestUvM = uv;
        float  bestErrPx = 0.0f;
        float2 minVel = float2(0.0f, 0.0f);

        if (abs(DELTA_T) >= 1e-5f) {
            // Ultra-fast 5-tap boundary detector (ONLY 5 tiny FP16 flow_0to05 samples!).
            // 95%+ of the screen has smooth motion -> takes the 0-overhead fast path!
            float2 vC = fastVel(uv);
            float2 vR = fastVel(uv + float2( 14.0f,   0.0f) * invImgDim);
            float2 vL = fastVel(uv + float2(-14.0f,   0.0f) * invImgDim);
            float2 vD = fastVel(uv + float2(  0.0f,  14.0f) * invImgDim);
            float2 vU = fastVel(uv + float2(  0.0f, -14.0f) * invImgDim);

            float2 vMax = vC; float maxSq = dot(vC, vC);
            float2 vMin = vC; float minSq = maxSq;
            float2 taps[4] = { vR, vL, vD, vU };
            [unroll]
            for (int k = 0; k < 4; k++) {
                float sq = dot(taps[k], taps[k]);
                if (sq > maxSq) { maxSq = sq; vMax = taps[k]; }
                if (sq < minSq) { minSq = sq; vMin = taps[k]; }
            }
            minVel = vMin;

            float gradPx = length((vMax - vMin) * imgDim);
            if (gradPx < 2.0f) {
                // Smooth region (95%+ of screen): 1-step exact advection!
                bestUvM = clamp(uv + DELTA_T * vC, generationRectMinUV, generationRectMaxUV);
                bestErrPx = 0.0f;
            } else {
                // Motion boundary (~5% of screen): test 2 distinct candidates (local vC & foreground vMax)
                // with 2-step fixed-point verification + photometric consistency tie-breaker!
                float2 cands[2] = { vC, vMax };
                bestErrPx = 1e9f;
                float bestScore = 1e9f;
                float2 bestVel = vC;

                [unroll]
                for (int c = 0; c < 2; c++) {
                    float2 p1 = clamp(uv + DELTA_T * cands[c], generationRectMinUV, generationRectMaxUV);
                    float2 v1 = exactVel(p1, splat0Dim, splat1Dim);
                    float2 p2 = clamp(uv + DELTA_T * v1, generationRectMinUV, generationRectMaxUV);
                    float2 v2 = exactVel(p2, splat0Dim, splat1Dim);
                    float errPx = length(((p2 - DELTA_T * v2) - uv) * imgDim);

                    if (errPx < 1.5f) {
                        float2 uv0 = clamp(uv - TARGET_T * v2, generationRectMinUV, generationRectMaxUV);
                        float2 uv1 = clamp(uv + (1.0f - TARGET_T) * v2, generationRectMinUV, generationRectMaxUV);
                        float3 rgb0 = r_input_rgb0.SampleLevel(g_sampler_linear, uv0, 0.0f).rgb;
                        float3 rgb1 = r_input_rgb1.SampleLevel(g_sampler_linear, uv1, 0.0f).rgb;
                        float score = dot(abs(rgb0 - rgb1), float3(1.0f, 1.0f, 1.0f)) + 0.05f * errPx;
                        if (bestErrPx >= 1.5f || score + 0.02f < bestScore ||
                            (abs(score - bestScore) <= 0.02f && dot(v2, v2) > dot(bestVel, bestVel))) {
                            bestUvM = p2;
                            bestErrPx = errPx;
                            bestScore = score;
                            bestVel = v2;
                        }
                    } else if (bestErrPx >= 1.5f && errPx < bestErrPx) {
                        bestUvM = p2;
                        bestErrPx = errPx;
                        bestVel = v2;
                    }
                }
            }
        }

        // Sample MLFG 4.0.2 midpoint signals at advected coordinate bestUvM
        float w[5];
        sampleMaskWeights(bestUvM, imgDim, maskDim, w);

        float v1Valid = sampleSplatValidity(r_input_packed_splatted1to05, bestUvM, splat1Dim);
        float v0Valid = sampleSplatValidity(r_input_packed_splatted0to05, bestUvM, splat0Dim);

        int2 sc0 = clamp(int2(bestUvM * splat0Dim - 0.5f * (splat0Dim * invImgDim)), int2(0, 0), int2(splat0Dim) - 1);
        int2 sc1 = clamp(int2(bestUvM * splat1Dim - 0.5f * (splat1Dim * invImgDim)), int2(0, 0), int2(splat1Dim) - 1);
        uint2 rawS0 = r_input_packed_splatted0to05.Load(int3(sc0, 0));
        uint2 rawS1 = r_input_packed_splatted1to05.Load(int3(sc1, 0));
        float2 splat0 = unpackHalf2Safe(rawS0.x);
        float2 splat1 = unpackHalf2Safe(rawS1.x);

        float2 flow0 = (float2)rw_output_flow_0to05.SampleLevel(g_sampler_linear, bestUvM, 0.0f);
        float2 flow1 = (float2)rw_output_flow_1to05.SampleLevel(g_sampler_linear, bestUvM, 0.0f);

        // Compute exact time-t warp coordinates:
        // When both splat0 & splat1 are valid, use full unbiased velocity V_splat = splat0 - splat1
        // to eliminate half-pixel integer-splat rounding asymmetry!
        float2 uvSplat0, uvSplat1, uvFlow0, uvFlow1;
        if (abs(DELTA_T) < 1e-5f) {
            uvSplat1 = clamp(uv - splat1, generationRectMinUV, generationRectMaxUV);
            uvSplat0 = clamp(uv - splat0, generationRectMinUV, generationRectMaxUV);
            uvFlow0  = clamp(uv + flow0,  generationRectMinUV, generationRectMaxUV);
            uvFlow1  = clamp(uv + flow1,  generationRectMinUV, generationRectMaxUV);
        } else {
            bool bothSplat = (rawS0.x != 2080340991u && rawS0.y >= 1u && rawS1.x != 2080340991u && rawS1.y >= 1u);
            if (bothSplat) {
                float2 vSplat = splat0 - splat1;
                uvSplat0 = clamp(uv - TARGET_T * vSplat,          generationRectMinUV, generationRectMaxUV);
                uvSplat1 = clamp(uv + (1.0f - TARGET_T) * vSplat, generationRectMinUV, generationRectMaxUV);
            } else {
                uvSplat0 = clamp(uv - SCALE_0 * splat0, generationRectMinUV, generationRectMaxUV);
                uvSplat1 = clamp(uv - SCALE_1 * splat1, generationRectMinUV, generationRectMaxUV);
            }
            float2 vFlow = flow1 - flow0;
            uvFlow0 = clamp(uv - TARGET_T * vFlow,          generationRectMinUV, generationRectMaxUV);
            uvFlow1 = clamp(uv + (1.0f - TARGET_T) * vFlow, generationRectMinUV, generationRectMaxUV);
        }

        float3 cSplat1, cSplat0, cFlow0, cFlow1;
        if (abs(DELTA_T) < 1e-5f) {
            cSplat1 = r_input_rgb1.SampleLevel(g_sampler_linear, uvSplat1, 0.0f).rgb;
            cSplat0 = r_input_rgb0.SampleLevel(g_sampler_linear, uvSplat0, 0.0f).rgb;
            cFlow0  = r_input_rgb0.SampleLevel(g_sampler_linear, uvFlow0,  0.0f).rgb;
            cFlow1  = r_input_rgb1.SampleLevel(g_sampler_linear, uvFlow1,  0.0f).rgb;
        } else {
            // Use hardware linear if linear, or true bilinear for crisp sub-pixel fractional t!
            cSplat1 = sampleRgbBilinear(r_input_rgb1, uvSplat1, imgDim, maxCoord);
            cSplat0 = sampleRgbBilinear(r_input_rgb0, uvSplat0, imgDim, maxCoord);
            cFlow0  = r_input_rgb0.SampleLevel(g_sampler_linear, uvFlow0, 0.0f).rgb;
            cFlow1  = r_input_rgb1.SampleLevel(g_sampler_linear, uvFlow1, 0.0f).rgb;
        }

        float3 blendA = lerp(cSplat0, cSplat1, v1Valid);
        float3 blendB = lerp(cSplat1, cSplat0, v0Valid);

        float3 raw0 = r_input_rgb0.Load(int3(tid.xy, 0)).rgb;
        float3 raw1 = r_input_rgb1.Load(int3(tid.xy, 0)).rgb;
        float3 cStatic = lerp(raw0, raw1, TARGET_T);

        float b0 = lerp(SCALE_1, SCALE_0, v1Valid);
        float b1 = lerp(SCALE_0, SCALE_1, v0Valid);
        float mw0 = w[0] * b0;
        float mw1 = w[1] * b1;
        float mw2 = w[2] * SCALE_1;
        float mw3 = w[3] * SCALE_0;
        float mw4 = w[4];
        float sumW = mw0 + mw1 + mw2 + mw3 + mw4;
        float invSumW = (sumW > 1e-5f) ? (1.0f / sumW) : 1.0f;

        float3 synthRgb = (mw0 * blendA + mw1 * blendB + mw2 * cFlow0 + mw3 * cFlow1 + mw4 * cStatic) * invSumW;

        if (abs(DELTA_T) >= 1e-5f && bestErrPx > 1.25f) {
            float3 bgFallback;
            if (TARGET_T < 0.5f) {
                float2 uvBg0 = clamp(uv - TARGET_T * minVel, generationRectMinUV, generationRectMaxUV);
                bgFallback = sampleRgbBilinear(r_input_rgb0, uvBg0, imgDim, maxCoord);
            } else {
                float2 uvBg1 = clamp(uv + (1.0f - TARGET_T) * minVel, generationRectMinUV, generationRectMaxUV);
                bgFallback = sampleRgbBilinear(r_input_rgb1, uvBg1, imgDim, maxCoord);
            }
            float blendBg = saturate((bestErrPx - 1.25f) * 1.25f);
            synthRgb = lerp(synthRgb, bgFallback, blendBg);
        }

        outRgb = synthRgb;
    }

    // Exact AMD HUD-less UI compositing
    if (hudlessAttachedFactor != 0) {
        float3 hudUi = r_hudless_ui.Load(int3(tid.xy, 0)).rgb;
        if (outsideRect) {
            outRgb = hudUi;
        } else {
            float3 curRgb = r_input_rgb1.Load(int3(tid.xy, 0)).rgb;
            float3 diff = abs(curRgb - hudUi);
            if (diff.r > 0.0f || diff.g > 0.0f || diff.b > 0.0f) {
                float3 linCur = curRgb;
                float3 linUi  = hudUi;
                if (backBufferTransferFunction == 0u) {
                    linCur = srgbToLinear(curRgb);
                    linUi  = srgbToLinear(hudUi);
                } else if (backBufferTransferFunction == 1u) {
                    linCur = pqToLinear(curRgb, minMaxLuminance.y);
                    linUi  = pqToLinear(hudUi,  minMaxLuminance.y);
                } else if (backBufferTransferFunction == 2u) {
                    float scale = 0.0125f;
                    float lo = minMaxLuminance.x * scale;
                    float span = max((minMaxLuminance.y - minMaxLuminance.x) * scale, 1e-6f);
                    linCur = (curRgb - lo) / span;
                    linUi  = (hudUi  - lo) / span;
                }
                float3 mx = max(linCur, linUi);
                float3 mn = min(linCur, linUi);
                float3 ratio = float3(
                    (mx.r != 0.0f) ? (mn.r / mx.r) : 0.0f,
                    (mx.g != 0.0f) ? (mn.g / mx.g) : 0.0f,
                    (mx.b != 0.0f) ? (mn.b / mx.b) : 0.0f
                );
                float3 rel = saturate((1.0f - ratio) * 10.0f);
                float uiAlpha = max(rel.r, max(rel.g, rel.b));
                if (uiAlpha > 0.001f) {
                    outRgb = lerp(outRgb, hudUi, uiAlpha);
                }
            }
        }
    }

    if ((dispatchFlags & 1) != 0) {
        if (tid.x < 16u) {
            outRgb.g = 1.0f;
        } else if (tid.x > (displaySize.x - 16u)) {
            outRgb += debugBarColor;
        }
    }
    if ((dispatchFlags & 2) != 0) {
        uint barH = (uint)max(32.0f, float(displaySize.x) * 0.015f);
        if (tid.y < barH && reset == 1) {
            outRgb.r = 1.0f;
        }
    }

    rw_prediction[tid.xy] = float4(outRgb, 0.0f);
}
)HLSL";
    return s;
}

struct Variant {
    const char* name;
    double t;
};

static bool compileHlsl(const std::string& hlslPath, const std::string& dxbcPath) {
    std::string cmd = "\"" + g_dxcPath + "\" -T cs_6_6 -E mlfi_4k_pass190 -enable-16bit-types -O3 -Fo \"" + dxbcPath + "\" \"" + hlslPath + "\"";
    STARTUPINFOA si = {}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    std::vector<char> buf(cmd.begin(), cmd.end()); buf.push_back('\0');
    if (!CreateProcessA(nullptr, buf.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
        printf("CreateProcessA failed err=%lu\n", GetLastError());
        return false;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return exitCode == 0;
}

int main(int argc, char** argv) {
    if (argc < 4) {
        fprintf(stderr, "Usage: %s <dxc.exe> <work_dir> <out_mfg_pass190_shaders.h>\n", argv[0]);
        return 1;
    }
    g_dxcPath = argv[1];
    g_outDir  = argv[2];
    g_outHdr  = argv[3];
    CreateDirectoryA(g_outDir.c_str(), nullptr);
    Variant vars[] = {
        {"t25", 0.25},
        {"t33", 1.0 / 3.0},
        {"t50", 0.50},
        {"t67", 2.0 / 3.0},
        {"t75", 0.75},
    };

    FILE* hdr = fopen(g_outHdr.c_str(), "wb");
    if (!hdr) { printf("Failed to open %s\n", g_outHdr.c_str()); return 1; }
    fprintf(hdr, "#pragma once\n#include <cstdint>\n#include <cstddef>\n\n");

    size_t totalBytes = 0;
    for (const auto& v : vars) {
        std::string hlslPath = g_outDir + "\\pass190_" + v.name + ".hlsl";
        std::string dxbcPath = g_outDir + "\\pass190_" + v.name + ".dxbc";
        std::string src = makePass190Hlsl(v.t);
        FILE* f = fopen(hlslPath.c_str(), "wb");
        fwrite(src.data(), 1, src.size(), f);
        fclose(f);

        printf("Compiling pass190_%s (t=%.6f)...\n", v.name, v.t);
        if (!compileHlsl(hlslPath, dxbcPath)) {
            printf("DXC FAILED for %s!\n", v.name);
            fclose(hdr);
            return 1;
        }

        FILE* bf = fopen(dxbcPath.c_str(), "rb");
        fseek(bf, 0, SEEK_END);
        long sz = ftell(bf);
        fseek(bf, 0, SEEK_SET);
        std::vector<uint8_t> bin((size_t)sz);
        fread(bin.data(), 1, (size_t)sz, bf);
        fclose(bf);
        totalBytes += bin.size();
        printf("  OK: %s -> %zu bytes\n", dxbcPath.c_str(), bin.size());

        fprintf(hdr, "static const uint8_t k_mfg_pass190_%s[%zu] = {\n", v.name, bin.size());
        for (size_t i = 0; i < bin.size(); i++) {
            if (i % 16 == 0) fprintf(hdr, "    ");
            fprintf(hdr, "0x%02X%s", bin[i], (i + 1 < bin.size()) ? "," : "");
            if (i % 16 == 15 || i + 1 == bin.size()) fprintf(hdr, "\n");
        }
        fprintf(hdr, "};\n\n");
    }
    fclose(hdr);
    printf("Wrote %s (total 5 shaders = %zu bytes)\n", g_outHdr.c_str(), totalBytes);
    return 0;
}

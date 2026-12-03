// Copyright (c) 2026 versodv. All Rights Reserved.
// Licensed under the Source-Available (All Rights Reserved) license in LICENSE.
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// DX12 compute overlay shader generator (Home menu & compact badge)

struct GlyphArt {
    char ch;
    const char* rows[7];
};

// 100% verified pixel-art 5x7 ASCII font (automatically bit-packed into uint2 -> zero manual hex errors!)
static const GlyphArt kArt[] = {
    {' ', {".....",".....",".....",".....",".....",".....","....."}},
    {'!', {"..#..","..#..","..#..","..#..","..#..",".....","..#.."}},
    {'%', {"##..#","##.#.","..#..",".#...","#..##",".....","....."}},
    {'(', {"...#.","..#..",".#...",".#...",".#...","..#..","...#."}},
    {')', {".#...","..#..","...#.","...#.","...#.","..#..",".#..."}},
    {'+', {".....","..#..","..#..","#####","..#..","..#..","....."}},
    {',', {".....",".....",".....",".....","..#..","..#..",".#..."}},
    {'-', {".....",".....",".....","#####",".....",".....","....."}},
    {'.', {".....",".....",".....",".....",".....",".##..",".##.."}},
    {'/', {"....#","...#.","..#..","..#..",".#...","#....","....."}},
    {'0', {".###.","#...#","#..##","#.#.#","##..#","#...#",".###."}},
    {'1', {"..#..",".##..","..#..","..#..","..#..","..#..",".###."}},
    {'2', {".###.","#...#","....#","..##.",".#...","#....","#####"}},
    {'3', {".###.","#...#","....#","..##.","....#","#...#",".###."}},
    {'4', {"...#.","..##.",".#.#.","#..#.","#####","...#.","...#."}},
    {'5', {"#####","#....","####.","....#","....#","#...#",".###."}},
    {'6', {".###.","#....","####.","#...#","#...#","#...#",".###."}},
    {'7', {"#####","....#","...#.","..#..",".#...",".#...",".#..."}},
    {'8', {".###.","#...#","#...#",".###.","#...#","#...#",".###."}},
    {'9', {".###.","#...#","#...#",".####","....#","...#.",".###."}},
    {':', {".....","..#..","..#..",".....","..#..","..#..","....."}},
    {'<', {"...#.","..#..",".#...","#....",".#...","..#..","...#."}},
    {'=', {".....",".....","#####",".....","#####",".....","....."}},
    {'>', {".#...","..#..","...#.","....#","...#.","..#..",".#..."}},
    {'A', {"..#..",".#.#.","#...#","#...#","#####","#...#","#...#"}},
    {'B', {"####.","#...#","#...#","####.","#...#","#...#","####."}},
    {'C', {".###.","#...#","#....","#....","#....","#...#",".###."}},
    {'D', {"####.","#...#","#...#","#...#","#...#","#...#","####."}},
    {'E', {"#####","#....","#....","####.","#....","#....","#####"}},
    {'F', {"#####","#....","#....","####.","#....","#....","#...."}},
    {'G', {".###.","#...#","#....","#.###","#...#","#...#",".###."}},
    {'H', {"#...#","#...#","#...#","#####","#...#","#...#","#...#"}},
    {'I', {".###.","..#..","..#..","..#..","..#..","..#..",".###."}},
    {'J', {"..###","...#.","...#.","...#.","#..#.","#..#.",".##.."}},
    {'K', {"#...#","#..#.","#.#..","##...","#.#..","#..#.","#...#"}},
    {'L', {"#....","#....","#....","#....","#....","#....","#####"}},
    {'M', {"#...#","##.##","#.#.#","#...#","#...#","#...#","#...#"}},
    {'N', {"#...#","##..#","#.#.#","#..##","#...#","#...#","#...#"}},
    {'O', {".###.","#...#","#...#","#...#","#...#","#...#",".###."}},
    {'P', {"####.","#...#","#...#","####.","#....","#....","#...."}},
    {'Q', {".###.","#...#","#...#","#...#","#.#.#","#..#.",".##.#"}},
    {'R', {"####.","#...#","#...#","####.","#.#..","#..#.","#...#"}},
    {'S', {".####","#....","#....",".###.","....#","....#","####."}},
    {'T', {"#####","..#..","..#..","..#..","..#..","..#..","..#.."}},
    {'U', {"#...#","#...#","#...#","#...#","#...#","#...#",".###."}},
    {'V', {"#...#","#...#","#...#","#...#","#...#",".#.#.","..#.."}},
    {'W', {"#...#","#...#","#...#","#...#","#.#.#","##.##","#...#"}},
    {'X', {"#...#","#...#",".#.#.","..#..",".#.#.","#...#","#...#"}},
    {'Y', {"#...#","#...#",".#.#.","..#..","..#..","..#..","..#.."}},
    {'Z', {"#####","....#","...#.","..#..",".#...","#....","#####"}},
    {'[', {".###.",".#...",".#...",".#...",".#...",".#...",".###."}},
    {']', {".###.","...#.","...#.","...#.","...#.","...#.",".###."}},
    {'|', {"..#..","..#..","..#..","..#..","..#..","..#..","..#.."}},
    {'_', {".....",".....",".....",".....",".....",".....","#####"}}
};

static std::string buildFontTable() {
    uint32_t lo[96] = {}, hi[96] = {}; // ASCII 32..127 (96 entries -> covers '|'=124!)
    for (const auto& g : kArt) {
        int idx = (int)g.ch - 32;
        if (idx < 0 || idx >= 96) continue;
        uint32_t vLo = 0, vHi = 0;
        for (int r = 0; r < 6; r++) {
            uint32_t rowBits = 0;
            for (int c = 0; c < 5; c++) {
                if (g.rows[r][c] == '#') rowBits |= (1u << (4 - c));
            }
            vLo |= (rowBits << ((5 - r) * 5));
        }
        for (int c = 0; c < 5; c++) {
            if (g.rows[6][c] == '#') vHi |= (1u << (4 - c));
        }
        lo[idx] = vLo;
        hi[idx] = vHi;
    }
    std::string out = "static const uint2 kFont5x7[96] = {\n";
    for (int i = 0; i < 96; i++) {
        char buf[64];
        snprintf(buf, sizeof(buf), "    uint2(0x%08Xu, 0x%02Xu)%s\n", lo[i], hi[i], (i + 1 < 96) ? "," : "");
        out += buf;
    }
    out += "};\n";
    return out;
}

int main(int argc, char** argv) {
    if (argc < 4) {
        fprintf(stderr, "Usage: %s <dxc.exe> <work_dir> <out_mfg_overlay_shader.h>\n", argv[0]);
        return 1;
    }
    std::string dxcPath = argv[1];
    std::string workDir = argv[2];
    std::string outHdr  = argv[3];
    CreateDirectoryA(workDir.c_str(), nullptr);
    std::string outHlsl = workDir + "\\mfg_overlay.hlsl";
    std::string outDxbc = workDir + "\\mfg_overlay.dxbc";

    std::string hlsl;
    hlsl += R"HLSL(
cbuffer OverlayCB : register(b0) {
    uint  panelW;
    uint  panelH;
    uint  selectedMode; // 0=DFG, 2=2X, 3=3X, 4=4X, 5=5X, 6=6X
    uint  compactMode;
    uint  transferMode;
    uint  numRows;
    uint  selectedRow;      // 0=MODE, 1=VRR, 2=DFG_TARGET, 3=COLLECT_LOG, 4=HEADER_PROFILE
    uint  activeMult;       // 2..6 (live scale when DFG active)
    uint  telemetryEnabled; // 1=enabled, 0=disabled (dims COLLECT LOG row)
    uint  headerPillX0;     // right-aligned header profile button left X (0=disabled)
    uint  headerPillFlags;  // bit0=focused, bit1=pendingRestart, bit2=isRdna2, bit3=techInfo
    uint  headerPillX1;     // right-aligned header profile button right X
    uint4 textPacked[55];   // 880 bytes = 11 rows x 80 chars
};
RWTexture2D<float4> g_patch : register(u0);
)HLSL";
    hlsl += buildFontTable();
    hlsl += R"HLSL(
uint getChar(uint row, uint col) {
    uint idx = row * 80u + col;
    uint wordIdx = idx >> 2u;
    uint byteShift = (idx & 3u) * 8u;
    uint4 vec = textPacked[wordIdx >> 2u];
    uint lane = wordIdx & 3u;
    uint word = (lane == 0u) ? vec.x : ((lane == 1u) ? vec.y : ((lane == 2u) ? vec.z : vec.w));
    return (word >> byteShift) & 0xFFu;
}

bool sampleGlyph(uint ch, uint gx, uint gy) {
    if (ch < 32u || ch >= 128u || gx >= 5u || gy >= 7u) return false;
    uint2 g = kFont5x7[ch - 32u];
    if (gy < 6u) {
        uint bitIdx = (5u - gy) * 5u + (4u - gx);
        return ((g.x >> bitIdx) & 1u) != 0u;
    } else {
        uint bitIdx = 4u - gx;
        return ((g.y >> bitIdx) & 1u) != 0u;
    }
}

float3 encodeOutput(float3 srgbCol) {
    if (transferMode == 1u) {
        float3 lin = pow(max(srgbCol, 0.0f), 2.2f) * (180.0f / 10000.0f);
        float3 y = pow(max(lin, 0.0f), 0.1593017578125f);
        const float c1 = 0.8359375f, c2 = 18.8515625f, c3 = 18.6875f;
        return pow((c1 + c2 * y) / (1.0f + c3 * y), 78.84375f);
    } else if (transferMode == 2u) {
        return pow(max(srgbCol, 0.0f), 2.2f) * 2.25f;
    }
    return srgbCol;
}

[numthreads(8, 8, 1)]
void main(uint3 tid : SV_DispatchThreadID) {
    if (tid.x >= panelW || tid.y >= panelH) return;

    float4 dst = g_patch[tid.xy];
    uint x = tid.x, y = tid.y;

    bool isBorder  = (x < 2u || y < 2u || x + 2u >= panelW || y + 2u >= panelH);
    bool isHeader  = (compactMode == 0u && y >= 2u && y < 30u);
    bool isDivider = (compactMode == 0u && (y == 30u || y == 116u || y == 220u));

    float3 accent = (selectedMode == 0u) ? float3(0.76f, 0.40f, 0.98f)
                  : ((selectedMode == 2u) ? float3(0.20f, 0.72f, 0.98f)
                  : ((selectedMode == 3u) ? float3(0.18f, 0.90f, 0.58f)
                  : ((selectedMode == 4u) ? float3(0.98f, 0.68f, 0.18f)
                  : ((selectedMode == 5u) ? float3(0.98f, 0.36f, 0.24f)
                                          : float3(0.98f, 0.22f, 0.62f)))));
    float3 cardCol = isHeader ? float3(0.06f, 0.14f, 0.22f) : float3(0.04f, 0.06f, 0.09f);
    float  cardAlpha = isHeader ? 0.92f : 0.86f;

    if (isBorder) {
        cardCol = accent;
        cardAlpha = 0.96f;
    } else if (isDivider) {
        cardCol = float3(0.22f, 0.34f, 0.44f);
        cardAlpha = 0.85f;
    }

    // Highlight currently focused interactive row (selectedRow: 0=MODE, 1=VRR, 2=DFG_TARGET, 3=COLLECT_LOG, 4=HEADER_PROFILE)
    bool hdrFocused = ((headerPillFlags & 1u) != 0u);
    bool hdrPending = ((headerPillFlags & 2u) != 0u);
    bool hdrRdna2   = ((headerPillFlags & 4u) != 0u);
    bool hdrTech    = ((headerPillFlags & 8u) != 0u);
    float3 warnAmber = float3(1.00f, 0.78f, 0.20f);

    if (compactMode == 0u && !isBorder) {
        if (headerPillX1 > headerPillX0 && y >= 5u && y < 27u && x >= headerPillX0 && x < headerPillX1) {
            bool pb = (x == headerPillX0 || x + 1u == headerPillX1 || y == 5u || y == 26u);
            if (hdrFocused && x < headerPillX0 + 3u) {
                cardCol = hdrPending ? warnAmber : accent;
                cardAlpha = 0.98f;
            } else if (pb) {
                cardCol = hdrPending ? warnAmber : (hdrFocused ? accent : (hdrRdna2 ? float3(0.32f, 0.54f, 0.76f) : float3(0.22f, 0.34f, 0.46f)));
                cardAlpha = 0.96f;
            } else {
                cardCol = hdrPending
                    ? (hdrFocused ? float3(0.24f, 0.17f, 0.05f) : float3(0.16f, 0.12f, 0.04f))
                    : (hdrFocused ? float3(0.11f, 0.22f, 0.34f) : float3(0.08f, 0.16f, 0.25f));
                cardAlpha = 0.94f;
            }
        }
        if (selectedRow < 3u) {
            uint hlY0 = (selectedRow == 0u) ? 34u : ((selectedRow == 1u) ? 62u : 88u);
            uint hlY1 = hlY0 + 24u;
            if (y >= hlY0 && y < hlY1 && x >= 4u && x + 4u < panelW) {
                if (x < 8u) {
                    cardCol = accent;
                    cardAlpha = 0.96f;
                } else {
                    cardCol = float3(0.09f, 0.15f, 0.22f);
                    cardAlpha = 0.90f;
                }
            }
        } else if (selectedRow == 3u && y >= 253u && y < 266u && x >= 374u && x < 500u) {
            if (x < 377u) {
                cardCol = (telemetryEnabled != 0u) ? accent : float3(0.38f, 0.42f, 0.48f);
                cardAlpha = 0.96f;
            } else {
                cardCol = float3(0.09f, 0.15f, 0.22f);
                cardAlpha = 0.90f;
            }
        }
    }

    // Exact pill alignment for "MODE: [DFG] [2X] [3X] [4X] [5X] [6X]" (startX=14, pitch=12 px/char, panelW=480)
    // "[DFG]" cols 6..10 -> 82..148; "[2X]" 154..208; "[3X]" 214..268; "[4X]" 274..328; "[5X]" 334..388; "[6X]" 394..448
    if (compactMode == 0u && y >= 35u && y < 57u) {
        uint pillX0 = (selectedMode == 0u) ? 82u
                    : ((selectedMode == 2u) ? 154u
                    : ((selectedMode == 3u) ? 214u
                    : ((selectedMode == 4u) ? 274u
                    : ((selectedMode == 5u) ? 334u : 394u))));
        uint pillW  = (selectedMode == 0u) ? 66u : 54u;
        uint pillX1 = pillX0 + pillW;
        if (x >= pillX0 && x < pillX1) {
            bool pb = (x == pillX0 || x + 1u == pillX1 || y == 35u || y == 56u);
            float3 ac = (selectedMode == 0u) ? float3(0.48f, 0.20f, 0.72f)
                      : ((selectedMode == 2u) ? float3(0.10f, 0.52f, 0.82f)
                      : ((selectedMode == 3u) ? float3(0.08f, 0.62f, 0.38f)
                      : ((selectedMode == 4u) ? float3(0.80f, 0.44f, 0.08f)
                      : ((selectedMode == 5u) ? float3(0.80f, 0.20f, 0.12f)
                                              : float3(0.76f, 0.12f, 0.44f)))));
            cardCol = pb ? float3(0.95f, 0.98f, 1.0f) : ac;
            cardAlpha = 0.96f;
        }
    }

    float3 outRgb = lerp(dst.rgb, encodeOutput(cardCol), cardAlpha);

    uint rowIdx = 99u;
    uint rowY0 = 0u;
    uint charScale = 2u;
    uint startX = 14u;

    if (compactMode != 0u) {
        if (y >= 9u && y < 23u) { rowIdx = 0u; rowY0 = 9u; charScale = 2u; startX = 12u; }
    } else {
        if      (y >=   9u && y <  23u) { rowIdx = 0u; rowY0 =   9u; charScale = 2u; }
        else if (y >=  39u && y <  53u) { rowIdx = 1u; rowY0 =  39u; charScale = 2u; }
        else if (y >=  67u && y <  81u) { rowIdx = 2u; rowY0 =  67u; charScale = 2u; }
        else if (y >=  93u && y < 107u) { rowIdx =  3u; rowY0 =  93u; charScale = 2u; }
        else if (y >= 124u && y < 138u) { rowIdx =  4u; rowY0 = 124u; charScale = 2u; }
        else if (y >= 148u && y < 162u) { rowIdx =  5u; rowY0 = 148u; charScale = 2u; }
        else if (y >= 172u && y < 186u) { rowIdx =  6u; rowY0 = 172u; charScale = 2u; }
        else if (y >= 196u && y < 210u) { rowIdx =  7u; rowY0 = 196u; charScale = 2u; }
        else if (y >= 228u && y < 235u) { rowIdx =  8u; rowY0 = 228u; charScale = 1u; }
        else if (y >= 242u && y < 249u) { rowIdx =  9u; rowY0 = 242u; charScale = 1u; }
        else if (y >= 256u && y < 263u) { rowIdx = 10u; rowY0 = 256u; charScale = 1u; }
    }

    if (rowIdx < numRows && x >= startX) {
        uint pitch = 6u * charScale;
        uint relX = x - startX;
        uint col = relX / pitch;
        uint subX = (relX % pitch) / charScale;
        uint subY = (y - rowY0) / charScale;
        if (col < 80u && subX < 5u && subY < 7u) {
            uint ch = getChar(rowIdx, col);
            if (sampleGlyph(ch, subX, subY)) {
                float3 textCol = float3(0.96f, 0.98f, 1.0f);
                if (compactMode == 0u && rowIdx == 0u) {
                    if (col < 16u) textCol = accent;
                    else if (hdrPending) textCol = float3(1.00f, 0.85f, 0.32f);
                    else if (hdrFocused || hdrTech) textCol = float3(0.98f, 0.99f, 1.00f);
                    else textCol = hdrRdna2 ? float3(0.84f, 0.92f, 1.00f) : float3(0.68f, 0.78f, 0.88f);
                }
                else if (compactMode == 0u && rowIdx == 8u && hdrPending) textCol = warnAmber;
                else if (compactMode == 0u && rowIdx == 10u && col >= 50u) textCol = (telemetryEnabled == 0u) ? float3(0.38f, 0.42f, 0.48f) : ((selectedRow == 3u) ? float3(0.96f, 0.98f, 1.0f) : float3(0.72f, 0.80f, 0.88f));
                else if (compactMode == 0u && rowIdx >= 8u) textCol = float3(0.72f, 0.80f, 0.88f);
                outRgb = encodeOutput(textCol);
            }
        }
    }

    g_patch[tid.xy] = float4(outRgb, dst.a);
}
)HLSL";

    FILE* f = fopen(outHlsl.c_str(), "wb");
    fwrite(hlsl.data(), 1, hlsl.size(), f);
    fclose(f);

    std::string cmd = "\"" + dxcPath + "\" -T cs_6_6 -E main -O3 -Fo \"" + outDxbc + "\" \"" + outHlsl + "\"";
    STARTUPINFOA si = {}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    std::vector<char> buf(cmd.begin(), cmd.end()); buf.push_back('\0');
    if (!CreateProcessA(nullptr, buf.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
        printf("CreateProcessA failed\n"); return 1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD ec = 1; GetExitCodeProcess(pi.hProcess, &ec);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    if (ec != 0) { printf("DXC failed rc=%lu\n", ec); return 1; }

    FILE* bf = fopen(outDxbc.c_str(), "rb");
    fseek(bf, 0, SEEK_END); long sz = ftell(bf); fseek(bf, 0, SEEK_SET);
    std::vector<uint8_t> bin((size_t)sz);
    fread(bin.data(), 1, (size_t)sz, bf);
    fclose(bf);

    FILE* hdr = fopen(outHdr.c_str(), "wb");
    fprintf(hdr, "#pragma once\n#include <cstdint>\n\nstatic const uint8_t k_mfg_overlay_cs[%zu] = {\n", bin.size());
    for (size_t i = 0; i < bin.size(); i++) {
        if (i % 16 == 0) fprintf(hdr, "    ");
        fprintf(hdr, "0x%02X%s", bin[i], (i + 1 < bin.size()) ? "," : "");
        if (i % 16 == 15 || i + 1 == bin.size()) fprintf(hdr, "\n");
    }
    fprintf(hdr, "};\n");
    fclose(hdr);
    printf("Compiled pixel-perfect mfg_overlay_cs -> %zu bytes\n", bin.size());
    return 0;
}

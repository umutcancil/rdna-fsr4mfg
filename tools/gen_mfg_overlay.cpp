#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// Clean-room DX12 compute overlay shader generator (Home menu & compact badge)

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
    uint  activeMult;
    uint  compactMode;
    uint  transferMode;
    uint  numRows;
    uint  bgraSwap;
    uint  pad0;
    uint4 textPacked[20];
};
RWTexture2D<float4> g_patch : register(u0);
)HLSL";
    hlsl += buildFontTable();
    hlsl += R"HLSL(
uint getChar(uint row, uint col) {
    uint idx = row * 44u + col;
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
    bool isDivider = (compactMode == 0u && (y == 30u || y == 148u));

    float3 accent = (activeMult == 2u) ? float3(0.20f, 0.72f, 0.98f)
                  : ((activeMult == 3u) ? float3(0.18f, 0.90f, 0.58f)
                                        : float3(0.98f, 0.68f, 0.18f));
    float3 cardCol = isHeader ? float3(0.06f, 0.14f, 0.22f) : float3(0.04f, 0.06f, 0.09f);
    float  cardAlpha = isHeader ? 0.92f : 0.85f;

    if (isBorder) {
        cardCol = accent;
        cardAlpha = 0.96f;
    } else if (isDivider) {
        cardCol = float3(0.22f, 0.34f, 0.44f);
        cardAlpha = 0.85f;
    }

    // Exact pill alignment for "MODE:  [ 2X ] [ 3X ] [ 4X ]" (startX=12, pitch=12 px/char)
    // "[ 2X ]" = cols 7..12 -> x = 96..166; "[ 3X ]" = cols 14..19 -> x = 180..250; "[ 4X ]" = cols 21..26 -> x = 264..334
    if (compactMode == 0u && y >= 37u && y < 61u) {
        uint pillX0 = (activeMult == 2u) ? 92u : ((activeMult == 3u) ? 176u : 260u);
        uint pillX1 = pillX0 + 78u;
        if (x >= pillX0 && x < pillX1) {
            bool pb = (x == pillX0 || x + 1u == pillX1 || y == 37u || y == 60u);
            float3 ac = (activeMult == 2u) ? float3(0.10f, 0.52f, 0.82f)
                      : ((activeMult == 3u) ? float3(0.08f, 0.62f, 0.38f)
                                            : float3(0.80f, 0.44f, 0.08f));
            cardCol = pb ? float3(0.95f, 0.98f, 1.0f) : ac;
            cardAlpha = 0.96f;
        }
    }

    float3 outRgb = lerp(dst.rgb, encodeOutput(cardCol), cardAlpha);

    uint rowIdx = 99u;
    uint rowY0 = 0u;
    uint charScale = 2u;
    uint startX = 12u;

    if (compactMode != 0u) {
        if (y >= 9u && y < 23u) { rowIdx = 0u; rowY0 = 9u; charScale = 2u; startX = 12u; }
    } else {
        if      (y >=   9u && y <  23u) { rowIdx = 0u; rowY0 =   9u; charScale = 2u; }
        else if (y >=  42u && y <  56u) { rowIdx = 1u; rowY0 =  42u; charScale = 2u; }
        else if (y >=  72u && y <  86u) { rowIdx = 2u; rowY0 =  72u; charScale = 2u; }
        else if (y >=  96u && y < 110u) { rowIdx = 3u; rowY0 =  96u; charScale = 2u; }
        else if (y >= 120u && y < 134u) { rowIdx = 4u; rowY0 = 120u; charScale = 2u; }
        else if (y >= 156u && y < 163u) { rowIdx = 5u; rowY0 = 156u; charScale = 1u; }
        else if (y >= 169u && y < 176u) { rowIdx = 6u; rowY0 = 169u; charScale = 1u; }
    }

    if (rowIdx < numRows && x >= startX) {
        uint pitch = 6u * charScale;
        uint relX = x - startX;
        uint col = relX / pitch;
        uint subX = (relX % pitch) / charScale;
        uint subY = (y - rowY0) / charScale;
        if (col < 44u && subX < 5u && subY < 7u) {
            uint ch = getChar(rowIdx, col);
            if (sampleGlyph(ch, subX, subY)) {
                float3 textCol = float3(0.96f, 0.98f, 1.0f);
                if (compactMode == 0u && rowIdx == 0u) textCol = accent;
                else if (compactMode == 0u && rowIdx >= 5u) textCol = float3(0.72f, 0.80f, 0.88f);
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

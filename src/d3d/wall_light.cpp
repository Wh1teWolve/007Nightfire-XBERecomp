#include "d3d/wall_light.h"

#include <bit>
#include <cstring>
#include <fstream>
#include <string_view>
#include <utility>

#include "core/log.h"
#include "gpu/texture.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

namespace gpu::wall_light {

namespace {

constexpr int kStage = 3;
constexpr char kMagic[] = "NFWL";  // then the picture's side, then its DXT1
constexpr uint32_t kLargest = 4096, kDxt1 = 0x0C;
constexpr uint32_t kLaid = 0x4C57464E;  // in a setting of stage 3 that only bump maps read
constexpr uint32_t kLinear = 2, kClamp = 3;

uint32_t g_header = 0, g_pixels = 0;
bool g_there = false;
std::unordered_set<uint32_t> g_walls;

bool InsertAfter(std::string& s, std::string_view at, std::string_view text) {
    size_t p = s.find(at);
    if (p == std::string::npos) return false;
    s.insert(p + at.size(), text);
    return true;
}

constexpr const char* kOut = "    float3 wall_at : TEXCOORD13;  // the place in the light's picture, how bright the game has it\n";

}  // namespace

bool Loaded() { return g_there; }
void SetWalls(std::unordered_set<uint32_t> textures) { g_walls = std::move(textures); }

void Load(const std::wstring& file) {
    g_there = false;
    g_walls.clear();
    if (file.empty()) return;
    std::ifstream in(file, std::ios::binary);
    char magic[4] = {};
    uint32_t side = 0;
    in.read(magic, 4).read(reinterpret_cast<char*>(&side), 4);
    if (!in || std::memcmp(magic, kMagic, 4) || side < 64 || side > kLargest || !std::has_single_bit(side)) {
        LOGR("wall light: the map has none");
        return;
    }
    constexpr uint32_t kHeaderSize = 20, kPage = 0x1000;
    if (!g_header) g_header = mem::AllocSystem(kHeaderSize);
    if (!g_pixels) g_pixels = mem::AllocSystem(kLargest * kLargest / 2, kPage);
    if (!g_header || !g_pixels) {
        LOGR("wall light: no memory for it");
        return;
    }
    in.read(static_cast<char*>(kernel::HostPtr(g_pixels)), side * side / 2);
    constexpr uint32_t kTexture = 0x00040001, kTwoDimensions = 0x29, kOneLevel = 1 << 16;
    uint32_t log = uint32_t(std::countr_zero(side));
    const uint32_t words[] = {kTexture, mem::PhysicalFromVirtual(g_pixels), 0, kDxt1 << 8 | kTwoDimensions | kOneLevel | log << 20 | log << 24, 0};
    for (uint32_t i = 0; i < std::size(words); i++) kernel::W32(g_header + i * 4, words[i]);
    MarkDirty(g_header);
    g_there = bool(in);
    LOGR("wall light: a picture %u wide%s", side, g_there ? "" : ", cut short");
}

Lay::Lay(State& s) {
    if (!g_there || s.textures[kStage] || !g_walls.contains(s.textures[0])) return;
    on_ = &s;
    texture_ = s.textures[kStage];
    stage_ = s.tss[kStage];
    s.textures[kStage] = g_header;
    auto& t = s.tss[kStage];
    t[kTssAddressU] = t[kTssAddressV] = kClamp;
    t[kTssMagFilter] = t[kTssMinFilter] = kLinear;
    t[kTssMipFilter] = t[kTssMipLodBias] = t[kTssMaxMipLevel] = 0;
    t[kTssBumpEnvLOffset] = kLaid;
}

Lay::~Lay() {
    if (!on_) return;
    on_->textures[kStage] = texture_;
    on_->tss[kStage] = stage_;
}

bool On(const State& s) { return s.textures[kStage] && s.tss[kStage][kTssBumpEnvLOffset] == kLaid; }

// the program adds the light of shots and explosions to a corner's colour, which is now nothing by itself
std::string VertexHlsl(std::string s) {
    constexpr std::string_view kColour = "    i.v2 = ri.v2;\n";
    size_t at = s.find(kColour);
    bool fits = at != std::string::npos;
    if (fits) s.replace(at, kColour.size(), "    i.v2 = 0;\n");
    bool shaded = s.find("((i.v2).xyzw), ((c[103]).xyzw)") != std::string::npos;
    fits = fits && InsertAfter(s, "    float fogamt : TEXCOORD4;\n", kOut);
    fits = fits && InsertAfter(s, "    o.pos = q;\n",
                               std::string("    {\n        float4 two = round(ri.v2 * 255);\n        o.wall_at = float3((two.xz * 256 + two.yw) / 65535, ") +
                                   (shaded ? "c[103].x" : "1") + ");\n    }\n");
    if (!fits) LOGE("renderer: a vertex shader no longer fits wall_light::VertexHlsl");
    return s;
}

std::string PixelHlsl(std::string s) {
    bool fits = InsertAfter(s, "    float fogamt : TEXCOORD4;\n", kOut);
    fits = fits && InsertAfter(s, "    float4 v0 = i.d0, v1 = i.d1;\n",
                               "    v0 = float4(saturate(v0.rgb + tex3.SampleLevel(smp3, i.wall_at.xy, 0).rgb * i.wall_at.z), 1);\n");
    if (!fits) LOGE("renderer: a pixel shader no longer fits wall_light::PixelHlsl");
    return s;
}

}  // namespace gpu::wall_light

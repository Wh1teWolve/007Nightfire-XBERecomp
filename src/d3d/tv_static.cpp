#include "d3d/tv_static.h"

#include <algorithm>
#include <atomic>
#include <cstring>

#include "common/options.h"
#include "core/log.h"
#include "d3d/sky_hlsl.h"
#include "d3d/tv_static_hlsl.h"
#include "gpu/texture.h"

namespace gpu::tv {

namespace {

constexpr uint32_t kMost = 16;  // pictures: a level has one texture of static, of four
std::atomic<uint32_t> g_textures[kMost];
std::atomic<uint32_t> g_data[kMost];  // their pixels: the game may draw them with a copy of the header
std::atomic<uint32_t> g_count{0};

constexpr const char* kOuts = "    float fogamt : TEXCOORD4;\n";
constexpr const char* kPixelMain = "float4 main(VOut i, bool front";
constexpr const char* kFetched = "float4 t0 = ";
constexpr const char* kReturn = "return outc;\n}\n";
constexpr float kCover = 0.85f;  // of the pixel, as a sprite's: how little TAA keeps of last frame's snow

}  // namespace

void Show(const uint32_t* textures, uint32_t count) {
    count = std::min(count, kMost);
    if (count == g_count.load(std::memory_order_relaxed) &&
        std::equal(textures, textures + count, g_textures, [](uint32_t a, const std::atomic<uint32_t>& b) { return a == b; })) {
        return;
    }
    g_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        TextureDesc d;
        g_textures[i] = textures[i];
        g_data[i] = Describe(textures[i], d) ? d.data : 0;
    }
    g_count = count;
}

bool Static(const State& s, const Assembled& a) {
    uint32_t count = g_count.load(std::memory_order_relaxed);
    if (!count || !s.textures[0] || !(a.regs & 1) || a.pretransformed || !game::Opt().modern_terminals) return false;
    TextureDesc d;
    bool described = false;
    for (uint32_t i = 0; i < count; i++) {
        if (g_textures[i].load(std::memory_order_relaxed) == s.textures[0]) return true;
        if (!described) described = true, d.data = Describe(s.textures[0], d) ? d.data : 0;
        if (d.data && g_data[i].load(std::memory_order_relaxed) == d.data) return true;
    }
    return false;
}

std::string PixelHlsl(std::string s) {
    size_t outs = s.find(kOuts);
    size_t fetched = s.find(kFetched);
    size_t entry = s.find(kPixelMain);
    bool fits = outs != std::string::npos && fetched != std::string::npos && entry != std::string::npos && fetched > entry;
    size_t end = fits ? s.find('\n', fetched) : std::string::npos;
    if (!fits || end == std::string::npos) {
        LOGE("renderer: a pixel shader no longer fits tv::PixelHlsl");
        return s;
    }
    s.insert(end + 1, "t0 = TvStatic(t0, tc0.xy, i.sky_at, surf.w);\n");
    s.insert(entry, kTvHlsl);
    s.insert(s.find('\n', outs) + 1, sky::kSkyOutHlsl);
    return s;
}

std::string CoverHlsl(std::string s) {
    size_t at = s.rfind(kReturn);
    if (at == std::string::npos) {
        LOGE("renderer: a pixel shader no longer fits tv::CoverHlsl");
        return s;
    }
    s.insert(at, "scene_out.z = max(scene_out.z, " + std::to_string(kCover) + ");\n");
    return s;
}

}  // namespace gpu::tv

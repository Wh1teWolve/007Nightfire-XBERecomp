#include "d3d/glass.h"

#include <algorithm>
#include <iterator>

#include "common/options.h"
#include "core/log.h"
#include "d3d/glass_hlsl.h"
#include "d3d/gold.h"
#include "d3d/gold_hlsl.h"

namespace gpu::glass {

namespace {

// Where the glass is on each texture, its middle and its half width and height; then its coating's color at the edge,
// with how much of the room's own color stays under it, and where one looks straight at it; last how far out the glass
// goes, with a rim from there on, how much of the texture's own color shows, and how strong the highlight is that shows
// whichever way one looks.
struct LensPlace {
    surfaces::Kind kind;
    const char* hlsl;
};
constexpr LensPlace kLenses[] = {
    // dark orange, in a rim: the crossbow
    {surfaces::Kind::Lens,
     "float4(0.5, 0.5, 0.42, 0.42), float4(0.46, 0.19, 0.05, 0.12), float3(0.54, 0.26, 0.07), 0.8, 1, 0.5"},
    // dark ruby
    {surfaces::Kind::LensAims,
     "float4(0.5, 0.5, 0.49, 0.49), float4(0.32, 0.05, 0.07, 0.15), float3(0.36, 0.06, 0.05), 1, 0.3, 0"},
    // dark grey blue
    {surfaces::Kind::LensSniper,
     "float4(0.1875, 0.9375, 0.06, 0.06), float4(0.27, 0.31, 0.37, 0.2), float3(0.2, 0.23, 0.28), 1, 1, 1"},
    // dim violet to blue and green
    {surfaces::Kind::LensRifle,
     "float4(0.9375, 0.783, 0.06, 0.06), float4(0.36, 0.55, 0.48, 1), float3(0.47, 0.39, 0.65), 1, 0.8, 0"},
    // dark green
    {surfaces::Kind::LensRocket,
     "float4(0.89, 0.845, 0.1, 0.15), float4(0.13, 0.3, 0.06, 0.1), float3(0.05, 0.32, 0.11), 1, 1, 0"},
    // dark, in a rim
    {surfaces::Kind::LensGrenade,
     "float4(0.125, 0.875, 0.112, 0.112), float4(0.19, 0.22, 0.26, 0.17), float3(0.14, 0.17, 0.21), 0.78, 1, 0.7"},
};

// the red sight as its picture has it, soft border, gleam and all, lit from behind
constexpr const char* kRedSight = R"({ float from = length(frac(i.tc0.xy / i.tc0.w) * 256 - float2(209.5, 64));
cur.rgb = max(cur.rgb, t0.rgb * 0.7 * (1 - smoothstep(11, 13, from))); }
)";

// a light of our own models: its picture as it is, however dark the place, a little brighter where lit
constexpr const char* kGlow = "cur.rgb = max(cur.rgb * 1.3, t0.rgb);\n";

const LensPlace* PlaceOf(uint32_t kind) {
    auto it = std::ranges::find(kLenses, surfaces::Kind(kind), &LensPlace::kind);
    return it != std::end(kLenses) ? it : nullptr;
}

float g_lamp = 0;

}  // namespace

void See(const SceneView& v) { g_lamp = float(v.lamp); }

float Lamp() { return g_lamp; }

bool Glass(const State& s, uint32_t surface) {
    // the marker is drawn only with the setting on
    return surface == uint32_t(surfaces::Kind::Glass) && !s.ps && !s.textures[gold::kRoomStage];
}

std::string PixelHlsl(std::string s) {
    size_t entry = s.find("float4 main(VOut i, bool front");
    size_t end = s.rfind("outc.rgb = saturate(outc.rgb);\n");
    if (entry == std::string::npos || end == std::string::npos) {
        LOGE("renderer: a pixel shader no longer fits glass::PixelHlsl");
        return s;
    }
    s.insert(end, "outc = Glass(i.pos.xy, i.tc0.xy / i.tc0.w, t0.r, v0);\n");
    s.insert(entry, kGlassHlsl);
    return s;
}

uint32_t Lens(const State& s, const Assembled& a, uint32_t surface) {
    if (surface == uint32_t(surfaces::Kind::Glow)) return gold::Fits(s, a) ? surface : 0;  // with any settings
    return game::Opt().scope_glass && (PlaceOf(surface) || surface == uint32_t(surfaces::Kind::LensP90)) && gold::Fits(s, a) ? surface : 0;
}

std::string LensPixelHlsl(std::string s, uint32_t kind) {
    constexpr std::string_view kOuts = "    float fogamt : TEXCOORD4;\n";
    if (kind == uint32_t(surfaces::Kind::Glow)) {
        if (size_t at = s.find("float4 outc = "); at != std::string::npos) s.insert(at, kGlow);
        return s;
    }
    if (kind == uint32_t(surfaces::Kind::LensP90)) {
        if (size_t at = s.find("float4 outc = "); at != std::string::npos) s.insert(at, kRedSight);
        return s;
    }
    const LensPlace* place = PlaceOf(kind);
    size_t outs = s.find(kOuts), entry = s.find("float4 main(VOut i, bool front"), end = s.find("float4 outc = ");
    if (!place || outs == std::string::npos || entry == std::string::npos || end == std::string::npos) {
        LOGE("renderer: a pixel shader no longer fits glass::LensPixelHlsl");
        return s;
    }
    s.insert(end, std::string("cur.rgb = Lens(i, cur.rgb, t0.rgb, v0.rgb, ") + place->hlsl + ", surf.w);\n");
    if (s.find("float3 GoldRoom(") != std::string::npos) {  // steel round the glass: gold::PixelHlsl brought them
        s.insert(entry, kLensHlsl);
        return s;
    }
    s.insert(entry, std::string(gold::kGoldPixelHlsl) + kLensHlsl);
    s.insert(outs + kOuts.size(), gold::kGoldOutHlsl);
    return s;
}

}  // namespace gpu::glass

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
// goes, with a rim from there on, how much of the texture's own color shows, how strong the highlight is that shows
// whichever way one looks, and whether the glass lies over the texture as it is.
struct LensPlace {
    surfaces::Kind kind;
    const char* hlsl;
};
constexpr LensPlace kLenses[] = {
    // dark orange, in a rim: the crossbow
    {surfaces::Kind::Lens,
     "float4(0.5, 0.5, 0.42, 0.42), float4(0.46, 0.19, 0.05, 0.12), float3(0.54, 0.26, 0.07), 0.8, 1, 0.5, 0"},
    // dark ruby
    {surfaces::Kind::LensAims,
     "float4(0.5, 0.5, 0.49, 0.49), float4(0.32, 0.05, 0.07, 0.15), float3(0.36, 0.06, 0.05), 1, 0.3, 0, 0"},
    // dark grey blue
    {surfaces::Kind::LensSniper,
     "float4(0.1875, 0.9375, 0.06, 0.06), float4(0.27, 0.31, 0.37, 0.2), float3(0.2, 0.23, 0.28), 1, 1, 1, 0"},
    // RetroWars's own picture of the glass, gleams and all, with the room over it: blue, amber or violet
    {surfaces::Kind::LensAug,
     "float4(0.828, 0.724, 0.062, 0.062), float4(0.27, 0.34, 0.44, 0.3), float3(0.16, 0.24, 0.34), 1, 0, 0.6, 1"},
    {surfaces::Kind::LensL85a1,
     "float4(0.802, 0.409, 0.072, 0.072), float4(0.27, 0.34, 0.44, 0.3), float3(0.16, 0.24, 0.34), 1, 0, 0.6, 1"},
    {surfaces::Kind::LensTar21,
     "float4(0.152, 0.587, 0.063, 0.063), float4(0.36, 0.31, 0.17, 0.3), float3(0.25, 0.21, 0.11), 1, 0, 0.6, 1"},
    {surfaces::Kind::LensRpg7,
     "float4(0.246, 0.278, 0.074, 0.074), float4(0.34, 0.31, 0.44, 0.3), float3(0.26, 0.23, 0.36), 1, 0, 0.6, 1"},
    {surfaces::Kind::LensXm8,
     "float4(0.641, 0.744, 0.044, 0.044), float4(0.34, 0.31, 0.44, 0.3), float3(0.26, 0.23, 0.36), 1, 0, 0.6, 1"},
    {surfaces::Kind::LensDragunov,
     "float4(0.257, 0.751, 0.1, 0.1), float4(0.34, 0.31, 0.44, 0.3), float3(0.26, 0.23, 0.36), 1, 0, 0.6, 1"},
    {surfaces::Kind::LensAw50f,
     "float4(0.158, 0.466, 0.054, 0.054), float4(0.27, 0.34, 0.44, 0.3), float3(0.16, 0.24, 0.34), 1, 0, 0.6, 1"},
    // dark grey blue as the sniper's; where tools/gadgets/make_grapple_gun.py says it put it
    {surfaces::Kind::LensGrapple,
     "float4(0.70801, 0.69727, 0.02344, 0.04688), float4(0.27, 0.31, 0.37, 0.2), float3(0.2, 0.23, 0.28), 1, 1, 1, 0"},
    // the same on the SG 552 of our own, where tools/gadgets/make_weapons.py says it put it
    {surfaces::Kind::LensSg,
     "float4(0.954, 0.954, 0.04, 0.04), float4(0.27, 0.31, 0.37, 0.2), float3(0.2, 0.23, 0.28), 1, 1, 1, 0"},
    // amber and violet, the crossbow's and the grenade launcher's of our own, there too
    {surfaces::Kind::LensBow,
     "float4(0.963, 0.947, 0.03, 0.03), float4(0.46, 0.19, 0.05, 0.12), float3(0.5, 0.2, 0.05), 1, 0.6, 1, 0"},
    {surfaces::Kind::LensMgl,
     "float4(0.963, 0.947, 0.03, 0.03), float4(0.34, 0.31, 0.44, 0.25), float3(0.24, 0.19, 0.38), 1, 0.6, 1, 0"},
    // the rocket launchers' of our own, there too: the picture's glass with its marks, the room over it
    {surfaces::Kind::LensLauncher,
     "float4(0.963, 0.947, 0.03, 0.03), float4(0.27, 0.3, 0.33, 0.2), float3(0.13, 0.15, 0.17), 1, 0, 0.6, 1"},
    // red, the AIMS-20's of our own, there too
    {surfaces::Kind::LensXm,
     "float4(0.963, 0.947, 0.03, 0.03), float4(0.23, 0.035, 0.033, 0.15), float3(0.26, 0.035, 0.03), 1, 0.6, 1, 0"},
    // black, the AI AW's: on the tactical sniper and the covert one (his ask)
    {surfaces::Kind::LensAiAw,
     "float4(0.841, 0.718, 0.138, 0.138), float4(0.22, 0.22, 0.23, 0), float3(0.1, 0.1, 0.105), 1, 0, 0.6, 1"},
    // dim violet to blue and green
    {surfaces::Kind::LensRifle,
     "float4(0.9375, 0.783, 0.06, 0.06), float4(0.36, 0.55, 0.48, 1), float3(0.47, 0.39, 0.65), 1, 0.8, 0, 0"},
    // dark green
    {surfaces::Kind::LensRocket,
     "float4(0.89, 0.845, 0.1, 0.15), float4(0.13, 0.3, 0.06, 0.1), float3(0.05, 0.32, 0.11), 1, 1, 0, 0"},
    // dark, in a rim
    {surfaces::Kind::LensGrenade,
     "float4(0.125, 0.875, 0.112, 0.112), float4(0.19, 0.22, 0.26, 0.17), float3(0.14, 0.17, 0.21), 0.78, 1, 0.7, 0"},
};

// the red sight as its picture has it, soft border, gleam and all, lit from behind
constexpr const char* kRedSight = R"({ float from = length(frac(i.tc0.xy / i.tc0.w) * 256 - float2(209.5, 64));
cur.rgb = max(cur.rgb, t0.rgb * 0.7 * (1 - smoothstep(11, 13, from))); }
)";
// RetroWars's P90's dot is a dull red on its picture: lit as bright as the PC one's, its rim soft
constexpr const char* kRwRedSight = R"({ float from = length(frac(i.tc0.xy / i.tc0.w) * 256 - float2(117.5, 231.5));
cur.rgb = max(cur.rgb, float3(0.9, 0.035, 0.09) * 0.7 * saturate(t0.r * 3) * (1 - smoothstep(3.5, 5.5, from))); }
)";

// the minigun's sight has a screw's cross for a lens: in the middle of its rings a dark tube with a rim, lit from the
// upper left as the picture is, and deep in it the PC's P90's red dot, small, with its darker rim and its gleam
constexpr const char* kMinigunSight = R"({ float2 o = frac(i.tc0.xy / i.tc0.w) * 256 - float2(129.5, 24);
float r = length(o), side = dot(o, float2(-0.55, -0.83)) / max(r, 0.01);
float lit = dot(cur.rgb, 1) / max(dot(t0.rgb, 1), 0.06);
float rim = exp(-pow((r - 7.6) / 0.6, 2)) - exp(-pow((r - 6.3) / 0.6, 2));
float3 metal = 0.1 * max(1 + side * rim * 1.3, 0.15) * float3(0.94, 0.97, 1);
float3 eye = lerp(metal, float3(0.007, 0.008, 0.011) + 0.02 * saturate(side) * smoothstep(2.5, 5, r), 1 - smoothstep(5, 5.8, r));
cur.rgb = lerp(cur.rgb, eye * lit, 1 - smoothstep(7.8, 8.6, r));
float gleam = smoothstep(0.8, 0.95, dot(o, float2(-0.6, 0.8)) / max(r, 0.01)) * exp(-pow((r - 3.1) / 0.35, 2));
float3 red = lerp(float3(0.42, 0.012, 0.03), float3(0.9, 0.032, 0.094), 1 - smoothstep(1.4, 1.9, r)) * 0.85;
cur.rgb = max(cur.rgb, max(red * (1 - smoothstep(2.2, 2.8, r)), gleam * 0.3)); }
)";

// a light of our own models: its picture as it is, however dark the place, a little brighter where lit
constexpr const char* kGlow = "cur.rgb = max(cur.rgb * 1.3, t0.rgb);\n";

const char* RedDot(uint32_t kind) {
    switch (surfaces::Kind(kind)) {
        case surfaces::Kind::LensP90: return kRedSight;
        case surfaces::Kind::LensRwP90: return kRwRedSight;
        case surfaces::Kind::LensMinigun: return kMinigunSight;
        default: return nullptr;
    }
}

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
    return game::Opt().scope_glass && (PlaceOf(surface) || RedDot(surface)) && gold::Fits(s, a) ? surface : 0;
}

std::string LensPixelHlsl(std::string s, uint32_t kind) {
    constexpr std::string_view kOuts = "    float fogamt : TEXCOORD4;\n";
    if (kind == uint32_t(surfaces::Kind::Glow)) {
        if (size_t at = s.find("float4 outc = "); at != std::string::npos) s.insert(at, kGlow);
        return s;
    }
    if (const char* dot = RedDot(kind)) {
        if (size_t at = s.find("float4 outc = "); at != std::string::npos) s.insert(at, dot);
        return s;
    }
    const LensPlace* place = PlaceOf(kind);
    size_t outs = s.find(kOuts), entry = s.find("float4 main(VOut i, bool front"), end = s.find("float4 outc = ");
    if (!place || outs == std::string::npos || entry == std::string::npos || end == std::string::npos) {
        LOGE("renderer: a pixel shader no longer fits glass::LensPixelHlsl");
        return s;
    }
    s.insert(end, std::string("cur.rgb = Lens(i, cur.rgb, t0.rgb, v0.rgb, ") + place->hlsl + ", surf.w);\n");
    const bool sight = kind == uint32_t(surfaces::Kind::LensXm);
    const std::string lens = std::string(kLensHlsl) + (sight ? kAimsSightHlsl : "");
    if (sight) s.insert(s.find("float4 outc = "), "cur.rgb = AimsSight(i, cur.rgb, float4(0.963, 0.947, 0.03, 0.03));\n");
    if (s.find("float3 GoldRoom(") != std::string::npos) {  // steel round the glass: gold::PixelHlsl brought them
        s.insert(entry, lens);
        return s;
    }
    s.insert(entry, std::string(gold::kGoldPixelHlsl) + lens);
    s.insert(outs + kOuts.size(), gold::kGoldOutHlsl);
    return s;
}

}  // namespace gpu::glass

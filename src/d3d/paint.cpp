#include "d3d/paint.h"

#include <string_view>

#include "common/options.h"

namespace gpu::paint {

namespace {

constexpr int kMirrorStage = 1;
constexpr uint32_t kMirrorSide = 256;  // the sphere map's, in console pixels
constexpr uint32_t kInverseSourceAlpha = 0x303;

// c: the game's pixel; room: the sphere map; much: how much of it the game adds, more toward the edges; near: 0 in the fog
constexpr const char* kPaintHlsl = R"(float4 Paint(float4 c, float3 room, float much, float near, bool see_through) {
    float light = dot(room, float3(0.299, 0.587, 0.114));
    // a little over the game's own: a bright sky must not wash the paint out
    float3 shine = room * (0.6 + 0.5 * light) * (much > 0 ? 0.01 + 0.45 * much : 0) * near;
    shine = saturate(shine);
    if (!see_through) return float4(1 - (1 - saturate(c.rgb)) * (1 - shine), c.a);
    // on a window the mirrored light does not fade with the glass
    float bright = max(shine.r, max(shine.g, shine.b)), a = c.a + (1 - c.a) * bright;
    return float4((1 - (1 - saturate(c.rgb)) * (1 - shine)) * c.a + shine * (1 - c.a), a) / float4(max(a, 1e-4).xxx, 1);
}
)";

}  // namespace

Look Mirrors(const State& s, const StageInfo& stages) {
    if (!game::Opt().shiny_cars || !s.ps || !stages.rt[kMirrorStage]) return kNone;
    TextureDesc d;
    if (!Describe(s.textures[kMirrorStage], d) || d.width != kMirrorSide || d.height != kMirrorSide) return kNone;
    bool blended = SimpleState(s, kMBlendEnable) && SimpleState(s, kMDestBlend) == kInverseSourceAlpha;
    return blended ? kSeeThrough : kSolid;
}

std::string PixelHlsl(std::string s, Look look) {
    // only the combiner that adds the sphere map by the vertex's alpha is a car's paint
    size_t entry = s.find("float4 main(VOut i, bool front"), end = s.rfind("outc.rgb = saturate(outc.rgb);\n");
    if (s.find("v0.aaa * t1.rgb") == std::string::npos || entry == std::string::npos || end == std::string::npos) return s;
    s.insert(end, std::string("outc = Paint(outc, t1.rgb, v0.a, saturate(i.fogamt), ") +
                      (look == kSeeThrough ? "true" : "false") + ");\n");
    s.insert(entry, kPaintHlsl);
    return s;
}

}  // namespace gpu::paint

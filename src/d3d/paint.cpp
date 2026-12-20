#include "d3d/paint.h"

#include <string_view>

#include "common/options.h"
#include "d3d/surfaces.h"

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

// The ice's picture is clear where the ice is, solid where snow lies on it, and the game shows its sky picture through
// the clear parts. Blurred it tells ice from snow (its own levels are too few for that), sharp it gives the frost and
// scratches.
constexpr std::string_view kSkyOnIce = "float4 t1 = tex1.Sample(";
constexpr std::string_view kMixed = "t1.rgb * (1 - saturate(t0.aaa))";
constexpr const char* kIceTint = "t1.rgb = float3(0.42, 0.55, 0.66);\n";
// Their slopes are the ice's normal map: across the view and away along it, for which the ground lies evenly under its
// picture. The scene's alpha takes all three to ice_hlsl.h: of two by two pixels two hold how much is mirrored, the
// right upper one the slope across, the left lower one that away, 0.5 for level.
constexpr const char* kIceMirror = R"({
    float2 uv = (tc0.xy / tc0.w) + texsize[0].zw, right = ddx(uv), down = ddy(uv);
    float soft = 1, sharp = 1 - t0.a;
    for (int k = 0; k < 16; k++) {
        float2 to = (float2(k & 3, k >> 2) - 1.5) * 11;  // pixels
        soft -= tex0.SampleBias(smp0, uv + to.x * right + to.y * down, 3.5).a / 16;
    }
    float much = smoothstep(0.02, 0.14, soft) * clamp(0.8 + 1.2 * (sharp - soft), 0.5, 1);
    float2 away = -down * texsize[0].xy;
    away /= max(length(away), 1e-6);
    float2 across = float2(away.y, -away.x);
    if (dot(across, right * texsize[0].xy) < 0) across = -across;
    uint2 of = uint2(i.pos.xy) & 1;
    // from a softer level of the picture, two texels apart, so that one texel's grain and its compression make no noise
    float2 to = (of.x ? across : away) * 2 / texsize[0].xy;
    float4 a = tex0.SampleGrad(smp0, uv - to, right * 2, down * 2), b = tex0.SampleGrad(smp0, uv + to, right * 2, down * 2);
    float step = b.a - a.a + dot(b.rgb - a.rgb, 0.33);
    float lean = 0.5 + 0.5 * step / (0.25 + abs(step));
    outc.a = of.x == of.y ? much : lean;
}
)";

std::string IceHlsl(std::string s, Look look) {
    size_t sky = s.find(kSkyOnIce), end = s.rfind("outc.rgb = saturate(outc.rgb);\n");
    if (sky == std::string::npos || end == std::string::npos || s.find(kMixed) == std::string::npos) return s;
    if (look == kIce) s.insert(end, kIceMirror);
    s.insert(s.find('\n', sky) + 1, kIceTint);
    return s;
}

}  // namespace

Look Mirrors(const State& s, const StageInfo& stages, bool scene) {
    if (stages.surface == uint32_t(surfaces::Kind::LakeIce) && game::Opt().shiny_cars && s.ps && s.textures[1]) {
        return scene ? kIce : kIceFar;
    }
    if (!game::Opt().shiny_cars || !s.ps || !stages.rt[kMirrorStage]) return kNone;
    TextureDesc d;
    if (!Describe(s.textures[kMirrorStage], d) || d.width != kMirrorSide || d.height != kMirrorSide) return kNone;
    bool blended = SimpleState(s, kMBlendEnable) && SimpleState(s, kMDestBlend) == kInverseSourceAlpha;
    return blended ? kSeeThrough : kSolid;
}

std::string PixelHlsl(std::string s, Look look) {
    if (look == kIce || look == kIceFar) return IceHlsl(std::move(s), look);
    // only the combiner that adds the sphere map by the vertex's alpha is a car's paint
    size_t entry = s.find("float4 main(VOut i, bool front"), end = s.rfind("outc.rgb = saturate(outc.rgb);\n");
    if (s.find("v0.aaa * t1.rgb") == std::string::npos || entry == std::string::npos || end == std::string::npos) return s;
    s.insert(end, std::string("outc = Paint(outc, t1.rgb, v0.a, saturate(i.fogamt), ") +
                      (look == kSeeThrough ? "true" : "false") + ");\n");
    s.insert(entry, kPaintHlsl);
    return s;
}

void KeyIce(PsoKey& k, Look look) {
    if (look != kIce) return;
    k.blend = 0;  // the game blends it by an alpha of 1
    k.wmask = 0xF;
}

}  // namespace gpu::paint

#pragma once

// src/d3d/dynamic_lights.cpp puts these in the world's shaders.
namespace gpu::lights {

constexpr const char* kOutHlsl = "    float3 lit_at : TEXCOORD13;  // in the world\n";

// lt[0..3]: a light's place and how fast it fades; lt[4..7]: its colour; from lt[8], two for each of the vehicles'
// beams: its place and strength, 0 after the last; the way it points and whether its lamps are cold
constexpr const char* kLightsHlsl = R"(static const float3 kBeam = float3(0.62, 0.58, 0.50), kColdBeam = float3(0.46, 0.54, 0.68);
static const float kBeamReach = 75;
static const float kMostGlow = 0.6, kMostBeam = 1;
static const float kGrain = 0.18;  // how far the snow's own picture tilts it, in units of the world

// the surface's slope, its picture's light and dark taken for height; it faces the viewer
float3 LitNormal(float3 at, float2 uv, float near) {
    float3 right = ddx(at), down = ddy(at);
    float3 n = normalize(cross(right, down));
    float3 luma = float3(0.299, 0.587, 0.114);
    float2 ux = ddx(uv), uy = ddy(uv);
    float h = dot(tex0.SampleGrad(smp0, uv, ux, uy).rgb, luma);
    float hx = dot(tex0.SampleGrad(smp0, uv + ux, ux, uy).rgb, luma) - h;
    float hy = dot(tex0.SampleGrad(smp0, uv + uy, ux, uy).rgb, luma) - h;
    float3 r1 = cross(down, n), r2 = cross(n, right);
    float area = dot(right, r1);
    float3 slope = sign(area) * (hx * r1 + hy * r2);
    return normalize(abs(area) * n - kGrain * near * slope);
}

// round the edge of a light's side: bare facets would show where a lamp skims them
float Facing(float3 n, float3 to) { return saturate(0.35 + 0.65 * dot(n, to)); }

float3 LightsAt(float3 at, float2 uv) {
    float px = length(fwidth(at));
    float3 n = LitNormal(at, uv, saturate(1 - px * 8) * saturate(px * 300));  // not far off, nor on the gun in hand
    float3 sum = 0;
    for (int k = 0; k < 4; k++) {
        float3 to = lt[k].xyz - at;
        float d2 = dot(to, to), left = max(0, 1 - d2 * lt[k].w);
        sum += lt[4 + k].rgb * left * Facing(n, to * rsqrt(max(d2, 1e-4))) * 1.25;
    }
    // several missiles at once would burn the snow white
    float most = max(sum.r, max(sum.g, sum.b));
    sum *= kMostGlow * (1 - exp(-most / kMostGlow)) / max(most, 1e-4);
    float3 beams = 0;
    for (int b = 8; b < 24 && lt[b].w > 0; b += 2) {
        float3 ahead = lt[b + 1].xyz, from = at - lt[b].xyz;
        float f = dot(from, ahead), d = length(from);
        if (f <= 0 || d >= kBeamReach) continue;
        float3 side = normalize(cross(float3(0, 1, 0), ahead)), up = cross(ahead, side);
        float2 off = float2(dot(from, side), dot(from, up)) / max(f, 0.05);
        // wide and low, as two lamps beside each other throw it
        float beam = exp(-off.x * off.x * 4.5) * exp(-pow(off.y + 0.10, 2) * (off.y > -0.10 ? 40 : 4));
        float far = saturate(1 - pow(d / kBeamReach, 2));
        beams += lerp(kBeam, kColdBeam, lt[b + 1].w) * lt[b].w * beam * far * far / (1 + d * d / 500) *
                 saturate(f * 0.7) * Facing(n, -from / max(d, 0.01));
    }
    // a pack of them side by side stays short of white
    most = max(beams.r, max(beams.g, beams.b));
    return sum + beams * min(1, kMostBeam * (1 - exp(-most / kMostBeam)) / max(most, 1e-4));
}
)";

}  // namespace gpu::lights

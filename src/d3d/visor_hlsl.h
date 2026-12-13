#pragma once

// The sun in the lens and the spacesuit's visor, after kAoHlsl, kSurfaceHlsl and kHazeHlsl, over all of a view but its
// HUD. more[0]: the way to the sun in the view, then how strong the flares are, less than 0 without
// a sun to see; more[1]: how strong the visor is, how far off the farthest the scene goes, then how far the head has
// turned and tipped, radians (game/space_suit.cpp)
namespace gpu {

inline constexpr const char* kVisorHlsl = R"(
// how much of the sun shows between things, of 1
float SunShown(float2 sun) {
    const int kTaps = 16;
    float shown = 0;
    for (int i = 0; i < kTaps; i++) {
        float turn = i * 2.39996;
        float2 at = sun + float2(cos(turn), sin(turn)) * sqrt((i + 0.5) / kTaps) * 0.022 * vp.w;
        float z = View(clamp(at, vp.xy + 1, vp.xy + vp.zw - 2)).z;
        shown += z <= 0 || z > more[1].y * 0.6;
    }
    return shown / kTaps;
}
float3 Flares(float2 q, float2 s) {
    float2 d = q - s;
    float r = length(d), turn = atan2(d.y, d.x);
    // light scattered in the glass, over what stands before the sun too, and thin uneven rays
    float3 lit = float3(1, 0.93, 0.82) * (0.16 * exp(-r * 4.5) + 0.05 * exp(-r * 1.3));
    float fine = Noise(float2(turn * 9 + 40, 3)) * Noise(float2(turn * 23 + 90, 7));
    float rays = pow(abs(cos(turn * 3 + 0.35)), 220) * 0.55 + fine * fine * 0.5;
    lit += float3(1, 0.95, 0.88) * rays * exp(-r * 5.5) * smoothstep(0.02, 0.09, r);
    // the lens's own pictures of it, on the line through the middle: place, size, strength
    static const float3 kGhosts[6] = {float3(-0.28, 0.035, 0.1), float3(-0.5, 0.085, 0.045), float3(-0.72, 0.022, 0.13),
                                      float3(-1.05, 0.15, 0.03), float3(-1.4, 0.05, 0.07), float3(0.45, 0.05, 0.035)};
    static const float3 kTints[6] = {float3(0.45, 0.9, 1), float3(0.4, 1, 0.7), float3(1, 0.75, 0.4),
                                     float3(0.5, 0.6, 1), float3(0.95, 0.5, 0.75), float3(1, 0.8, 0.5)};
    float off = length(s);
    for (int i = 0; i < 6; i++) {
        float3 g = kGhosts[i];
        float size = g.y * (1 + off * 0.35);
        float3 at = float3(length(q - s * g.x * 0.985), length(q - s * g.x), length(q - s * g.x * 1.015)) / size;
        float3 disc = (1 - smoothstep(0.86, 1, at)) * (0.45 + 0.55 * at * at);
        lit += disc * kTints[i] * g.z * 1.5 * saturate(off * 4);
    }
    // a broken piece of a coloured ring
    float ring = length(q + s * 0.15), wide = 0.55 + off * 0.35;
    float3 band = exp(-pow((ring - wide * float3(1.02, 1, 0.98)) / 0.018, 2));
    float part = saturate(dot(normalize(q + 1e-4), -normalize(s + 1e-4)) * 1.6 - 0.6);
    return lit + band * float3(0.9, 0.8, 1) * 0.035 * part;
}
// scratches too fine to see until the sun is behind them, those that lie across the way to it
float Scratches(float2 q, float2 s) {
    float sum = 0;
    for (int layer = 0; layer < 3; layer++) {
        float cells = 5 + layer * 3;
        float2 x = q * cells + layer * 17.3, cell = floor(x);
        float3 h = Hash3(float3(cell, layer + 3));
        float2 at = frac(x) - 0.5 - (h.xy - 0.5) * 0.4, way = float2(cos(h.z * 3.1416), sin(h.z * 3.1416));
        float along = dot(at, way), bend = along * along * (h.x - 0.5) * 0.8;
        float aside = abs(dot(at, float2(-way.y, way.x)) - bend);
        float wide = max(cells / vp.w * 1.6, 0.004);
        float mark = saturate(1 - aside / wide) * smoothstep(0.3, 0.1, abs(along));
        float2 to = normalize(s - q + 1e-4);
        sum += mark * pow(abs(dot(to, float2(-way.y, way.x))), 14) * (0.4 + h.y);
    }
    return sum;
}
// how far out toward the edge of the curved glass: 1 at the middle of each of the view's sides, more in its corners
float Outward(float2 q, float wide) {
    float2 a = abs(q) / float2(wide, 1);
    a *= a;
    return pow(dot(a * a, a * a), 0.125);
}
// the helmet's shade, of 1: soft in the top corners, with a blurred dip at the top's middle
float Shade(float2 q, float wide) {
    float2 within = float2(wide - abs(q.x), 1 + q.y);
    float corner = smoothstep(0.98, 1.34, length(max(1 - within / float2(0.5, 0.46), 0))) * 0.8;
    // softer in split screen's wide, low views, where it would be a bar
    float low = saturate((wide - 1.8) / 1.4);
    float dip = smoothstep(0.12 + 0.12 * low, 0.02 - 0.06 * low, within.y) *
                smoothstep(0.4 + 0.35 * low, 0.2 - 0.1 * low, abs(q.x)) * (1 - 0.3 * low);
    return max(corner, dip);
}
float4 visor(float4 pos : SV_Position) : SV_Target {
    float4 was = scene.Load(int3(pos.xy, 0));
    float3 col = was.rgb, sun = more[0].xyz;
    float2 q = (pos.xy - vp.xy - vp.zw * 0.5) / (vp.w * 0.5);  // halves of the view's height, down positive
    float wide = vp.z / vp.w, on = more[1].x;
    float far_out = Outward(q, wide), bend = smoothstep(0.84, 1.1, far_out) * smoothstep(0.8, 0, q.y) * on;
    if (bend > 0) {
        // no frame, only glass, and none at the foot of the view: it bends the view a little at its edge, blue more than red, and faintly mirrors it
        float2 off = q * bend * bend * 0.03 * vp.w;
        col = float3(SceneBetween(pos.xy - off * 0.985).r, SceneBetween(pos.xy - off).g, SceneBetween(pos.xy - off * 1.015).b);
        float2 turned = vp.xy + vp.zw * 0.5 + float2(-q.x, q.y) * 0.5 * vp.w * 0.72;
        float3 back = 0;
        for (int i = 0; i < 8; i++) back += SceneAt(turned + float2(cos(i * 2.4), sin(i * 2.4)) * sqrt(i + 0.5) * 0.012 * vp.w);
        col += back / 8 * bend * 0.1;
    }
    float2 at = 0;
    float shown = 0;
    if (sun.z > 0.05 && more[0].w >= 0) {
        float2 px = ToPixel(sun);
        at = (px - vp.xy - vp.zw * 0.5) / (vp.w * 0.5);
        float2 past = max(abs(at) - float2(wide, 1), 0);
        shown = saturate(1 - length(past) / 0.25);
        if (shown > 0) shown *= SunShown(px);
    }
    float3 lit = 0;
    if (shown > 0) {
        lit = Flares(q, at) * more[0].w;
        lit += float3(1, 0.95, 0.88) * Scratches(q, at) * exp(-length(q - at) * 2.6) * 0.2 * on;
    }
    if (on > 0) {
        // against black space the shade shows by the faint light in the glass before it, brighter toward the sun
        float shade = Shade(q, wide), haze = exp(-pow((shade - 0.22) / 0.2, 2)) * smoothstep(0, 0.12, shade);
        float toward = saturate(dot(normalize(q), normalize(sun.xy * float2(1, -1) + 1e-4)));
        col *= 1 - 0.94 * shade * on;
        lit = lit * (1 - 0.94 * shade * on) + float3(0.6, 0.78, 1) * haze * (0.035 + 0.03 * toward * toward) * on;
    }
    col = saturate(col);
    return float4(col + saturate(lit) * (1 - col), was.a);
}
)";

}  // namespace gpu

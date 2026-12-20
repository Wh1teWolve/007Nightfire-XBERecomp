#pragma once

// The levels' TV static, put into the game's shaders by tv_static.cpp. TvStatic takes the place of what the screen's
// texture gave: t0 that texel, uv its place, at the place in the model (sky::kSkyVertexHlsl's), time seconds. The game's
// picture is kept for how light its snow is, its black edge is drawn again, round at the corners as it was.
namespace gpu::tv {

inline constexpr const char* kTvHlsl = R"(
uint TvHash(uint a, uint b, uint c) {
    uint n = a * 1597334673u ^ b * 3812015801u ^ c * 2798796415u;
    n = (n ^ (n >> 15)) * 2246822519u;
    n = (n ^ (n >> 13)) * 3266489917u;
    return n ^ (n >> 16);
}
float TvRand(uint a, uint b, uint c) { return float(TvHash(a, b, c) >> 8) / 16777215.0; }
float TvCell(float2 p, uint field, uint salt) {
    int2 q = int2(floor(p));
    return TvRand(asuint(q.x), asuint(q.y) ^ salt * 2654435769u, field);
}

// how often a screen's picture breaks up for a moment, and how often it shows a card, in each of their turns
float TvShort(float time) { return 0.012; }
float TvLong(float time) { return 0.01; }

// the letters of NO SIGNAL, five dots wide and seven high, a row in five bits from the top: four rows, then three
static const uint2 kTvLetters[9] = {
    uint2(17 | 25 << 5 | 21 << 10 | 19 << 15, 17 | 17 << 5 | 17 << 10),
    uint2(14 | 17 << 5 | 17 << 10 | 17 << 15, 17 | 17 << 5 | 14 << 10),
    uint2(0, 0),
    uint2(15 | 16 << 5 | 16 << 10 | 14 << 15, 1 | 1 << 5 | 30 << 10),
    uint2(14 | 4 << 5 | 4 << 10 | 4 << 15, 4 | 4 << 5 | 14 << 10),
    uint2(14 | 17 << 5 | 16 << 10 | 23 << 15, 17 | 17 << 5 | 15 << 10),
    uint2(17 | 25 << 5 | 21 << 10 | 19 << 15, 17 | 17 << 5 | 17 << 10),
    uint2(14 | 17 << 5 | 17 << 10 | 31 << 15, 17 | 17 << 5 | 17 << 10),
    uint2(16 | 16 << 5 | 16 << 10 | 16 << 15, 16 | 16 << 5 | 31 << 10),
};
// p: across the picture and down it, 0 to 1
float TvWords(float2 p) {
    const float dot_ = 0.62 / 53, tall = dot_ * 1.3;
    float2 at = (p - float2(0.5 - 26.5 * dot_, 0.5 - 3.5 * tall)) / float2(dot_, tall);
    if (at.x < 0 || at.y < 0 || at.x >= 53 || at.y >= 7) return 0;
    uint x = uint(at.x), y = uint(at.y), column = x % 6;
    if (column == 5) return 0;
    uint2 letter = kTvLetters[x / 6];
    uint row = y < 4 ? letter.x >> (5 * y) : letter.y >> (5 * (y - 4));
    return float((row >> (4 - column)) & 1);
}
float3 TvBars(float2 p) {
    static const float3 kBars[7] = {float3(0.75, 0.75, 0.75), float3(0.75, 0.75, 0), float3(0, 0.75, 0.75), float3(0, 0.75, 0),
                                    float3(0.75, 0, 0.75), float3(0.75, 0, 0), float3(0, 0, 0.75)};
    int k = min(int(p.x * 7), 6), low = min(int(p.x * 6), 3);
    float3 black = float3(0.07, 0.07, 0.07), lower[4] = {float3(0, 0.13, 0.3), float3(1, 1, 1), float3(0.2, 0, 0.42), black};
    float3 c = lower[low];
    if (p.y < 0.75) c = (k & 1) ? black : kBars[6 - k];
    if (p.y < 0.67) c = kBars[k];
    return c;
}

float TvInside(float2 p, float soft) {
    float2 e = abs(p - 0.5) - (0.5 - 0.04 - 0.06);
    return smoothstep(soft, -soft, length(max(e, 0)) + min(max(e.x, e.y), 0) - 0.06);
}

float4 TvStatic(float4 t0, float2 uv, float3 at, float time) {
    // The model's way for a step of u and of v, from how both change across the screen, and so the place of the
    // picture's corner: the same all over one screen, another on each, which makes each one's own clock and snow.
    float2 ux = ddx(uv), uy = ddy(uv);
    float3 px = ddx(at), py = ddy(at);
    float det = ux.x * uy.y - ux.y * uy.x;
    float3 du = float3(0, 1, 0), dv = float3(1, 0, 0), corner = at;
    if (abs(det) > 1e-12) {
        du = (uy.y * px - ux.y * py) / det;
        dv = (ux.x * py - uy.x * px) / det;
        corner = at - du * uv.x - dv * uv.y;
    }
    float2 own = frac(float2(dot(corner, float3(0.31, 0.27, 0.23)), dot(corner, float3(-0.19, 0.37, 0.29))));
    // the picture as the screen stands: down from its top by the model's up, across from its left as it is seen
    bool u_up = abs(du.y) >= abs(dv.y);
    float down = u_up ? uv.x : uv.y, across = u_up ? uv.y : uv.x;
    if ((u_up ? du.y : dv.y) > 0) down = -down;
    if (dot(px, u_up ? dv : du) < 0) across = -across;
    float2 picture = float2(across, down), tile = floor(picture);
    float2 p = picture - tile;
    float2 pixel = fwidth(picture);
    uint field = uint(time * 60);

    // now and then a few tenths of a second of trouble: a tear, a roll, a flash or colour in the snow
    uint slot = uint(time * 5);
    float within = frac(time * 5);
    float hit = smoothstep(TvShort(time), TvShort(time) * 0.6, frac(own.x + TvRand(slot, 7, 0)));
    uint kind = TvHash(slot, 8, 0) & 3;
    float2 q = p;
    float lift = 0;
    if (hit > 0 && kind == 0) {
        float from = TvRand(slot, 9, 0), tall = 0.05 + 0.2 * TvRand(slot, 10, 0);
        float band = step(abs(frac(p.y - from + 0.5) - 0.5), tall * 0.5);
        float push = (0.06 + 0.3 * TvRand(slot, 11, 0)) * (1 + 0.4 * sin(p.y * 40 + time * 30));
        q.x = frac(q.x + band * push * hit);
        lift += 0.12 * band * hit;
    }
    if (hit > 0 && kind == 1) q.y = frac(q.y + hit * (within * 1.4 + 0.1));
    if (kind == 2) lift += hit * 0.55 * (1 - within);
    float colour = kind == 3 ? hit : 0;

    // the snow, finer than the game's and new each field, the game's own coarser grain under it, a line now and then
    float2 g = (q + tile) * float2(160, 120) + own * 977;
    float snow = TvCell(g, field, 1) * 0.6 + TvCell(g * 0.4, field, 2) * 0.4;
    snow = snow * snow * (3 - 2 * snow);
    snow += (TvCell(float2(0, g.y), field, 3) - 0.5) * 0.22;
    snow += step(0.992, TvCell(g, field, 4)) * 0.45;
    // as light as the game's picture is, its grain smoothed out
    float tone = clamp(dot(tex0.SampleLevel(smp0, uv, 4).rgb, float3(0.299, 0.587, 0.114)), 0.2, 0.8);
    float v = lerp(tone * 0.35, min(tone * 1.65, 1), saturate(snow));
    float gain = 1 + 0.05 * sin(time * 37 + own.y * 6.283) + 0.05 * (TvRand(field, 5, 0) - 0.5);
    // the tube: lines, the hum bar rolling down, darker toward the corners
    const float lines = 240;
    float scan = 1 - 0.28 * saturate(1.3 - pixel.y * lines * 1.2) * (0.5 + 0.5 * cos(q.y * lines * 6.283));
    float bar = frac(q.y - time * 0.13 - own.y) - 0.5;
    float hum = 0.09 * exp(-bar * bar / 0.0144) - 0.03;
    float2 c = q * 2 - 1;
    float vignette = (1 - 0.25 * c.x * c.x) * (1 - 0.3 * c.y * c.y);
    float3 rgb = (v * gain * scan + hum + lift) * vignette * float3(0.97, 1.0, 1.03);
    if (colour > 0) {
        float3 tint = float3(TvCell(g, field, 6), TvCell(g, field, 7), TvCell(g, field, 8));
        rgb = lerp(rgb, rgb * (0.5 + tint), colour);
    }

    // seldom, for a second or so: colour bars, or a blue NO SIGNAL
    uint turn = uint(time / 1.5);
    float card = smoothstep(TvLong(time), TvLong(time) * 0.6, frac(own.y + TvRand(turn, 12, 0)));
    if (card > 0) {
        float through = frac(time / 1.5);
        float shown = smoothstep(0.05, 0.12, through) * smoothstep(0.92, 0.85, through);
        float3 look = (TvHash(turn, 13, 0) & 1) ? TvBars(q) : lerp(float3(0.06, 0.12, 0.62), float3(0.95, 0.95, 0.95), TvWords(q));
        look = look * scan * vignette + (snow - 0.5) * 0.1;
        rgb = lerp(rgb, look, card * shown);
    }

    // the black edge of the game's picture, round at the corners: where the tube is, and where the picture went
    float soft = max(max(pixel.x, pixel.y), 1e-4);
    rgb *= TvInside(p, soft) * TvInside(q, soft);
    return float4(saturate(rgb), t0.a);
}
)";

}  // namespace gpu::tv

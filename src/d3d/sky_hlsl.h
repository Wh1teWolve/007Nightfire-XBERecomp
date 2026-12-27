#pragma once

// The sky of the space mission, put into the game's shaders by sky.cpp. Its three models, the box of stars, the sun and
// the Earth's picture in four parts, stand round the eye, so a place in them is the way one looks.
namespace gpu::sky {

inline constexpr const char* kSkyOutHlsl = "    float3 sky_at : TEXCOORD8;\n";
inline constexpr const char* kSkyVertexHlsl = "    o.sky_at = i.v0.xyz;\n";

inline constexpr const char* kSkyHlsl = R"(
static const float3 kSunWay = normalize(float3(1043.2, 859.8, -286.0));
// the Earth's picture: its middle, then from there to its right and its lower side
static const float3 kEarthAt = float3(493.1, -292.7, -11.8);
static const float3 kEarthRight = float3(53.65, 57.3, 752.4), kEarthDown = float3(-562.6, -572.4, 83.7);
static const float kEarthSize = 0.945;  // the globe's radius in the picture

float3 SkyHash(float3 c) {
    uint3 q = uint3(int3(c) + 65536) * uint3(1597334673u, 3812015801u, 2798796415u);
    uint n = (q.x ^ q.y ^ q.z) * 1597334673u;
    n = (n ^ (n >> 15)) * 2246822519u;
    n ^= n >> 13;
    return float3(n & 1023, (n >> 10) & 1023, (n >> 20) & 1023) / 1023.0;
}
float SkyNoise(float3 x) {
    float3 i = floor(x), f = frac(x);
    f = f * f * (3 - 2 * f);
    float4 low = float4(SkyHash(i).x, SkyHash(i + float3(1, 0, 0)).x, SkyHash(i + float3(0, 1, 0)).x, SkyHash(i + float3(1, 1, 0)).x);
    float4 high = float4(SkyHash(i + float3(0, 0, 1)).x, SkyHash(i + float3(1, 0, 1)).x, SkyHash(i + float3(0, 1, 1)).x, SkyHash(i + 1).x);
    float4 m = lerp(low, high, f.z);
    return lerp(lerp(m.x, m.y, f.x), lerp(m.z, m.w, f.x), f.y);
}
float SkyClouds(float3 x) {
    float sum = 0, share = 0.5;
    for (int k = 0; k < 5; k++) {
        sum += SkyNoise(x) * share;
        x = x * 2.03 + 11.7, share *= 0.5;
    }
    return sum;
}

// One star in some of the cells of a grid laid on the six sides round the eye. Each stays clear of its cell's edges, so
// none is ever cut, where two sides meet neither. pixel: an angle.
float3 SkyStars(float3 d, float cells, float share, float bright, float pixel) {
    float3 a = abs(d);
    float side, most;
    float2 p;
    if (a.x >= a.y && a.x >= a.z) most = a.x, p = d.yz, side = d.x > 0 ? 0 : 1;
    else if (a.y >= a.z) most = a.y, p = d.xz, side = d.y > 0 ? 2 : 3;
    else most = a.z, p = d.xy, side = d.z > 0 ? 4 : 5;
    p = atan(p / most) * 1.2732395;  // cells of about one size all over
    float2 cell = floor((p * 0.5 + 0.5) * cells);
    float3 h = SkyHash(float3(cell, side + cells)), g = SkyHash(float3(cell.yx + 977, side * 7 + cells));
    if (g.x > share) return 0;
    float2 at = tan(((cell + 0.25 + 0.5 * h.xy) / cells * 2 - 1) * 0.7853982);
    float3 s = a.x >= a.y && a.x >= a.z ? float3(sign(d.x), at) : a.y >= a.z ? float3(at.x, sign(d.y), at.y) : float3(at, sign(d.z));
    float away = length(d - normalize(s)) / pixel;
    // most are faint, a few bright, and the bright ones a little larger
    float power = bright * (0.10 + 0.9 * pow(h.z, 7));
    float size = 0.62 + 0.55 * sqrt(power);
    float3 warm = lerp(float3(1, 0.78, 0.58), float3(1, 0.96, 0.9), saturate(g.y * 2));
    float3 color = lerp(warm, float3(0.70, 0.82, 1), saturate(g.y * 2 - 1));
    return color * power * exp(-away * away / (2 * size * size));
}

float3 SkyAt(float3 d, float pixel) {
    // the Milky Way: a band of haze with dark lanes in it, and more small stars
    static const float3 kPole = normalize(float3(0.42, 0.28, 0.86));
    float off = dot(d, kPole);
    float ragged = SkyClouds(d * 3.1 + 4);
    float band = exp(-pow((off + (ragged - 0.5) * 0.12) / 0.17, 2));
    float lane = smoothstep(0.40, 0.66, SkyClouds(d * 5.3 + 21)) * exp(-pow((off + 0.01) / 0.085, 2));
    float cloud = band * (0.35 + 0.9 * ragged) * (1 - 0.8 * lane);
    float core = pow(saturate(dot(d, normalize(cross(kPole, float3(0.3, -0.8, 0.1)))) * 0.5 + 0.5), 3);
    float3 c = cloud * lerp(float3(0.026, 0.032, 0.048), float3(0.062, 0.051, 0.044), core);
    c += SkyStars(d, 46, 0.30, 1.5, pixel);
    c += SkyStars(d, 110, 0.33, 0.75, pixel);
    c += SkyStars(d, 210, 0.16 + 0.45 * cloud, 0.42, pixel);
    c += SkyStars(d, 330, 0.06 + 0.60 * cloud, 0.26, pixel);
    // the sun: a hard disc, its glare, and a wide faint glow which drowns the stars near it
    float away = acos(clamp(dot(d, kSunWay), -1, 1));
    float disc = 1 - smoothstep(0.034, 0.034 + max(pixel * 1.5, 0.002), away);
    float glare = 0.9 * exp(-max(away - 0.034, 0) * 26) + 0.32 * exp(-away * 8.5) + 0.06 * exp(-away * 3.2);
    c *= 1 - saturate(glare * 1.6);
    float3 sun = disc * 1.2 + glare * lerp(float3(1, 0.86, 0.70), 1, saturate(glare));
    return 1 - (1 - saturate(c)) * (1 - saturate(sun));
}

// The northern and the southern lights: curtains that stand on a ring round each pole, seen through the shell of air
// they reach up into. p: the place on the Earth's disc, 1 its edge, right and up.
float3 SkyAurora(float2 p, float seconds) {
    static const float kLow = 1.006, kHigh = 1.05;
    static const float3 kPoles[2] = {normalize(float3(0.90, -0.02, 0.44)), normalize(float3(-0.93, -0.10, 0.36))};
    static const int kSteps = 36;
    float rr = dot(p, p);
    if (rr >= kHigh * kHigh) return 0;
    float from = sqrt(kHigh * kHigh - rr), to = rr < kLow * kLow ? sqrt(kLow * kLow - rr) : 0;
    float3 sum = 0;
    for (int which = 0; which < 2; which++) {
        float3 pole = kPoles[which];
        if (dot(float3(p, to), pole) < 0.83) continue;
        float3 east = normalize(cross(pole, float3(0.1, 1, 0.2))), north = cross(east, pole);
        float step = (from - to) / kSteps, start = from - step * frac(52.98 * frac(dot(p * 4000, float2(0.0671, 0.00584))));
        for (int i = 0; i < kSteps; i++) {
            float3 at = float3(p, start - step * i);
            float r = length(at), up = (r - kLow) / (kHigh - kLow);
            if (up < 0 || up > 1) continue;
            float3 n = at / r;
            float2 round = float2(dot(n, east), dot(n, north));
            float turn = atan2(round.y, round.x), far = asin(saturate(length(round)));
            float2 way = float2(cos(turn), sin(turn));
            float t = seconds * 0.02 + which * 9;
            // two folded bands a little apart, broken here and there: sharp toward the pole, soft away from it
            float fold = (SkyNoise(float3(way * 2.3, t)) - 0.5) * 0.17 + (SkyNoise(float3(way * 6.5, t * 2)) - 0.5) * 0.05 +
                         (SkyNoise(float3(way * 19, t * 4)) - 0.5) * 0.009;
            float a = far - 0.30 - fold, b = far - 0.375 - fold * 0.75;
            float lit = exp(-abs(a) / (a < 0 ? 0.0035 : 0.011)) * smoothstep(0.2, 0.65, SkyNoise(float3(way * 2.1 + 5, t * 1.4))) +
                        0.55 * exp(-abs(b) / (b < 0 ? 0.003 : 0.008)) * smoothstep(0.35, 0.75, SkyNoise(float3(way * 2.7 + 13, t * 1.1)));
            // rays along the curtain
            lit *= 0.35 + 0.8 * SkyNoise(float3(way * 70, t * 9)) + 0.5 * SkyNoise(float3(way * 170, t * 14));
            float haze = 0.045 * exp(-pow((far - 0.33 - fold) / 0.05, 2));
            float tall = smoothstep(0, 0.05, up) * exp(-up * 3.0) * (1 - up);
            float3 color = lerp(float3(0.15, 0.9, 0.45), float3(0.66, 0.17, 0.6), smoothstep(0.08, 0.5, up));
            sum += color * (lit + haze) * tall * step;
        }
    }
    return 1 - exp(-sum * 58);
}

// drawn: the game's own pixel, light its light there
float4 SkyEarth(float3 d, float4 drawn, float pixel, float seconds) {
    float3 across = cross(kEarthRight, kEarthDown);
    float3 hit = d * (dot(kEarthAt, across) / dot(d, across)) - kEarthAt;
    float2 p = float2(dot(hit, kEarthRight) / dot(kEarthRight, kEarthRight), -dot(hit, kEarthDown) / dot(kEarthDown, kEarthDown)) / kEarthSize;
    float3 c = lerp(SkyAt(d, pixel), drawn.rgb, drawn.a);
    float3 glow = SkyAurora(p, seconds);
    // fades into the day's side
    glow *= 1 - smoothstep(0.35, 0.8, dot(c, float3(0.3, 0.59, 0.11)));
    return float4(1 - (1 - saturate(c)) * (1 - glow), 1);
}
)";

// The sunset's: where each corner of the box is from the eyes, and where the sun is, on the edge two of its sides share.
// The game's program has the model to clip space from c0 on (c[96]), and the eyes are where x, y and w are all 0
inline constexpr const char* kSunsetOutHlsl = "    float3 sky_at : TEXCOORD8;\n    float3 sky_sun : TEXCOORD9;\n";
inline constexpr const char* kSunsetVertexHlsl = R"(    {
        float4 ex = c[96], ey = c[97], ew = c[99];
        float3 yw = cross(ey.xyz, ew.xyz);
        float3 eyes = -(yw * ex.w + cross(ew.xyz, ex.xyz) * ey.w + cross(ex.xyz, ey.xyz) * ew.w) / dot(ex.xyz, yw);
        o.sky_at = i.v0.xyz - eyes;
        o.sky_sun = float3(1694.8, 130, 1692.5) - eyes;
    }
)";

// the sunset at a texel of its picture: side 1 where the sun is on the right edge, -1 on the left one of the next. Each
// picture is a side of a box all round the level; the sun itself goes by the line of sight, round from anywhere
constexpr const char* kSunsetHlsl = R"(
float3 Sunset(float3 drawn, float2 uv, float side, float3 sight, float3 sun) {
    const float kSize = 0.022;
    float3 at = normalize(float3((uv.x * 2 - 1) * side, 1 - uv.y * 2, 1));
    float aside = acos(saturate(dot(normalize(at.xz), normalize(float2(1, 1)))));
    sight = normalize(sight), sun = normalize(sun);
    float from = 2 * asin(length(sight - sun) * 0.5), up = at.y;
    // the sea: haze as at the horizon, which takes over from it slowly, and the sun's light on it much weaker
    float3 haze = lerp(float3(0.455, 0.337, 0.293), float3(0.70, 0.337, 0.285), exp(-aside * 9));
    float3 sea = lerp(drawn, dot(drawn, float3(0.3, 0.59, 0.11)).xxx * float3(1.5, 0.95, 0.85), 0.8);
    float3 c = lerp(drawn, haze, smoothstep(0.03, 0.0, up) * 0.6);
    if (up < 0) c = lerp(sea, haze, exp(up * 5));
    // round the sun the picture is a few square texels: a glow in their place
    float3 glow = lerp(haze, float3(1.0, 0.42, 0.26), exp(-from * from * 130));
    c = lerp(c, glow, smoothstep(0.15, 0.04, from) * smoothstep(-0.03, 0.02, up));
    // and it dazzles: a yellow shine close about it
    c += float3(0.6, 0.32, 0.07) * exp(-max(from - kSize, 0) * 70) * smoothstep(-0.03, 0.02, up);
    float edge = max(fwidth(from), 0.0012);
    float3 disc = lerp(float3(1.0, 0.80, 0.34), float3(1.0, 0.98, 0.80), saturate((sight.y - sun.y) / kSize * 0.5 + 0.5));
    return lerp(c, disc, smoothstep(edge, -edge, from - kSize));
}
)";

// The island's: the way one looks in the world, from the place in the view turned back. first: of the model's rows to
// the world, and four on of those to the view
inline constexpr const char* kIslandVertexHlsl = R"(        float4 at = float4(i.v0.xyz, 1);
        float3 seen = float3(dot(c[first + 4], at), dot(c[first + 5], at), dot(c[first + 6], at));
        float3 way = c[first + 4].xyz * seen.x + c[first + 5].xyz * seen.y + c[first + 6].xyz * seen.z;
        // the model is stretched, more upwards: by its rows the way comes with that stretch twice over
        way /= c[first].xyz * c[first].xyz + c[first + 1].xyz * c[first + 1].xyz + c[first + 2].xyz * c[first + 2].xyz;
        o.sky_at = float3(dot(c[first].xyz, way), dot(c[first + 1].xyz, way), dot(c[first + 2].xyz, way));
    }
)";

// Its sun, brighter than a screen goes: white in the middle, and its light in the haze wide and warm. Every layer takes
// the same share of the light that is left, so what they come to is the same however the clouds lie; they cover the disc.
inline constexpr const char* kIslandHlsl = R"(
float3 IslandSun(float3 drawn, float2 pixel, float3 sight, float3 sun, float3 haze, bool clouds) {
    static const float kSize = 0.0125;
    const bool sky = dot(sight, sight) > 0;  // or a flat picture: sky::VertexHlsl
    sight = normalize(sight), sun = normalize(sun);
    float from = 2 * asin(min(length(sight - sun) * 0.5, 1));
    float edge = max(fwidth(from), 0.0022);
    float disc = smoothstep(kSize + edge, kSize - edge, from) * (clouds ? 1.2 : 7);
    float away = max(from - kSize, 0);
    float3 near = lerp(haze, float3(1, 0.93, 0.78), 0.4);
    float3 light = float3(1, 0.93, 0.78) * disc + near * (2.6 * exp(-away * 62) + 0.85 * exp(-away * 17)) +
                   haze * 0.30 * exp(-away * 5);
    // the haze takes the blue out of what is behind it
    float3 c = 1 - (1 - saturate(drawn) * exp((haze - 1) * 1.1 * exp(-away * 7))) * exp(-light);
    // the glow is wide and faint: half a step of noise, or it shows in rings
    return sky ? c + (frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715)))) - 0.5) / 255 : drawn;
}
)";

}  // namespace gpu::sky

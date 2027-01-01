#pragma once

// The surface pass, after kAoHlsl: waves, reflections, snow and bumps on what the stencil marks (surfaces.h). The
// water's waves and shading, the snow's sparkle, prints and flakes come from 007 Nightfire Remastered (MIT,
// third_party/nightfire_remastered).
// more[0..2]: the view to the world, rows; [3]: seconds, then water (1.05 for Double Cross's pond, 1.25 for Missile Silo's, 1.35 for Bloc's fountain, 2 for Caviar's pods, 1000 and its level once its level is known, 3 for Phoenix Base's pool and Sub Pen's pens, 5000 and its level for Beringia's sea, 20000 and its level for Island Infiltration's, whose part, 0 to 2, is next), reflections' strength (0 for none) and bumps on or off; [4]: none
// without snow, else 1 and how far off the flakes start, then flakes, wetness, prints; [5]: how far the flakes have come (metres), their brightness; [6] on: kSurfaceLights
// lights, two each (place in the view and reach, colour). prints: the footprints as occlusion.h has them
// Each quality (SURFACE QUALITY, kSurfaceEntries) is an entry of its own, so that its loops are as short as they can be.
namespace gpu {

inline constexpr const char* kSurfaceHlsl = R"(
static const int kWater = 1, kIce = 2, kPolished = 3, kSnow = 4, kGround = 5, kStone = 6, kMetal = 7;
static const int kLow = 0, kMedium = 1, kHigh = 2;
static const int kLightsAt = 6, kLights = 6, kPrintCells = 32;
float Luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }
int2 Within(float2 px) { return clamp(int2(px), int2(vp.xy), int2(vp.xy + vp.zw) - 1); }
float3 SceneAt(float2 px) { return scene.Load(int3(Within(px), 0)).rgb; }
float3 World(float3 v) {
    return float3(dot(more[0].xyz, v) + more[0].w, dot(more[1].xyz, v) + more[1].w, dot(more[2].xyz, v) + more[2].w);
}
float3 ToView(float3 w) { return more[0].xyz * w.x + more[1].xyz * w.y + more[2].xyz * w.z; }
float2 ToPixel(float3 v) { return ((v.xy / v.z / proj.xy + proj.zw) * float2(0.5, -0.5) + 0.5) * vp.zw + vp.xy; }
float2 ToUv(float2 px) { return (px - vp.xy) / vp.zw; }
bool Outside(float2 px) { return any(px < vp.xy) || any(px >= vp.xy + vp.zw); }
float Hash(float2 p) {
    uint2 q = uint2(int2(p) + 65536) * uint2(1597334673u, 3812015801u);
    uint n = (q.x ^ q.y) * 1597334673u;
    n = (n ^ (n >> 15)) * 2246822519u;
    return float(n >> 8) / 16777215.0;
}
float3 Hash3(float3 c) {
    uint3 q = uint3(int3(c) + 65536) * uint3(1597334673u, 3812015801u, 2798796415u);
    uint n = (q.x ^ q.y ^ q.z) * 1597334673u;
    n = (n ^ (n >> 15)) * 2246822519u;
    return float3(n & 1023, (n >> 10) & 1023, (n >> 20) & 1023) / 1023.0;
}
float Noise(float2 x) {
    float2 i = floor(x), f = frac(x);
    f = f * f * (3 - 2 * f);
    return lerp(lerp(Hash(i), Hash(i + float2(1, 0)), f.x), lerp(Hash(i + float2(0, 1)), Hash(i + 1), f.x), f.y);
}
// a pixel's dither, apart from its neighbours'
float Dither(float2 px) { return frac(52.9829189 * frac(dot(px, float2(0.06711056, 0.00583715)))); }

// the scene where a ray from c along r meets it, and how surely: 0 missed, 1 met. most: the steps at high quality; with
// fewer, longer ones each pixel starts its own way along the first, else the steps show as bands
static bool march_ends = false;  // set: at the sky, which else is met where the far plane is
float March(float3 c, float3 r, float2 px, int q, int most, out float3 hit) {
    static const int kShare[3] = {4, 2, 1}, kHalvings[3] = {4, 4, 5};
    hit = 0;
    int steps = most / kShare[q];
    float grow = q == kHigh ? 1.07 : q == kMedium ? 1.145 : 1.31;  // the same reach
    float len = max(c.z, 1.5) * 1.6 / most * (q == kHigh ? 1 : q == kMedium ? 2.07 : 4.45);
    float t = len * (q == kHigh ? 0.9 : 0.4 + 0.6 * Dither(px));
    for (int i = 0; i < steps; i++) {
        float3 at = c + r * t;
        if (at.z < c.z * 0.02) return 0;
        float2 p = ToPixel(at);
        if (Outside(p)) return 0;
        float over = at.z - View(p).z;
        if (over > 0.01 * t && over < at.z * 0.05 + len) {
            float a = t - len, b = t;
            for (int k = 0; k < kHalvings[q]; k++) {
                float mid = (a + b) * 0.5;
                float3 m = c + r * mid;
                if (m.z - View(ToPixel(m)).z > 0) b = mid;
                else a = mid;
            }
            p = ToPixel(c + r * b);
            float there = View(p).z;
            // the gun and hands are not in the room
            if (there < 0.7) return 0;
            if (march_ends && Raw(Within(p)) <= 0) return 0;
            // the edge of something the ray goes on behind
            if ((c + r * b).z - there > 0.02 * there) {
                t += len;
                len *= grow;
                continue;
            }
            float2 edge = min(ToUv(p), 1 - ToUv(p));
            hit = SceneAt(p);
            return saturate(min(edge.x, edge.y) * 10) * (1 - 0.6 * float(i) / steps);
        }
        t += len;
        len *= grow;
    }
    return 0;
}

// the way to the light the bumps and the snow's glints are lit from, in the world
static const float3 kSun = normalize(float3(0.35, 0.8, 0.45));

float3 Glints(float3 c, float3 n, float3 up) {
    float3 v = normalize(c), sum = 0;
    for (int i = 0; i < kLights; i++) {
        float4 l = more[kLightsAt + i * 2];
        if (l.w <= 0) continue;
        float3 to = l.xyz - c;
        float d = length(to), far = saturate(d / (l.w * 2.5));
        if (dot(to, up) <= 0) continue;
        float h = saturate(dot(n, normalize(to / d - v)));
        sum += more[kLightsAt + i * 2 + 1].rgb * (pow(h, 250) * 2.5 + pow(h, 40) * 0.2) * (1 - far) * (1 - far);
    }
    return min(sum, 1.2);
}

// something stands in the water there, close to c: what only hides the water behind it is no edge
float Edge(float2 px, float3 c) {
    if (Outside(px) || KindAt(int2(px)) == kWater) return 0;
    return distance(View(px), c) < 0.8 + c.z * 0.02 ? 1 : 0;
}

bool Basin() { return more[3].y > 1.3 && more[3].y < 1.45; }  // Bloc's fountain

static const float kTurn = 0.0104719755;  // a whole cycle over the clock's 600 seconds

// the waves' slope at c, in the world's x and z
float2 Slope(float3 c, int quality) {
    static const float2 kWay[8] = {float2(0.96, 0.28), float2(-0.37, 0.93), float2(0.71, -0.71), float2(-0.98, -0.2),
                                   float2(0.24, -0.97), float2(0.53, 0.85), float2(-0.8, 0.6), float2(0.9, -0.44)};
    static const float kOften[8] = {1.6, 2.7, 4.1, 6.3, 8.9, 11.7, 15.3, 19.9};
    static const float kHigh[8] = {0.05, 0.032, 0.02, 0.012, 0.007, 0.0045, 0.003, 0.002};
    static const float kFast[8] = {90, 130, 170, 230, 290, 350, 410, 470};
    float2 q = World(c).xz * (Basin() ? 2.6 : 1), slope = 0;
    for (int k = 0; k < (quality == kLow ? 5 : 8); k++) {
        slope += kWay[k] * kOften[k] * kHigh[k] * cos(dot(q, kWay[k]) * kOften[k] + more[3].x * kTurn * kFast[k] + k * 1.7);
    }
    return slope;
}

// Caviar's deep water seen from under it, as a sheet of light rippling over one: the game's fog under water hides
// what is over it, so the sheet is its own, brightest looking straight up (where one would see out) and darker toward
// the sides, where it mirrors the dark water; the pens' ropes and nets, which the game draws faintly over it, are dark
// against it
float3 Underside(float2 px, float3 c, float3 col, float3 up, int quality) {
    float3 v = normalize(c);
    float facing = saturate(dot(v, up));
    float2 slope = Slope(c, quality) / (1 + c.z * 0.05);
    float2 bent = px + slope * 0.5 / max(c.z, 1) * vp.w * float2(1, -1);
    float3 above = under.Load(int3(Within(bent), 0)).rgb;
    if (KindAt(Within(bent)) != kWater) above = under.Load(int3(Within(px), 0)).rgb;
    float window = smoothstep(0.45, 0.85, facing + (slope.x - slope.y) * 0.5);
    float ripple = saturate(0.5 + (slope.x * 0.8 + slope.y * 0.6) * 4);
    float3 deep = float3(0.02, 0.06, 0.065), light = float3(0.3, 0.55, 0.55);
    float3 sheet = lerp(deep, light, window) * (0.55 + 0.9 * ripple) + above * 0.35;
    float rope = saturate((Luma(col) - Luma(under.Load(int3(Within(px), 0)).rgb)) * 10);
    return sheet * (1 - 0.75 * rope);
}

// faint caustics on what lies under Caviar's water, seen from under it: the light the waves gather, in lines that drift
float3 Caustics(float2 px, float3 c, float3 col) {
    if (more[3].y < 500 || more[3].y > 4000 || Character(px)) return col;
    float level = more[3].y - 1000;
    float3 w = World(c);
    if (more[1].w >= level || w.y >= level - 0.05) return col;
    float t = more[3].x * 0.1;
    float2 p = w.xz * 1.6;
    float a = Noise(p + float2(t, t * 0.7)), b = Noise(p * 1.37 + float2(-t * 0.8, t * 0.5) + 17.3);
    float web = pow(saturate(1 - abs(a - b) * 2.2), 6);
    float near = saturate(1.4 - c.z / 10) * saturate((level - w.y) * 2);
    return col + (col * 0.5 + float3(0.015, 0.035, 0.035)) * web * near * 0.4;
}

// the view's mean colour over a patch about at (both in shares of the view), the same for every pixel: a grid of
// 2x2 to 4x4 pixels of it by quality, so that what passes one of them as the view turns moves it only a little
float3 Around(float2 at, float2 half_size, int quality) {
    int n = quality == kLow ? 2 : quality == kMedium ? 3 : 4;
    float3 sum = 0;
    for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
        float2 off = (float2(i, j) + 0.5) / n * 2 - 1;
        sum += SceneAt(vp.xy + vp.zw * (at + off * half_size));
    }
    return sum / (n * n);
}

// waves, the ground under it bent and darkened with depth, the room's reflection, the lamps' glints and foam
float3 Water(float2 px, float3 c, float3 col, float3 up, int quality) {
    float2 q = World(c).xz;
    float3 v = normalize(c);
    float facing = saturate(dot(-v, up)), time = more[3].x;
    float2 slope = Slope(c, quality) * lerp(0.45, 1, facing) / (1 + c.z * 0.02);
    float3 n = normalize(up - ToView(float3(1, 0, 0)) * slope.x - ToView(float3(0, 0, 1)) * slope.y);
    if (more[3].y > 1.5) {
        // Caviar's fish farm (game::PcMapPods): its picture is a pen to each square, rope, buoys and net on black
        // (tools/pc_maps/convert.py's pod_picture). The water is all of it: rippled, dark looking down into it and
        // mirroring the room as one looks along it; the pens lie on it, swaying a little with the waves. Where the
        // mirror finds nothing the water is its own dark, never a colour taken from a few pixels of the view, which
        // flickered as it turned; and the mirror follows the waves only half, so that it does not jump between things
        float2 sway = px + slope * 0.12 / max(c.z, 4) * vp.w * float2(1, -1);
        float3 pen = KindAt(Within(sway)) == kWater ? SceneAt(sway) : col, hit;
        float3 calm = normalize(up - (ToView(float3(1, 0, 0)) * slope.x + ToView(float3(0, 0, 1)) * slope.y) * 0.5);
        float met = March(c, reflect(v, calm), px, quality, 40, hit);
        bool pool = more[3].y > 2.5 && more[3].y < 500;  // Phoenix Base's pool and Sub Pen's pens
        float fresnel = saturate((pool ? 0.7 : 0.4) + (pool ? 0.3 : 0.6) * pow(1 - saturate(dot(-v, n)), 2));
        float3 dark = pool ? float3(0.01, 0.03, 0.045) : float3(0.008, 0.022, 0.026);
        float3 water = lerp(dark, lerp(dark * 2.5, hit * 1.2, met), fresnel);
        // what of a pen floats there, over the water's mirror; the pool and the pens (3) have none, their picture is the game's ripples
        float over = pool ? 0 : saturate(Luma(pen) * 6);
        return lerp(water, pen, over) + Glints(c, n, up) * (0.5 + 0.7 * fresnel) * (1 - over);
    }

    float depth = max(dot(c - ViewOf(px, under.Load(int3(Within(px), 0)).a), up), 0);
    float2 bent = px + slope * min(depth, 2) * 0.06 / max(c.z, 1) * vp.w * float2(1, -1);
    float4 below = under.Load(int3(Within(bent), 0));
    if (KindAt(Within(bent)) != kWater || ViewOf(bent, below.a).z < c.z) below = under.Load(int3(Within(px), 0));
    float path = min(depth / max(facing, 0.2), 12);
    bool basin = Basin();
    if (basin) path *= 5;  // a hand deep, and as murky as standing water is
    // Double Cross (1.05): the game draws its pond as a pale sheet and shades it only afterwards, which this water, with a
    // depth of its own, keeps from it. So its picture is made here, over the bed as it is: a dark blue drifting in soft
    // streaks, that thins out where the water does, with no foam on a bank so dark
    bool pond = more[3].y > 1.02 && more[3].y < 1.1;
    if (pond) {
        float2 flow = float2(sin(time * kTurn), cos(time * kTurn)) * 2;
        float streaks = Noise(q * float2(0.55, 1.3) + flow) * 0.6 + Noise(q * float2(1.7, 3.1) - flow * 1.7) * 0.4;
        col = float3(0.052, 0.059, 0.096) * (0.3 + 1.1 * streaks);
    }
    // the light the water lies in and the sky it mirrors where the mirror finds nothing: the view's colour about the
    // same places as before, each an average over a patch, not one pixel, which flickered as the view turned
    float3 room = (Around(float2(0.5, 0.2), float2(0.12, 0.07), quality) + Around(float2(0.25, 0.35), float2(0.12, 0.07), quality) +
                   Around(float2(0.75, 0.35), float2(0.12, 0.07), quality)) * 0.23 + col * 0.3;
    float around = Luma(room);
    // half its own colour, half that of the light it lies in
    float3 tint = lerp(float3(0.035, 0.15, 0.17), room / max(around, 0.01) * 0.13, 0.5);
    float3 deep = tint * (0.1 + around * 2.2);
    float3 through = exp(-float3(0.45, 0.16, 0.12) * path);
    float3 body = below.rgb * through * float3(0.85, 1, 1) + deep * (1 - through);
    body = lerp(body, max(col, body), 0.45);
    float shore = smoothstep(0, 0.6, depth);
    if (pond) body = below.rgb * lerp(1, 0.55, shore) + col * shore;
    // Missile Silo (1.25): its bottom floor is all shallow water, which this left half as bright as the game draws it. Its
    // floor is lit about as the game's water lights it, but from the still floor: the game's picture of ripples steps 17
    // times a second. And its lamps glint less: close by in the dark, on both sides as one walks, they flashed
    bool silo = more[3].y > 1.1 && !basin;
    if (silo) body = max(body, below.rgb * 1.6);

    float3 r = reflect(v, n), hit;
    float met = March(c, r, px, quality, 40, hit);
    float3 sky = (Around(float2(0.5, 0.08), float2(0.12, 0.06), quality) + Around(float2(0.2, 0.15), float2(0.12, 0.06), quality) +
                  Around(float2(0.8, 0.15), float2(0.12, 0.06), quality)) * 0.2 + deep * 0.5;
    float fresnel = saturate(0.1 + 0.9 * pow(1 - saturate(dot(-v, n)), 3));
    float3 sum = lerp(body, lerp(sky, hit, met), fresnel * lerp(0.7, 1, met));
    sum += Glints(c, n, up) * (0.4 + 0.6 * fresnel) * (silo ? 0.35 : 1);
    sum /= 1 + max(Luma(sum) - 0.85, 0);
    if (basin) return sum;  // no surf against a bowl
    if (pond) return lerp(below.rgb, sum, 0.25 + 0.75 * smoothstep(0, 0.35, depth));

    float wide = 0.4 * vp.w * 0.5 / (proj.y * c.z), nearest = 1, turn = Dither(px) * 0.785;
    static const int kWays[3] = {4, 8, 8};
    static const float kOut[3] = {2, 3, 5};
    float apart = 6.2831853 / kWays[quality], out_in = kOut[quality];
    turn *= apart / 0.785398;
    for (int i = 0; i < kWays[quality]; i++) {
        float2 way = float2(cos(i * apart + turn), sin(i * apart + turn) * max(facing, 0.3)) * wide;
        for (int j = 1; j <= kOut[quality]; j++) {
            if (j / out_in < nearest && Edge(px + way * (j / out_in), c) > 0) nearest = j / out_in - 0.5 / out_in;
        }
    }
    float band = 1 - smoothstep(0, 1, nearest);
    float2 drift = float2(sin(time * kTurn * 5), cos(time * kTurn * 4)) * 3;
    float broken = Noise(q * 4 + drift * 0.7) * 0.6 + Noise(q * 9.1 - drift) * 0.4;
    float foam = smoothstep(0.25, 0.65, band * 0.9 + (broken - 0.5) * 0.55) * band;
    return lerp(sum, float3(0.72, 0.8, 0.8) * (0.05 + around * 1.4), foam * 0.55);
}

// whether a water pixel is of level water where its own normal can't tell: at a bank, a pillar or between leaves it took
// in what stands there, and those pixels stayed the game's, white dots along the shore
bool Level(float2 px, float3 c) {
    float3 at = World(c);
    for (int far = 1; far <= 3; far++) {
        for (int i = 0; i < 6; i++) {
            float2 p = Within(px + float2(i % 3 - 1, i < 3 ? -1 : 1) * far);
            if (KindAt(int2(p)) != kWater) continue;
            float3 way = World(View(p)) - at;
            float across = length(way);
            if (across > 1e-5 && across < 0.5 + c.z * 0.1) return abs(way.y) < across * 0.2;
        }
    }
    return false;
}

// the surface's slope changed by its own picture, darker parts lower, and a fine grain up close
float3 Bumped(float2 px, float3 c, float3 n, float3 x, float3 y, int kind, int q) {
    float most = 0.04 * c.z;
    if (abs(x.z) > most * 4 || abs(y.z) > most * 4) return n;
    static const float kRise[8] = {0, 0, 0.0006, 0.0008, 0.002, 0.004, 0.005, 0.0025};
    float2 rise = float2(log(Luma(SceneAt(px + float2(1, 0))) + 0.03) - log(Luma(SceneAt(px - float2(1, 0))) + 0.03),
                         log(Luma(SceneAt(px + float2(0, 1))) + 0.03) - log(Luma(SceneAt(px - float2(0, 1))) + 0.03));
    rise = clamp(rise, -0.5, 0.5) * kRise[kind];
    if (q != kLow && kind >= kSnow && kind != kMetal && c.z < 6) {
        float3 w = World(c), wn = abs(float3(dot(more[0].xyz, n), dot(more[1].xyz, n), dot(more[2].xyz, n)));
        float3 wx = World(c + x) - w, wy = World(c + y) - w;
        int skip = wn.y > 0.6 ? 1 : wn.x > wn.z ? 0 : 2;
        float2 at = skip == 1 ? w.xz : skip == 0 ? w.yz : w.xy;
        float2 ax = skip == 1 ? wx.xz : skip == 0 ? wx.yz : wx.xy, ay = skip == 1 ? wy.xz : skip == 0 ? wy.yz : wy.xy;
        float3 grain = float3(Noise(at * 90), Noise((at + ax) * 90), Noise((at + ay) * 90));
        if (q == kHigh) grain += float3(Noise(at * 37), Noise((at + ax) * 37), Noise((at + ay) * 37)) * 1.5;
        rise += (grain.yz - grain.x) * 0.0016 * saturate(2 - c.z / 3);
    }
    float3 a = cross(y, n), b = cross(n, x);
    float size = dot(x, a);
    if (abs(size) < 1e-12) return n;
    float3 tilt = (a * rise.x + b * rise.y) / size;
    tilt *= min(1, 1.2 / max(length(tilt), 1e-4));
    return normalize(n - tilt);
}

// the share of a metal's shine it keeps: floors, steps and gratings are trodden dull and roofs seen from below are bare
// sheets, sloping ones too; walls and pipes keep all of it
float Shiny(int kind, float3 n, float3 up) {
    float lies = dot(n, up);
    return kind == kMetal ? 1 - max(smoothstep(0.5, 0.7, lies), smoothstep(0.35, 0.55, -lies)) : 1;
}

float3 Lit(float3 c, float3 flat_n, float3 n, int kind, float shiny, float3 col) {
    static const float kDullShine = 10, kDullGloss = 0.08;  // of a metal floor: broad and faint
    static const float kShine[8] = {0, 0, 60, 70, 12, 10, 18, 45}, kGloss[8] = {0, 0, 0.5, 0.45, 0.12, 0.1, 0.22, 0.6};
    float3 l = ToView(kSun), v = normalize(-c);
    float tight = lerp(kDullShine, kShine[kind], shiny), gloss = lerp(kDullGloss, kGloss[kind], shiny);
    float was = 0.6 * saturate(dot(flat_n, l)) + 0.4 * saturate(dot(flat_n, v)) + 0.15;
    float now = 0.6 * saturate(dot(n, l)) + 0.4 * saturate(dot(n, v)) + 0.15;
    float shine = pow(saturate(dot(n, normalize(l + v))), tight) + 0.5 * pow(saturate(dot(n, v)), tight * 2);
    float flat_shine = 0.5 * pow(saturate(dot(flat_n, v)), tight * 2);
    return col * clamp(now / was, 0.45, 1.8) + col * max(shine - flat_shine * 0.6, 0) * gloss;
}

// from a print's place to w along one side, both in 1/256 m, the print's in 18 bits
float Along(float w, uint at) {
    float whole = floor(w * 256);
    return (float(int((uint(int(whole)) - at) << 14) >> 14) + w * 256 - whole) / 256;
}

// the deepest print at a place on the snow: how pressed, and its lit rim. pixel is how much ground a pixel covers: the
// edges are no sharper than that, so that far prints don't flicker
float2 Prints(float3 w, float pixel) {
    static const float kReach = 0.17;  // of a print
    float2 best = 0;
    if (more[4].w <= 0) return best;
    float sharp = min(5, 0.2 / max(pixel, 0.001));
    int2 from = int2(floor(w.xz - kReach)), to = int2(floor(w.xz + kReach));
    for (int cz = from.y; cz <= to.y; cz++) for (int cx = from.x; cx <= to.x; cx++) {
        uint cell = uint(cz & (kPrintCells - 1)) * kPrintCells + uint(cx & (kPrintCells - 1));
        uint listed = prints[cell >> 2][cell & 3], first = listed & 0xFFFF, end = first + (listed >> 16);
        for (uint i = first; i < end; i++) {
            uint4 two = prints[kPrintCells * kPrintCells / 4 + (i >> 1)];
            uint2 f = i & 1 ? two.zw : two.xy;
            float3 d = float3(Along(w.x, f.x & 0x3FFFF), w.y - float(int(f.x) >> 18) / 32, Along(w.z, f.y & 0x3FFFF));
            if (abs(d.x) > kReach || abs(d.z) > kReach || abs(d.y) > 0.35) continue;
            float fresh = float(f.y >> 25) / 127, turn = float((f.y >> 18) & 127) / 128 * 6.2831853;
            float2 l = float2(cos(turn) * d.x - sin(turn) * d.z, sin(turn) * d.x + cos(turn) * d.z);
            float ball = length(float2(l.x / 0.052, (l.y - 0.05) / 0.08));
            float heel = length(float2(l.x / 0.044, (l.y + 0.085) / 0.05));
            float waist = length(float2(l.x / 0.034, (l.y + 0.02) / 0.07));
            float e = min(min(ball, heel), waist), near = sharp / 5;
            float pressed = saturate((1 - e) * sharp) * (0.8 + 0.2 * near * sin(l.y * 190)) * fresh;
            best = max(best, float2(pressed, saturate(1 - abs(e - 1.12) * 5) * near * fresh * (1 - pressed)));
        }
    }
    return best;
}

// a glint in some cells of 1.5 cm, each facing its own way, so they come and go as the view moves
// all of them to 28 metres off, then fading out
float Sparkle(float3 w, float3 view_way, float z, float far) {
    static const float kCell = 0.015;
    float2 cell = floor(w.xz / kCell);
    float3 h = Hash3(float3(cell.x, 7919, cell.y));
    float there = 1 - smoothstep(28, 45, far);
    if (h.x > 0.5 || there <= 0) return 0;
    float3 facet = normalize(float3(0, 3, 0) + Hash3(float3(cell.x * 5 + 31, 3, cell.y * 5 + 31)) * 2 - 1);
    float glint = pow(saturate(dot(facet, normalize(view_way + float3(0, 1, 0)))), 200);
    float2 at = (cell + 0.2 + 0.6 * h.yz) * kCell;
    float size = max(0.003, z * proj.y * 2 / vp.w * 1.3);
    return there * glint * saturate(1 - length(w.xz - at) / size);
}

// the flakes between the eye and the scene: its ray walked through two layers of cells, a flake in each while it snows
float Flakes(float3 c, int q) {
    static const float kFrom[2] = {0.4, 7};
    // by quality, then layer: the cells' size, and how far the flakes go
    static const float kSide[6] = {1.5, 0, 1.3, 3.4, 1.05, 2.6}, kTo[6] = {5, 0, 7, 14, 7, 20};
    float3 eye = float3(more[0].w, more[1].w, more[2].w);
    float far = length(c), clear = 1;
    float3 way = World(c / far) - eye;
    way += (abs(way) < 1e-5) * 2e-5;
    float pixel = 2 * proj.y / vp.w;
    for (int layer = 0; layer < (q == kLow ? 1 : 2); layer++) {
        float side = kSide[q * 2 + layer], to = kTo[q * 2 + layer];
        float start = max(kFrom[layer], more[4].x - 1), end = min(far, to);
        if (start >= end) continue;
        float3 from = eye - more[5].xyz * (1 + 0.15 * layer) + float3(17.3, 5.1, 9.7) * layer * side;
        float3 at = from + way * start, cell = floor(at / side);
        float3 go = sign(way), across = abs(side / way);
        float3 next = start + ((cell + max(go, 0)) * side - at) / way;
        float t = start;
        for (int k = 0; k < 12 && t < end; k++) {
            float3 h = Hash3(cell + layer * 4099);
            float own = frac(h.x * 31);
            if (own < more[4].y) {
                float3 flake = (cell + 0.15 + 0.7 * h) * side;
                flake.xz += sin(more[3].x * (0.5 + h.yz) + h.zy * 6.28) * 0.1;
                float along = dot(flake - from, way);
                if (along > start && along < end) {
                    float size = 0.01 + 0.01 * own, seen = max(size, along * pixel * 1.5);
                    float a = saturate(1.2 - length(from + way * along - flake) / seen);
                    a *= a * min(1, size * size / (seen * seen) * 4) * saturate(1.15 - along / 20);
                    if (q != kHigh && layer == (q == kLow ? 0 : 1)) a *= saturate(to - along);
                    clear *= 1 - a * saturate((along - 0.4) * 2);
                }
            }
            // on into the nearest cell beside this one, with no branch: pixels side by side go different ways
            t = min(next.x, min(next.y, next.z));
            float3 on = next.x < next.y && next.x < next.z ? float3(1, 0, 0) : next.y < next.z ? float3(0, 1, 0) : float3(0, 0, 1);
            next += across * on;
            cell += go * on;
        }
    }
    return 1 - clear;
}

// the scene as it is, its depth in alpha: what the water about to be drawn lies over
float4 beneath(float4 pos : SV_Position) : SV_Target {
    return float4(scene.Load(int3(pos.xy, 0)).rgb, Raw(int2(pos.xy)));
}

float3 Reflected(float2 px, float3 c, float3 n, float3 up, int kind, float shiny, float wet, float3 col,
                 int q) {
    static const float kMirror[8] = {0, 0, 0.6, 0.8, 0, 0.5, 0.5, 0.45};
    if (dot(n, up) < 0.75 && kind != kMetal) return col;
    // a level's strength (Fort Knox's half) leaves its gold bars whole: they go by their colour, yellow over blue
    float gold = saturate((min(col.r, col.g) - col.b) * 6 - 0.5);
    float share = kMirror[kind] * shiny * (kind == kGround || kind == kStone ? wet : 1) * lerp(more[3].z, 1, gold);
    if (share < 0.01) return col;
    float3 v = normalize(c), hit;
    float met = March(c, reflect(v, n), px, q, 32, hit);
    float fresnel = 0.35 + 0.65 * pow(1 - saturate(dot(-v, n)), 3);
    return lerp(col, hit, saturate(share * fresnel * met));
}

// Beringia's sea (game::PcMapSea): the game has a flat sheet that ends at the map's edge there. Here every view ray that
// goes under the sea's level before it meets anything is open water, out to the horizon: dark, with small waves, ice
// drifting on it and the edge of the pack far off in the haze. The sky's picture, small and in blocks, is smoothed.
static const float3 kSeaHaze = float3(0.60, 0.655, 0.70);
bool Sky(float2 px) { return KindAt(int2(px)) == kWater; }  // by its mark (kSkyOfSea): its depth is a dome's, uneven
// a noise's slope, x and y, and itself, about 0
float3 NoiseSlope(float2 x) {
    float2 i = floor(x), f = frac(x), u = f * f * (3 - 2 * f), du = 6 * f * (1 - f);
    float a = Hash(i), b = Hash(i + float2(1, 0)), c = Hash(i + float2(0, 1)), d = Hash(i + 1);
    return float3(du * (float2(b - a, c - a) + (a - b - c + d) * u.yx), lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y) - 0.5);
}
float Cloudy(float2 p, int octaves) {  // about 0, most of it within 1
    float sum = 0, high = 1;
    for (int i = 0; i < octaves; i++) {
        sum += (Noise(p) - 0.5) * high;
        p = float2(p.x * 1.6 - p.y * 1.2, p.x * 1.2 + p.y * 1.6) + 7.3;
        high *= 0.55;
    }
    return sum * 3;
}
float3 SeaSky(float2 px, float3 d, float3 col, int quality) {
    float3 sum = col;
    float n = 1;
    int most = quality == kLow ? 6 : quality == kMedium ? 10 : 16;
    float turn = Dither(px) * 6.283;
    for (int i = 0; i < most; i++) {
        float2 at = px + sqrt((i + 0.5) / most) * vp.w * 0.018 * float2(cos(i * 2.4 + turn), sin(i * 2.4 + turn));
        if (Outside(at) || !Sky(at)) continue;
        sum += SceneAt(at);
        n++;
    }
    sum /= n;
    float2 over = d.xz / (max(d.y, 0) + 0.22);
    sum += Cloudy(over * 1.7, quality == kLow ? 3 : 5) * float3(0.022, 0.022, 0.02);
    sum = lerp(sum, kSeaHaze, exp(-max(d.y, 0) / 0.071) * 0.85);
    float2 round = d.xz / max(length(d.xz), 1e-4);
    float top = 0.0085 + 0.006 * clamp(Cloudy(round * 9, 5), -1.1, 2.5), dot_high = 2 * proj.y / vp.w;
    return lerp(sum, float3(0.77, 0.81, 0.84), saturate((top - d.y) / dot_high + 0.5) * 0.55);
}
float3 Sea(float2 px, float3 eye, float3 d, float3 v, float t, float ground, float3 col, int quality) {
    float3 at = eye + d * t;
    float away = t * length(d.xz), high = eye.y - at.y, time = more[3].x * kTurn;
    float dot_wide = 2 * proj.y / vp.w * t, dot_long = dot_wide / max(-d.y, 1e-4);  // what a pixel spans, across and away
    // waves, each size gone before it is smaller than a pixel
    static const float kOften[5] = {0.16, 0.45, 1.3, 3.4, 8};
    static const float kSteep[5] = {0.10, 0.12, 0.13, 0.12, 0.10};
    static const float kRounds[5] = {4, 7, 12, 20, 33};
    float2 slope = 0;
    for (int k = 0; k < (quality == kLow ? 3 : 5); k++) {
        float seen = saturate(1.5 - sqrt(dot_wide * dot_long) * kOften[k] * 4);
        if (seen <= 0) break;
        // two fields that go round against each other: the clock starts again unseen
        float2 go = float2(cos(time * kRounds[k] + k), sin(time * kRounds[k] + k)) * 1.6;
        float2 p = float2(at.x * 0.9 + at.z * 0.43, (at.z * 0.9 - at.x * 0.43) * 1.7) * kOften[k];
        slope += (NoiseSlope(p + go).xy + NoiseSlope(p.yx * 0.83 - go + 31.7).yx) * kSteep[k] * seen;
    }
    float3 n = normalize(float3(-slope.x, 1, -slope.y));
    float facing = saturate(dot(-d, n));
    float fresnel = 0.03 + 0.85 * pow(1 - facing, 5);
    float3 deep = float3(0.045, 0.105, 0.125) * (1 + 0.12 * Cloudy(at.xz * 0.05, 3)), mirrored = float3(0.50, 0.565, 0.62), hit = 0;
    if (quality != kLow && away < 120) {
        float3 calm = normalize(float3(n.x * 0.35, n.y, n.z * 0.35));
        float met = March(v * t, ToView(reflect(d, calm)), px, quality, 32, hit);
        mirrored = lerp(mirrored, hit * 0.9, met * saturate(3 - away / 40));
    }
    float3 sea = lerp(deep, mirrored, fresnel) + saturate(length(slope) - 0.16) * 0.10 * float3(0.8, 0.95, 1);
    // what lies just under it: the foot of the ice, a hull
    sea = lerp(sea, col * float3(0.45, 0.75, 0.8), 0.7 * exp(-max(ground - t, 0) * 0.55) * (1 - fresnel));

    // the ice adrift, thickest in belts
    float2 p = at.xz + 14 * float2(cos(time), sin(time));
    int octaves = quality == kLow ? 4 : clamp(int(log2(24 / max(dot_wide * 2, 0.02))), 3, 7);
    float ice = Cloudy(p / 34, octaves) + 0.75 * Cloudy(p / 260 + 3.7, 2);
    float soft = clamp(sqrt(dot_wide * dot_long) * 0.05, 0.015, 0.7);
    float floe = smoothstep(0.62, 0.62 + soft, ice), rim = smoothstep(0.42, 0.62, ice) * (1 - floe);
    float3 snow = float3(0.70, 0.745, 0.78) * (1 + 0.10 * Cloudy(p * 0.9, 3) * saturate(1.5 - dot_long));
    snow *= lerp(0.80, 1, smoothstep(0.62, 0.78, ice));  // its wet edge
    sea = lerp(sea, float3(0.10, 0.26, 0.31), rim * 0.4);
    sea = lerp(sea, snow, floe * 0.92);
    return lerp(sea, kSeaHaze, 1 - exp(-away / 650));
}
// whether the pixel is the sea's or its sky's, and what it looks like then
bool AtSea(float2 px, float3 c, inout float3 col, int quality) {
    float3 v = normalize(ViewOf(px, 0.5) * sign(ViewOf(px, 0.5).z));
    float3 eye = float3(more[0].w, more[1].w, more[2].w), d = World(v) - eye;
    float level = more[3].y - 5000, ground = Sky(px) ? 1e6 : length(c);
    if (eye.y <= level) {  // under it, but not through its surface
        float out_at = d.y > 0 ? (level - eye.y) / d.y : 1e6;
        col = lerp(float3(0.05, 0.12, 0.14), col, exp(-min(ground, out_at) * 0.18));
        return true;
    }
    float t = d.y < -1e-5 ? (eye.y - level) / -d.y : 1e6;
    if (t < min(ground, 1e5)) {
        col = Sea(px, eye, d, v, t, ground, col, quality);
        return true;
    }
    if (ground < 1e6) return false;
    col = SeaSky(px, d, col, quality);
    return true;
}

// Island Infiltration's sea (driving/ambient_occlusion.cpp), Beringia's for a warm one: open water out to the horizon in
// place of the sheet with a tiled picture that goes along with the sky, and over the rivers' mouths at its level. The
// far sea and the sky's foot both go over into one haze, the mean colour of that sky's lowest degrees each way round.
// For each part: the drive, the flight and the last.
static const float3 kIslandHaze[3] = {float3(0.777, 0.725, 0.665), float3(0.809, 0.486, 0.245), float3(0.806, 0.486, 0.245)};
static const float3 kIslandHazeX[3] = {float3(-0.010, -0.007, -0.003), float3(-0.027, -0.018, 0.003), float3(-0.027, -0.019, 0.002)};
static const float3 kIslandHazeZ[3] = {float3(-0.024, -0.017, -0.012), float3(-0.150, -0.115, -0.002), float3(-0.150, -0.118, -0.004)};
static const float3 kIslandHigh[3] = {float3(0.52, 0.65, 0.78), float3(0.46, 0.41, 0.44), float3(0.46, 0.41, 0.44)};
static const float3 kIslandDeep[3] = {float3(0.115, 0.215, 0.250), float3(0.130, 0.148, 0.160), float3(0.130, 0.148, 0.160)};
static const float3 kIslandSunWay[3] = {float3(-0.9023, 0.3162, -0.2932), float3(-0.5226, 0.2211, -0.8234), float3(-0.4570, 0.3162, -0.8313)};
static const float3 kIslandSunLit[3] = {float3(0.95, 0.86, 0.70), float3(1.2, 0.78, 0.38), float3(1.2, 0.78, 0.38)};
float3 IslandHaze(float3 d, int part) {
    float2 round = d.xz / max(length(d.xz), 1e-4);
    return kIslandHaze[part] + kIslandHazeX[part] * round.x + kIslandHazeZ[part] * round.y;
}
// the share of the light from w that reaches the water at px, by what the scene shows where the way to it ends or leaves
// the view: a cliff there goes on above it
float OpenTo(float2 px, float3 w) {
    float open = 0;
    for (int k = 0; k < 4; k++) {
        float3 r = ToView(w + float3(w.z, 0, -w.x) * ((k + Dither(px)) * 0.02 - 0.04));
        if (r.z < 0.05) return 1;
        float2 to = ToPixel(r) - px, room = (to > 0 ? vp.xy + vp.zw - 1 - px : vp.xy - px) / (abs(to) < 1e-3 ? 1e-3 : to);
        open += Raw(Within(px + to * saturate(min(room.x, room.y)))) <= 0;
    }
    return open / 4;
}
// shore: metres of water over what lies under it, along the view and down
float3 IslandSea(float2 px, float3 eye, float3 d, float3 v, float t, float2 shore, float3 col, int quality, int part) {
    // each size of wave turned its own way, and gone into a mean before it is smaller than a pixel
    static const float kOften[7] = {0.013, 0.045, 0.16, 0.45, 1.3, 3.4, 8};
    static const float kSteep[7] = {0.05, 0.08, 0.10, 0.13, 0.13, 0.14, 0.13};
    static const float kRounds[7] = {6, 9, 14, 18, 24, 31, 40};
    static const float2 kTurned[7] = {float2(0.90, 0.43), float2(0.17, 0.98), float2(-0.62, 0.78), float2(0.98, -0.21),
                                      float2(0.53, 0.85), float2(-0.29, 0.96), float2(0.76, -0.65)};
    float3 at = eye + d * t;
    float away = t * length(d.xz), time = more[3].x * kTurn;
    float dot_wide = 2 * proj.y / vp.w * t, dot_long = dot_wide / max(-d.y, 1e-4);
    float dot_size = sqrt(dot_wide * dot_long);
    // gusts: darker, rougher water in patches of no fixed size
    float gust = saturate(0.5 + 0.45 * Cloudy(at.xz / 210, quality == kLow ? 2 : 3) * saturate(2 - dot_size / 60));
    float2 slope = 0;
    float lost = 0;
    for (int k = 0; k < (quality == kLow ? 5 : 7); k++) {
        float seen = saturate(1.5 - dot_size * kOften[k] * 3), steep = kSteep[k] * lerp(0.75, 1.25, gust);
        lost += steep * steep * (1 - seen * seen) * 0.7;
        if (seen <= 0) continue;
        float2 go = float2(cos(time * kRounds[k] + k), sin(time * kRounds[k] + k)) * 1.6, w = kTurned[k];
        float2 p = float2(dot(at.xz, w), dot(at.xz, float2(-w.y, w.x)) * 1.7) * kOften[k];
        float2 s = (NoiseSlope(p + go).xy + NoiseSlope(p.yx * 0.83 - go + 31.7).yx) * steep * seen;
        slope += w * s.x + float2(-w.y, w.x) * s.y;
    }
    float3 n = normalize(float3(-slope.x, 1, -slope.y)), haze = IslandHaze(d, part), hit = 0;
    float rough = sqrt(lost), facing = saturate(max(dot(-d, n), 0) + rough * 0.65);
    float fresnel = 0.03 + 0.85 * pow(1 - facing, 5);
    float3 deep = kIslandDeep[part] * (1 + 0.10 * Cloudy(at.xz * 0.03, 2) * saturate(2 - dot_size / 10));
    // the side towards the light is the brighter
    deep *= clamp(1 - 1.6 * dot(slope, kIslandSunWay[part].xz), 0.6, 1.6);
    float3 r = reflect(d, n);
    float up = max(r.y, 0) + rough * 0.8;
    float3 mirrored = lerp(IslandHaze(r, part), kIslandHigh[part], 1 - exp(-up * 5)) * 0.92;
    // a crest's far side shows the next wave, not the sky
    mirrored = lerp(mirrored, deep + 0.10, saturate(-r.y * 5));
    float met = 0;
    if (quality != kLow && away < 420) {
        float3 calm = normalize(float3(n.x * 0.7, n.y, n.z * 0.7));
        march_ends = true;
        met = March(v * t, ToView(reflect(d, calm)), px, quality, 32, hit) * saturate(3 - away / 140);
        mirrored = lerp(mirrored, hit * 0.9, met);
    }
    float3 sea = lerp(deep, mirrored, fresnel);
    // light through the crests
    sea += saturate(length(slope) - 0.18) * 0.09 * kIslandHigh[part];
    // the sun's path: the share of the waves that lean the way that mirrors it, in the ones seen and in those lost
    float3 h = normalize(kIslandSunWay[part] - d);
    float2 lean = h.xz / h.y + slope;
    float spread = lost + 0.004;
    float glitter = exp(-dot(lean, lean) / (2 * spread)) * min(0.030 / spread, 5) * (0.35 + 0.65 * fresnel);
    // none where a rock stands before the sun
    float3 sun = normalize(kIslandSunWay[part] + float3(slope.x, 0, slope.y) * 0.5);  // so that the waves break the edge
    if (glitter > 0.02 && away < 900) {
        march_ends = true;
        glitter *= 1 - min(March(v * t, ToView(sun), px, quality, 32, hit) * 2, 1);
        glitter *= OpenTo(px, sun);
    }
    sea = 1 - (1 - sea) * exp(-kIslandSunLit[part] * glitter);
    // what lies just under it: the foot of a rock, the sand; and the foam round them
    sea = lerp(sea, col * float3(0.55, 0.80, 0.80), 0.75 * exp(-shore.x * 0.45) * (1 - fresnel));
    float foam = Noise(at.xz * 1.7 + float2(cos(time * 21), sin(time * 21)) * 1.2) * 0.6 + Noise(at.xz * 5.3 - time * 40) * 0.4;
    float wash = shore.y * 1.6 + 0.35 * sin(time * 60 + Noise(at.xz * 0.12) * 9);
    sea = lerp(sea, float3(0.74, 0.76, 0.75), smoothstep(0.35, 0.75, foam) * saturate(1 - wash) * 0.6);
    // the haze, by how far off, and by how near the horizon for an eye low over the water
    float dim = max(1 - exp(-away / 2600), exp(d.y / 0.016));
    return lerp(sea, haze, dim);
}
bool AtIsland(float2 px, float3 c, inout float3 col, int quality) {
    static const float kFoot = 0.028;  // of the sky, that the haze rises over
    int part = int(more[3].z);
    float3 v = normalize(ViewOf(px, 0.5) * sign(ViewOf(px, 0.5).z));
    float3 eye = float3(more[0].w, more[1].w, more[2].w), d = World(v) - eye;
    float level = more[3].y - 20000;
    if (eye.y <= level) return false;
    // the sky leaves no depth: what has none is sky or the sheet of sea under it
    bool open = Raw(Within(px)) <= 0;
    float t = d.y < -1e-5 ? min((eye.y - level) / -d.y, 1e5) : 1e6, ground = open ? 1e6 : length(c), share = 1;
    float2 shore = (ground - t) * float2(1, -d.y);
    if (!open && KindAt(int2(px)) == kWater) {
        // a river's mouth, lying level: the falls and what is above them stay the game's
        float over = World(c).y - level;
        share = saturate((4 - over) / 3) * saturate((over + 9) / 3) * smoothstep(0.86, 0.96, abs(dot(Normal(px, c), more[1].xyz)));
        if (share <= 0) return false;
        t = min(t, ground);
        shore = 1e6;
    }
    float3 was = col;
    if (t < ground || shore.x >= 1e6) {
        if (t > 1e5) return false;
        col = lerp(was, IslandSea(px, eye, d, v, t, shore, col, quality, part), share);
    } else {
        if (!open) return false;
        col = lerp(col, IslandHaze(d, part), min(exp((0.006 - d.y) / kFoot), 1));
    }
    col += (Dither(px) - 0.5) / 255;  // or the haze shows in steps
    return true;
}

// Caviar's harbour (game::PcMapLake): past the map's edge its water goes on to the hills, where the sky's picture had a
// plain blue ground. The same water as the map's own, which it meets without a seam; far off it mirrors the night sky.
bool AtLake(float2 px, float3 c, inout float3 col, int quality) {
    float3 v = normalize(ViewOf(px, 0.5) * sign(ViewOf(px, 0.5).z)), up = more[1].xyz;
    float3 eye = float3(more[0].w, more[1].w, more[2].w), d = World(v) - eye;
    float level = more[3].y - 8000;
    if (eye.y <= level || d.y > -1e-4 || (Raw(Within(px)) > 0 && length(c) < 200)) return false;
    float t = (eye.y - level) / -d.y;
    float3 water = Water(px, v * min(t, 2000), float3(0, 0, 0), up, quality), sky = float3(0.022, 0.024, 0.055);
    float2 over = ToPixel(ToView(float3(d.x, -d.y, d.z)));
    float2 at = (eye + d * t).xz, drift = float2(sin(more[3].x * kTurn * 9), cos(more[3].x * kTurn * 7)) * 3;
    float wave = Noise(at * float2(0.5, 0.9) + drift) + 0.6 * Noise(at.yx * float2(1.7, 1.1) - drift * 1.7) - 0.8;
    over.y += wave * vp.w * 0.02 * saturate(60 / t);
    if (!Outside(over) && (Raw(Within(over)) <= 0 || length(View(over)) > 200)) sky = lerp(sky, SceneAt(over), saturate(min(over.x - vp.x, vp.x + vp.z - over.x) / (vp.z * 0.12)));
    float ripple = 0.9 + 0.35 * wave * saturate(80 / t), far = smoothstep(8, 60, t);
    water = max(water, sky * 0.85 * ripple * far * pow(1 - saturate(-d.y), 3));
    col = lerp(water, float3(0.03, 0.03, 0.07), 0.6 * (1 - exp(-t / 900)));
    return true;
}

float4 Surface(float4 pos, int q) {
    float4 was = scene.Load(int3(pos.xy, 0));
    int kind = KindAt(int2(pos.xy));
    float3 c = View(pos.xy), up = more[1].xyz, col = was.rgb;
    float fogged = fog.z * saturate(fog.x * c.z + fog.y);
    if (more[3].y > 10000) {
        if (!AtIsland(pos.xy, c, col, q)) discard;
        return float4(col, was.a);
    }
    // not in one condition: HLSL works out both sides of &&, and AtSea would leave its sea in col on every level's water
    if (more[3].y > 7000) {
        if (!AtLake(pos.xy, c, col, q)) discard;
        return float4(col, was.a);
    }
    if (more[3].y > 4000) {
        if (AtSea(pos.xy, c, col, q)) return float4(col, was.a);
    }
    if (fogged >= 1) kind = 0;
    bool near_view = c.z < 0.75;
    bool late = fog.w > 0;  // only the water drawn since
    if (kind == kWater && more[3].y > 0) {
        // a fall, or water's light on a wall, stays the game's
        float along = dot(Normal(pos.xy, c), up);
        if (along > 0.9 || (along > -0.9 && Level(pos.xy, c))) col = Water(pos.xy, c, col, up, q);
        else if (along < -0.9 && more[3].y > 1.5) col = Underside(pos.xy, c, col, up, q);
    } else if (!late && !near_view && kind != kWater) {
        col = Caustics(pos.xy, c, col);
    }
    if (!late && kind > kWater && !near_view && !Character(pos.xy)) {
        float3 x, y, n = NormalAcross(pos.xy, c, x, y), bump = n, w = World(c);
        float shiny = Shiny(kind, n, up);
        float close = saturate((c.z - 0.75) * 3) * saturate(1.6 - c.z / 12);
        if (more[3].w > 0 && close > 0) {
            bump = Bumped(pos.xy, c, n, x, y, kind, q);
            col = lerp(col, Lit(c, n, bump, kind, shiny, col), close);
        }
        float wet = more[4].z;
        if (wet > 0) wet *= smoothstep(0.4, 0.65, Noise(w.xz * 0.7) * 0.7 + Noise(w.xz * 2.3) * 0.3);
        // the rain runs off sloping stone: a tiled roof only glistens, where a floor holds puddles
        if (kind == kStone) wet *= lerp(0.12, 1, smoothstep(0.955, 0.985, dot(n, up)));
        if (more[3].z > 0) col = Reflected(pos.xy, c, normalize(lerp(n, bump, 0.4)), up, kind, shiny, wet, col, q);
        if (more[4].x > 0 && kind == kSnow && dot(n, up) > 0.6) {
            float across = 2 * proj.y * c.z / vp.w;  // a pixel's width there, longer on ground seen from the side
            float2 print = Prints(w, across / sqrt(max(dot(n, normalize(-c)), 0.02)));
            col = lerp(col, col * float3(0.62, 0.69, 0.84), print.x * 0.85) + print.y * 0.12 * col;
            float3 eye = float3(more[0].w, more[1].w, more[2].w);
            col += Sparkle(w, normalize(eye - w), c.z, length(c)) * (1 + 4 * Luma(was.rgb)) * Luma(was.rgb) * float3(0.9, 0.95, 1);
        }
    }
    col = lerp(col, was.rgb, fogged);
    if (more[4].y > 0 && !near_view && !late) {
        float a = Flakes(c, q);
        col = lerp(col, max(more[5].www * float3(0.95, 0.98, 1), col * 1.05), a);
    }
    if (all(col == was.rgb)) discard;
    return float4(col, was.a);
}
float4 surface(float4 pos : SV_Position) : SV_Target { return Surface(pos, kHigh); }
float4 surface_medium(float4 pos : SV_Position) : SV_Target { return Surface(pos, kMedium); }
float4 surface_low(float4 pos : SV_Position) : SV_Target { return Surface(pos, kLow); }
)";

}  // namespace gpu

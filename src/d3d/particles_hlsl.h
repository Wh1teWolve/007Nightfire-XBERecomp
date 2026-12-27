#pragma once

// Explosions' particles (game/explosions.cpp), after kAoHlsl and the passes it is joined to. Their look is 007 Nightfire
// Remastered's GPU particles (MIT, third_party/nightfire_remastered); here the game's side moves them and each view draws
// them, so split screen views keep their own. fog.w of them, three vectors each from prints[0], in the view: the place
// and kind * 16 + size (metres); the colour and how far through its life; the motion (metres a second) and its turn.
// opt.zw the whole target's size (the pass draws over all of it, its scissor the view). Kinds: 0 a spark, 1 smoke,
// 2 fire, 3 a chip, 4 dust, 5 a drop of water, 6 a ring spreading over water (its colour and motion the world's x and z
// in the view: it lies flat, its size the ring's last radius), 7 a flake of snow and 8 its powder (drawn as a chip
// and as dust; their colour the place they were thrown from in the view, they take the scene's colour round it: lit as
// the snow they came from), 9 a column of water thrown up and 10 the crown round its foot (their colour the world's up
// in the view; they stand up from the water, their size a half width), 11 a splash's mist, 13 the flash of a rifle far off.
// Sparks, fire and it are added,
// the rest blended over (premultiplied). scene a copy of the target before them. Water is lit by it: its foam as light
// as the water and what is round it, not a colour of its own, and a ring bends what is under it rather than lighten it.
// scorch: the marks explosions leave on the floor, multiplied into the scene after its opaque list. more[0] the
// world's up, more[1] its x and more[2] its z in the view, then two vectors each for fog.w marks: the middle (on the
// floor) and the radius, then how dark, a seed and the floor's normal there (world x and z; it faces up). Only what
// lies along that floor near the middle takes it, fading off it and off what faces some other way, so people stay
// clean and a slope takes it whole.
namespace gpu {

inline constexpr const char* kParticlesHlsl = R"(
float4 Part(uint i) { return asfloat(prints[i]); }
struct PartV {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation float4 info : TEXCOORD1;  // kind, how far through its life, view distance, radius (metres)
    nointerpolation float4 col : TEXCOORD2;
    nointerpolation float3 base : TEXCOORD3;  // water's: its middle on the screen, pixels, and a pixel's size there
    nointerpolation float4 cloud : TEXCOORD4;  // a smoke cloud's: seconds, its seed, how thick, steps through it
};
// its place on the screen times its distance, so a corner behind the eye stays where it is and the triangle is cut at
// the eye; throwing out that one corner made a wedge of a column or mist puff beside the eye out to the screen's corner
float2 ToClip(float3 v) {
    float2 px = ((v.xy / proj.xy + proj.zw * v.z) * float2(0.5, -0.5) + 0.5 * v.z) * vp.zw + vp.xy * v.z;
    return px / opt.zw * float2(2, -2) + float2(-1, 1) * v.z;
}
PartV particle_vs(uint id : SV_VertexID) {
    PartV o = (PartV)0;
    o.pos = float4(2, 2, 0.5, 1);  // none: off the screen
    uint i = id / 6, c = id % 6;
    if (i >= uint(fog.w)) return o;
    float4 a = Part(i * 3), b = Part(i * 3 + 1), m = Part(i * 3 + 2);
    const float2 corners[6] = {float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(-1, 1)};
    float2 cn = corners[c];
    int kind = int(a.w / 16);
    float size = a.w - kind * 16, t = b.w;
    int shape = kind == 7 ? 3 : kind == 8 ? 4 : kind;
    float3 v = a.xyz;
    if (kind == 12) {
        // a smoke grenade's cloud: a ball of its size about its middle, stepped through in the pixel shader. From far
        // off a square over the ball, nearer than it so nothing in front of it is left out; near, the whole view
        float d = length(v);
        if (d < size * 1.3 || v.z < size * 1.1) {
            o.pos = float4(cn, 0.5, 1);
        } else {
            float s = (d - size) / d, rr = size * s * d / sqrt(d * d - size * size) * 1.08;
            float3 at = v * s + float3(cn * rr, 0);
            o.pos = float4(ToClip(at), 0.5 * at.z, at.z);
        }
        o.uv = cn;
        o.info = float4(kind, t, v.z, size);
        o.col = b;  // the world's up in the view, and its x's first part
        o.base = v;
        o.cloud = m;
        return o;
    }
    if (v.z < 0.12) return o;
    float px = 2 * proj.y * v.z / vp.w;  // a pixel at its distance, metres
    float3 at;
    float r;
    if (kind == 6) {
        r = size;
        at = v + (m.xyz * cn.x + b.rgb * cn.y) * r;
    } else if (kind == 9 || kind == 10) {
        // up from the water, turned to the eye: a column four and a half times as high as it is wide, a crown
        // a little higher than it is wide
        float3 up = normalize(b.rgb), side = cross(up, normalize(v));
        side = length(side) > 1e-3 ? normalize(side) : float3(1, 0, 0);
        r = max(size, 2 * px);
        float high = kind == 9 ? 4.5 * r : 1.4 * r;
        at = v + side * (cn.x * r * (kind == 10 ? 1.2 : 1)) + up * ((cn.y * 0.5 + 0.5) * high * 1.08 - 0.04 * high);
    } else if (kind == 13) {
        r = max(size, 0.075 * proj.y * v.z);  // never less across than some thirteenth of the view, zoomed in or not
        at = v + float3(cn * r, 0);
    } else if (kind == 0 || kind == 5) {
        float3 back = v - m.xyz * 0.03;
        if (back.z < 0.1) back = v;
        float2 ax = v.xy / v.z - back.xy / back.z;
        float2 dir = length(ax) > 1e-7 ? normalize(ax) : float2(0, 1);
        float2 perp = float2(-dir.y, dir.x);
        // far off at least some 2.5 pixels long (plus its ends) and 2 wide, growing smoothly into its own size near
        float len = length(ax) * v.z, want = sqrt(len * len + 6.25 * px * px);
        back = len > 1e-5 * v.z ? v + (back - v) * (want / len) : v - float3(dir * want, 0);
        if (back.z < 0.1) back = v - float3(dir * want, 0);
        r = sqrt(size * size + 0.8 * px * px);
        at = (cn.y > 0 ? v : back) + float3(perp * cn.x * r + dir * cn.y * r, 0);
    } else {
        float grow = shape == 1 ? 1 + 2.0 * sqrt(t) : shape == 2 ? 0.6 + 1.2 * t : shape == 4 || shape == 11 ? 1 + 2.5 * t : 1;
        // far off at least a few pixels across (chips 2.4, dust 5, smoke and fire 6), growing smoothly into its size
        float least = shape == 3 ? 1.2 : shape == 4 || shape == 11 ? 2.5 : 3.0;
        r = sqrt(size * size * grow * grow + least * least * px * px);
        float ang = m.w;
        float2 rc = float2(cn.x * cos(ang) - cn.y * sin(ang), cn.x * sin(ang) + cn.y * cos(ang));
        at = v + float3(rc * r, 0);
    }
    o.pos = float4(ToClip(at), 0.5 * at.z, at.z);
    o.uv = cn;
    o.info = float4(kind, t, v.z, r);
    o.col = float4(kind == 6 ? float3(1, 1, 1) : b.rgb, frac(m.w * 7.31));
    o.base = float3(ToPixel(v), px);
    return o;
}
float WaterNoise(float2 p) {
    float2 i = floor(p), f = frac(p);
    f = f * f * (3 - 2 * f);
    float a = frac(sin(dot(i, float2(127.1, 311.7))) * 43758.5453), b = frac(sin(dot(i + float2(1, 0), float2(127.1, 311.7))) * 43758.5453);
    float c = frac(sin(dot(i + float2(0, 1), float2(127.1, 311.7))) * 43758.5453), d = frac(sin(dot(i + 1, float2(127.1, 311.7))) * 43758.5453);
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}
// foam's light: what the scene is round where it is, near and some way out, a white as light as that and a little of its
// tint, between its mean and its brightest (foam takes in the light about it, lamps and lit walls), so it is dim over
// dark water and in a dark room, and never a blue of its own
float3 Foam(float2 at, float reach) {
    float3 sum = SceneAt(at) * 2;
    float most = 0;
    for (int k = 0; k < 12; k++) {
        float a = k * 0.5236;
        float3 s = SceneAt(at + float2(cos(a), sin(a)) * reach * (k % 2 ? 3.0 : 1.0));
        sum += s;
        most = max(most, dot(s, float3(0.3, 0.59, 0.11)));
    }
    float3 round = sum / 14;
    float l = dot(round, float3(0.3, 0.59, 0.11)), lit = lerp(l, most, 0.45);
    float3 c = lerp(lit.xxx, round * lit / max(l, 1e-3), 0.3) * 2.0 + 0.02;
    return min(c, 0.92) * float3(0.97, 0.99, 1.0);
}
// the light on the snow round where a flake was thrown from (in the view): the scene's colour a little way off it each
// side, where the scene there is that place and not something nearer, leaving out what is much darker than the
// brightest of them (the shot's own hole, a crack: the light on the snow is what the snow there shows). Not much darker
// than the scene behind the flake either (thrown from a shadow's edge over lit snow it read as dirt), and that alone if
// its spot is unseen, never a fixed light: one whose spot was hidden glowed at the particles' own 0.75 in a dark place
float3 SnowLight(float3 from, float2 own) {
    float3 behind = 0;
    for (int b = 0; b < 4; b++) behind += SceneAt(own + float2(b & 1 ? 3 : -3, b & 2 ? 3 : -3));
    behind *= 0.25;
    const float2 taps[6] = {float2(1, 0), float2(-1, 0), float2(0.5, 0.87), float2(-0.5, 0.87), float2(0.5, -0.87),
                            float2(-0.5, -0.87)};
    float3 seen[6];
    float lum[6], most = 0;
    int n = 0;
    if (from.z > 0.12) {
        for (int i = 0; i < 6; i++) {
            float3 at = from + float3(taps[i] * 0.14, 0);
            float2 px = ToPixel(at);
            if (any(px < vp.xy) || any(px >= vp.xy + vp.zw)) continue;
            float zs = View(px).z;
            if (abs(zs - at.z) > 0.25 + 0.04 * at.z) continue;
            seen[n] = SceneAt(px);
            lum[n] = dot(seen[n], float3(0.3, 0.59, 0.11));
            most = max(most, lum[n]);
            n++;
        }
    }
    if (n == 0) return behind;
    float3 sum = 0;
    float k = 0;
    for (int j = 0; j < n; j++) {
        if (lum[j] < 0.6 * most) continue;
        sum += seen[j];
        k += 1;
    }
    return max(sum / k, behind * 0.75);
}
// VOLUMETRIC SMOKE: a smoke grenade's cloud (game/smoke_volume.cpp, kind 12), after Counter-Strike 2's: a heap of
// puffs spread along the floor about the can, their surfaces worn into billows by noise that rolls slowly, stepped through from
// the eye (or where the ray meets its ball) to whatever is behind; shaded darker inside and under, as light as the
// place it is in. Everything in the cloud's own frame, the world's axes: turning the view turns nothing of it (its
// frame was once made from the view's own forward, so it turned with the camera and always showed the same face)
// rolling noise from a few waves bent by others: no table, no hash, a handful of sines a sample (the value noise it
// replaced took ten times the GPU's time; inside a cloud at 1080p on a laptop's own graphics, 24 ms a frame)
float SmokeNoise(float3 p) {
    float a = sin(p.x * 1.31 + sin(p.y * 1.73 + p.z * 0.91));
    float b = sin(p.z * 1.53 + sin(p.x * 1.17 - p.y * 0.83));
    float c = sin(p.y * 1.27 + sin(p.z * 1.41 + p.x * 0.77));
    return 0.5 + (a + b + c) * (1.0 / 6.0);
}
// value noise: smooth random values at the corners of a grid (iq's hash), no table: no lines or waves in it, for the
// fine grain of its edge
float SmokeHash(float3 p) {
    p = frac(p * 0.3183099 + 0.1) * 17;
    return frac(p.x * p.y * p.z * (p.x + p.y + p.z));
}
float SmokeValue(float3 x) {
    float3 i = floor(x), f = frac(x);
    f = f * f * (3 - 2 * f);
    return lerp(lerp(lerp(SmokeHash(i), SmokeHash(i + float3(1, 0, 0)), f.x),
                     lerp(SmokeHash(i + float3(0, 1, 0)), SmokeHash(i + float3(1, 1, 0)), f.x), f.y),
                lerp(lerp(SmokeHash(i + float3(0, 0, 1)), SmokeHash(i + float3(1, 0, 1)), f.x),
                     lerp(SmokeHash(i + float3(0, 1, 1)), SmokeHash(i + float3(1, 1, 1)), f.x), f.y), f.z);
}
// each size of noise turned from the last, so their waves never line up into stripes
static const float3x3 kSmokeTurn = {0.00, 0.80, 0.60, -0.80, 0.36, -0.48, -0.60, -0.48, 0.64};
static const int kSmokePuffs = 36;
// l in the cloud's frame, its ball's radius 1, up y, the floor at y = -0.3. Its body: a round core on the floor and
// many smaller puffs heaped over it, lower toward the rim, so its outline is lumps upon lumps (a few big round lobes
// read as plain balls). xyz the place, w the radius; their heights grow with rise as it billows up
void SmokePuffs(float seed, out float4 puffs[kSmokePuffs]) {
    for (int i = 0; i < kSmokePuffs; i++) {
        float h = seed * 13.7 + i * 3.17;
        float ang = i * 2.39996 + frac(sin(h) * 4375.85) * 0.6;
        float rr = 0.58 * sqrt((i + 0.5) / kSmokePuffs) * (0.85 + 0.3 * frac(sin(h * 1.7) * 2317.31));
        float cap = 1 - rr * rr / 0.36;
        float y = 0.16 + 0.72 * cap * frac(i * 0.618 + seed + frac(sin(h * 2.3) * 913.7) * 0.3);
        puffs[i] = float4(cos(ang) * rr, y, sin(ang) * rr, 0.16 + 0.12 * cap);
    }
}
// its body at l: a round core on the floor, a thin layer spread over the floor about it (smoke hugs the floor) and
// the puffs heaped over them. Above 0.35 inside
float SmokeShape(float3 l, float rise, float4 puffs[kSmokePuffs]) {
    float3 e = float3(l.x / 0.5, (l.y + 0.3) / (0.7 * rise), l.z / 0.5);
    float s = 1.1 * saturate(1 - length(e)) + 0.6 * saturate(1 - length(l.xz) / 0.62) * saturate(1 - (l.y + 0.3) / 0.22);
    for (int i = 0; i < kSmokePuffs; i++) {
        float3 d = l - float3(puffs[i].x, -0.3 + puffs[i].y * rise, puffs[i].z);
        float w = saturate(1 - dot(d, d) / (puffs[i].w * puffs[i].w));
        s += w * w;
    }
    return s;
}
// how thick the smoke is at l, and in n its noise there (for its light: the folds darker)
float SmokeDensity(float3 l, float radius, float secs, float seed, float rise, float4 puffs[kSmokePuffs], bool fine, out float n) {
    n = 0.5;
    if (l.y < -0.3 || dot(l, l) > 1) return 0;  // under the floor, out of its ball
    float3 drift = float3(0.05, 0.16, 0.03) * secs;  // rolling slowly up, as smoke does
    float3 q = l * radius * 1.3 + seed * 23 - drift;  // metres, the world's axes
    // the puffs' round surfaces bent by noise three ways, into billows (unbent they read as plain balls)
    float3 qw = q * 0.9;
    float3 bend = float3(SmokeNoise(qw + 1.7), SmokeNoise(mul(kSmokeTurn, qw) + 4.1), SmokeNoise(qw + 7.3)) - 0.5;
    float s = SmokeShape(l + bend * 0.1, rise, puffs);
    if (s < 0.05) return 0;
    float big = SmokeNoise(q * 1.6);
    n = big * 0.55 + SmokeNoise(mul(kSmokeTurn, q) * 3.4 + big * 1.5 - drift) * 0.45;
    // gentle billows worn into the surface, the middle left whole, a soft edge some way deep
    float base = saturate((s - 0.3 + (n - 0.5) * 0.8 * saturate(s * 2)) * 1.5);
    // and its edge fuzzy, reaching out past the body: in place of 1.7.2's strands (wisps), a noise some 20 and 10 cm
    // across, its highs kept where the body thins and beyond it, so the edge frays into soft fuzz. Thresholds gentle
    // and nothing finer (hard ones, and 5 cm detail, far finer than a step, dithered)
    float3 pg = q * 3.6 + 17.1;
    float g = SmokeValue(pg) * 0.65 + SmokeValue(mul(kSmokeTurn, pg) * 2.1 + 5.3) * 0.35;
    float fuzz = saturate((g - 0.4) * 2.5);
    fuzz *= fuzz;
    float body = base * base;
    float reach = saturate((s - 0.12) * 2.2) * (1 - body);
    float rho = saturate(body + reach * fuzz * 0.9);
    rho *= saturate((g - (1 - rho) * 0.8) * 3 + 0.6);
    return rho * saturate((l.y + 0.3) * 12);
}
// the light of the place it lies in, from the scene at fixed places in the world round it: sixteen on a ring a little
// wider than it, half at the floor and half at its middle. Each counts for less near the view's edges, close in front
// of the eye and where something nearer hides it, gently, and none counts for much: so as the view moves the light
// changes smoothly, never all at once (from eight spots that counted fully or not at all it flickered). Each spot a
// few pixels' average, a lamp in it at most a little past white; with none, a dim grey
// (Each spot was four pixels at a fixed distance, so whatever bright and small slid behind one lit the whole cloud up for
// a moment: now an area of the place's, its lamps held back before the average, and a lighter spot counts for less more than a dark one)
// In tilt, which way the place is lighter about it, in the cloud's frame (x side, y ahead), to light that side of it more
// the scene's colour over a round area about px, count places spread evenly in it
float3 SmokeSpot(float2 px, float reach, int count) {
    float3 sum = 0;
    for (int j = 0; j < count; j++) {
        float a = (j + 0.5) * 2.39996;
        float3 c = SceneAt(clamp(px + float2(cos(a), sin(a)) * sqrt((j + 0.5) / count) * reach, vp.xy, vp.xy + vp.zw - 1));
        sum += c / (1 + 0.35 * dot(c, float3(0.3, 0.59, 0.11)));
    }
    sum /= count;
    return sum / max(1 - 0.35 * dot(sum, float3(0.3, 0.59, 0.11)), 0.2);
}
float3 SmokeLight(float3 mid, float radius, float3 side, float3 ahead, float3 up, out float2 tilt) {
    float3 sum = float3(0.3, 0.3, 0.3);
    float k = 1;
    float2 lean = 0, seen = 0;
    float shown = 0, lums = 0;
    for (int i = 0; i < 16; i++) {
        float a = i * 0.3927;
        float3 at = mid + (side * cos(a) + ahead * sin(a)) * radius * 1.25 + up * radius * (i & 1 ? 0.15 : -0.25);
        float near = saturate((at.z - 0.5) * 0.5);
        if (near <= 0) continue;
        float2 px = ToPixel(at);
        float2 edge = min(px - vp.xy, vp.xy + vp.zw - px);
        float w = near * saturate(min(edge.x, edge.y) / (0.25 * vp.w));
        if (w <= 0) continue;
        w *= saturate(1.5 - (at.z - View(px).z) / (0.3 + 0.1 * at.z));  // something in front of it
        // an area as wide as a part of the cloud is there
        float3 c = SmokeSpot(px, clamp(length(ToPixel(at + float3(radius * 0.16, 0, 0)) - px), 8, 0.12 * vp.w), 6);
        float lum = dot(c, float3(0.3, 0.59, 0.11));
        // lighter spots counting for more: smoke takes the light of the lamps about it, not the dark walls'
        sum += c * w * (0.5 + lum);
        k += w * (0.5 + lum);
        lean += float2(cos(a), sin(a)) * lum * w;
        seen += float2(cos(a), sin(a)) * w;
        lums += lum * w;
        shown += w;
    }
    float3 round = sum / k;
    float l = dot(round, float3(0.3, 0.59, 0.11));
    // toward the lighter side, by how much lighter it is than the place's average, counted only as much as the spots
    // were seen (each fades in and out gently, so this changes slowly as the view moves)
    // (less what the spots' own lean would give were they all as light: half the ring hidden is no lean)
    float mean = lums / max(shown, 0.001);
    tilt = shown > 0 ? (lean - seen * mean) / shown / max(mean, 0.05) * saturate(shown / 6) : 0;
    // the place's own colour, mostly, as light as the place and a little darker, as smoke in it is (a grey with a little
    // tint looked apart from the level)
    return lerp(l.xxx, round, 0.9) * 0.9 + 0.02;
}
float4 SmokeCloud(PartV o, float zs) {
    float3 mid = o.base, up = normalize(o.col.xyz);
    // the world's x in the view (game/explosion_fx.cpp packs it into spare places), z from the two
    float tk = o.cloud.z;
    float3 xa = float3(o.col.w, o.cloud.y, 0);
    xa.z = sqrt(saturate(1 - dot(xa.xy, xa.xy))) * (tk < 0 ? -1 : 1);
    float3 side = normalize(xa - up * dot(xa, up));
    float3 ahead = cross(side, up);
    float radius = o.info.w, secs = o.cloud.x, thick = abs(tk) - 1;
    int steps = int(o.cloud.w);
    float seed = frac(o.cloud.w);
    const bool fine = steps > 24;  // HIGH (before the steps are cut to the ray's share)
    float2 ndc = (o.pos.xy - vp.xy) / vp.zw * float2(2, -2) + float2(-1, 1);
    float3 dir = float3((ndc - proj.zw) * proj.xy, 1);  // a step of 1 along it is a metre deeper
    float a = dot(dir, dir), b = dot(dir, mid), c = dot(mid, mid) - radius * radius, disc = b * b - a * c;
    if (disc <= 0) discard;
    float sq = sqrt(disc), t0 = max((b - sq) / a, 0.05), t1 = min((b + sq) / a, zs);
    if (t1 <= t0) discard;
    float2 tilt;
    float3 lit = SmokeLight(mid, radius, side, ahead, up, tilt);  // the scene is only the pixel shader's
    // and the light across it: the scene at nine places on a grid over the cloud (facing the eye, 0.7 of its radius
    // apart), smoothly blended over the pixels by how near each is, so a lamp or bright window behind or beside a part
    // of it lights that part, as light scattering in smoke does. (The scene round each pixel itself drew ghosts of it)
    float3 local = 0;
    float lk = 0;
    float2 c0 = ToPixel(mid);
    float spread = max(length(ToPixel(mid + float3(radius * 0.7, 0, 0)) - c0), 8);
    for (int gi = 0; gi < 9 && mid.z > 1; gi++) {  // (from inside it, its middle can be behind the eye)
        float3 at = mid + float3(gi % 3 - 1, gi / 3 - 1, 0) * radius * 0.7;
        float2 px = ToPixel(at);
        float2 d = (o.pos.xy - px) / spread;
        float w = exp(-dot(d, d) * 1.2);
        float3 c = SmokeSpot(px, spread * 0.4, 8);
        w *= 0.5 + dot(c, float3(0.3, 0.59, 0.11));
        local += c * w;
        lk += w;
    }
    if (lk > 0) lit = lerp(lit, local / lk * 0.9 + 0.02, 0.4 * saturate(mid.z - 1));
    // as many steps as its whole width takes for the part of it this ray crosses, so a ray grazing it or stopped by a
    // wall in it takes fewer
    float across = (t1 - t0) * sqrt(a);
    steps = clamp(int(ceil(across / (2 * radius) * steps)), 3, steps);
    float dt = (t1 - t0) / steps, metres = dt * sqrt(a);
    float t = t0 + dt * frac(52.9829189 * frac(dot(o.pos.xy, float2(0.06711056, 0.00583715))));
    float through = 1;
    float3 sum = 0;
    // spreading over the floor and billowing up to its full height over its first 3 seconds
    float r3 = saturate(secs / 3), rise = 0.3 + 0.7 * r3 * (2 - r3);
    float4 puffs[kSmokePuffs];
    SmokePuffs(seed, puffs);
    [loop] for (int k = 0; k < steps; k++, t += dt) {
        float3 e = (dir * t - mid) / radius;
        float3 l = float3(dot(e, side), dot(e, up), dot(e, ahead));
        float n;
        // thin within some 3 m of the eye, as the game's own puffs are where the camera stands in them: from inside it
        // one sees out about as far as through the game's own
        float rho = SmokeDensity(l, radius, secs, seed, rise, puffs, fine, n) * thick * saturate((t * sqrt(a) - 0.5) * 0.35);
        if (rho <= 0.001) continue;
        // how much of it lies above, toward the light: the tops lit, inside and under it dark (one look up on LOW and
        // MEDIUM, two on HIGH)
        float above = max(SmokeShape(l + float3(0, 0.12, 0), rise, puffs) - 0.35, 0);
        if (fine) above += max(SmokeShape(l + float3(0, 0.3, 0), rise, puffs) - 0.35, 0);
        else above *= 1.6;
        float light = (0.25 + 0.95 * exp(-above * 1.8)) * (0.55 + 0.8 * n);
        light *= clamp(1 + dot(l.xz, tilt) * 2.0, 0.5, 1.7);  // lighter on the side the place is lighter
        float take = 1 - exp(-rho * 4.0 * metres);  // as much of what is behind hidden as by the game's own
        sum += through * take * lit * light;
        through *= 1 - take;
        if (through < 0.02) break;
    }
    float fade = 1 - fog.z * saturate(fog.x * o.info.z + fog.y);
    float cover = (1 - through) * fade;
    if (cover <= 0.002) discard;
    return float4(sum * fade, cover);
}
float4 particles(PartV o) : SV_Target {
    float2 duv_x = ddx(o.uv), duv_y = ddy(o.uv);  // before any discard
    int kind = int(o.info.x + 0.5);
    float t = o.info.y, z = o.info.z;
    float zs = View(o.pos.xy).z;
    if (zs <= 0) zs = 1e6;
    if (kind == 12) return SmokeCloud(o, zs);
    bool snow = kind == 7 || kind == 8;
    if (snow) kind -= 4;
    bool soft = kind == 1 || kind == 2 || kind == 4 || kind == 11;
    // smoke, dust and fire a ball of the quad's radius: the part of its depth through the pixel in front of the
    // scene (a big puff fades into a wall it meets rather than being cut along the wall's edge)
    float h = o.info.w * sqrt(saturate(1 - dot(o.uv, o.uv)));
    float vis = soft ? saturate((zs - (z - h)) / max(2 * h, max(o.info.w * 0.2, 0.05))) : (z < zs + 0.03 ? 1 : 0);
    // a ring lies on the water: each pixel at its own depth, a little under the water's own still shows
    if (kind == 6) vis = o.pos.w < zs + 0.05 + 0.01 * o.pos.w ? 1 : 0;
    // a rifle's own muzzle and hands do not hide its flash, and fog takes only half of it
    if (kind == 13) vis = z < zs + 1.5 ? 1 : 0;
    vis *= 1 - (kind == 13 ? 0.5 : 1) * fog.z * saturate(fog.x * z + fog.y);
    // water thrown up gone by the time it is at the eye: a drop or a puff over it is a sheet over the screen
    if (kind == 5 || kind >= 9) vis *= saturate((o.pos.w - 0.5) / 1.5);
    // and fire, added, as it reaches the eye: a blast a car or two off had its puffs whiten the screen
    if (kind == 2) vis *= saturate((o.pos.w - 0.8) / 2.0);
    if (vis <= 0) discard;
    float3 light = more[0].rgb;
    if (snow) {  // as lit as the snow it came off, a little brighter and whiter (loose, catching the
        // light; most so in the sun) so it shows against it, but never a light of its own: dim where the snow is
        float3 s = SnowLight(o.col.rgb, o.base.xy);
        float l = dot(s, float3(0.3, 0.5, 0.2));
        // in shade halfway to the old 2.1x (1.65x where the snow is dark, as before from 0.6 up): still the
        // snow's own light, never a lamp, but seen
        light = lerp(s, l.xxx, 0.2) * (1.2 + 0.3 * saturate(l) + 0.45 * saturate(1 - l / 0.6));
        o.col.rgb = (0.9 + 0.2 * o.col.w) / (kind == 3 ? 0.6 : 0.85);  // past the chips' and dust's own shading
    }
    float2 uv = o.uv;
    float r = length(uv);
    if (kind == 0) {
        float a = saturate(1 - uv.x * uv.x) * saturate((1 - abs(uv.y)) * 3) * (0.3 + 0.7 * (uv.y * 0.5 + 0.5));
        float3 c = lerp(float3(1, 0.85, 0.55), float3(1, 0.38, 0.06), saturate(t * 1.4)) * (1 - t * t);
        return float4(c * a * vis * 1.8, 0);
    }
    float seed = o.col.w * 37;
    if (kind == 5) {
        // a drop drawn out along its way, round at its ends, denser down its middle
        float a = pow(saturate(1 - uv.x * uv.x - 0.6 * uv.y * uv.y), 1.2);
        a *= saturate((1 - t) * 4) * 0.8 * vis;
        float3 c = Foam(o.base.xy, 14) * (0.8 + 0.3 * saturate(-uv.x * 0.5 + 0.5));
        return float4(c * a, a);
    }
    if (kind == 6) {
        // a wave running out over the water: a crest and the trough inside it, which tilt the surface and so bend
        // what is seen through it and what it mirrors; the slope lightens the face turned to the eye a little and
        // darkens the other
        float env = (1 - t) * (1 - t);
        float at = 0.12 + 0.88 * sqrt(t), w = 0.03 + 0.05 * t, d = (r - at) / w, e = d + 1.8;
        float g1 = exp(-d * d), g2 = exp(-e * e);
        float slope = (-2 * d * g1 + 0.6 * 2 * e * g2) * env;  // height's change outward, in wave widths
        float2 outward = r > 1e-4 ? uv / r : float2(1, 0);
        float2 grad = float2(dot(outward, duv_x), dot(outward, duv_y));  // the ring's radius, per pixel across and down
        float per = max(length(grad), 1e-6);
        float2 way = grad / per;  // outward on the screen
        float bend = clamp(slope * 0.6 * w / per, -24, 24);  // in pixels: some of a wave's width where it is steepest
        float3 under = SceneAt(o.pos.xy - way * bend);
        float face = clamp(slope * -way.y * 0.12, -0.3, 0.3);
        float3 c = under * (1 + face) + Foam(o.pos.xy, 6) * pow(g1, 6) * env * 0.12;
        float a = saturate(abs(slope) * 0.8 + g1 * env) * vis;
        if (a < 0.003) discard;
        return float4(c * a, a);
    }
    if (kind == 9 || kind == 10) {
        // water thrown up: a sheet with ragged edges, whole low down, the top breaking into blobs and drops as it
        // goes up and falls back; the crown a ring of thin walls flaring out with spikes along its rim
        float y = uv.y * 0.5 + 0.5, x = uv.x;
        float rise = smoothstep(0, 0.28, t), fall = smoothstep(0.4, 1, t);
        float n1 = WaterNoise(float2(x * 3.5 + seed, y * 4 - t * 2)), n2 = WaterNoise(float2(x * 9 - seed, y * 11 + t * 3));
        float n3 = WaterNoise(float2(x * 14 + seed * 2, y * 18 - t * 5));
        float a, shade;
        if (kind == 9) {
            float top = max(rise * (1 - 0.6 * fall), 0.05), yy = y / top;
            float hw = lerp(0.6, 0.2, saturate(yy)) * (1 + 0.5 * t) * (0.75 + 0.5 * n1);
            float body = 1 - smoothstep(hw * 0.55, hw, abs(x));
            float cap = 1 - smoothstep(0.8, 1.05, yy + (n2 - 0.5) * 0.35);
            float breaking = saturate(smoothstep(0.3, 1, yy) * (0.4 + 0.8 * t) + fall * 0.5);
            float whole = saturate((n3 - breaking * 0.85) * 5 + 0.5);
            a = body * cap * whole * (1 - fall * fall) * smoothstep(0, 0.05, y);
            shade = 0.75 + 0.35 * saturate(yy) - 0.15 * abs(x) / max(hw, 0.05);
        } else {
            float grow = 0.55 + 0.45 * sqrt(t), wall = (0.4 + 0.55 * y) * grow;
            float d = (abs(x) - wall) / (0.09 + 0.05 * y);
            float rim = rise * (1 - 0.7 * fall) * (0.65 + 0.5 * n1 + 0.25 * step(0.7, n2));
            float walls = exp(-d * d) + 0.3 * (abs(x) < wall ? 1 : 0);
            float holes = saturate((n3 - 0.25 - 0.5 * t) * 4 + 0.5);
            a = saturate(walls) * (1 - smoothstep(rim * 0.8, rim, y)) * holes * smoothstep(0, 0.05, y) * (1 - fall);
            shade = 0.8 + 0.3 * y;
        }
        a *= 0.82 * vis;
        if (a < 0.003) discard;
        float3 c = Foam(o.base.xy, 10 + o.info.w / o.base.z) * shade * (0.85 + 0.3 * n2);
        return float4(c * a, a);
    }
    if (kind == 11) {
        float a = pow(saturate(1 - r), 1.8) * (0.75 + 0.25 * sin(uv.x * 5 + uv.y * 3 + t * 4 + seed));
        a *= saturate(t * 8) * (1 - t) * (1 - t) * 0.4 * vis;
        float3 c = Foam(o.base.xy, 12) * (0.85 + 0.2 * uv.y);
        return float4(c * a, a);
    }
    if (kind == 13) {
        // a white heart, a warm glow and four short rays, turned by chance; near by the gun's own flash is enough
        float turn = o.col.w * 6.2831853;
        float2 q = float2(uv.x * cos(turn) - uv.y * sin(turn), uv.x * sin(turn) + uv.y * cos(turn));
        float edge = saturate(1 - r), rays = edge * edge * (saturate(1 - 14 * abs(q.x)) + saturate(1 - 14 * abs(q.y)));
        float heart = pow(saturate(1 - r * 2.6), 1.5), glow = edge * edge * edge;
        float3 c = float3(1, 0.95, 0.85) * heart * 1.6 + float3(1, 0.68, 0.32) * (glow * 0.7 + rays * 0.8);
        return float4(c * vis * (1 - t * t) * smoothstep(12, 30, z) * 1.3, 0);
    }
    if (kind == 2) {
        float a = pow(saturate(1 - r), 1.5);
        a *= 0.7 + 0.3 * sin(uv.x * 6 + t * 9 + o.col.w * 20) * sin(uv.y * 5 - t * 7);
        float3 c = t < 0.25 ? lerp(float3(1, 0.85, 0.5), float3(1, 0.45, 0.1), t / 0.25)
                            : lerp(float3(1, 0.45, 0.1), float3(0.3, 0.06, 0.01), saturate((t - 0.25) / 0.6));
        a *= saturate((1 - t) * 3);
        return float4(c * a * vis, 0);
    }
    if (kind == 3 && snow) {
        // snow, each its own: a soft round grain, a clump of two or three, or a small glint catching the light
        float w = o.col.w, a, bright = 1;
        if (w < 0.5) {
            a = smoothstep(1, 0.35, r);
        } else if (w < 0.82) {
            float k = w * 40;
            float2 p1 = float2(cos(k), sin(k)) * 0.4, p2 = float2(cos(k + 2.3), sin(k + 2.3)) * 0.38;
            float2 p3 = float2(cos(k + 4.1), sin(k + 4.1)) * 0.3;
            a = max(smoothstep(0.62, 0.2, length(uv - p1)), smoothstep(0.55, 0.18, length(uv - p2)));
            if (w > 0.66) a = max(a, smoothstep(0.45, 0.12, length(uv - p3)));
        } else {
            a = pow(saturate(1 - r), 2.5) + 0.6 * saturate(1 - abs(uv.x) * 6) * saturate(1 - abs(uv.y)) * saturate(1 - t * 2);
            bright = 1.2;  // a glint: catches a little more of the light, never a lamp of its own
        }
        a = saturate(a) * saturate((1 - t) * 6) * vis;
        float3 c = min(o.col.rgb * 0.6 * light * (0.9 + 0.15 * uv.y) * bright, 1.0);
        return float4(c * a, a);
    }
    if (kind == 3) {
        float edge = 0.75 + 0.2 * sin(atan2(uv.y, uv.x) * 3 + o.col.w * 6.28);
        if (max(abs(uv.x), abs(uv.y)) > edge) discard;
        float a = saturate((1 - t) * 6) * vis;
        float3 c = o.col.rgb * light * (0.6 + 0.25 * uv.y);
        return float4(c * a, a);
    }
    // smoke and dust: soft puffs lit by the light's colour, a little brighter on top
    float a = pow(saturate(1 - r), 1.6) * (0.8 + 0.2 * sin(uv.x * 5 + uv.y * 3 + t * 4 + o.col.w * 9));
    float op = kind == 1 ? saturate(t * 6) * (1 - t) * (1 - t) * 0.4 : saturate(t * 10) * (1 - t) * (1 - t) * 0.65;
    a *= op * vis;
    float3 c = o.col.rgb * light * (0.85 + 0.25 * uv.y);
    return float4(c * a, a);
}
float ScorchNoise(float2 p) {
    float2 i = floor(p), f = frac(p);
    f = f * f * (3 - 2 * f);
    float a = frac(sin(dot(i, float2(127.1, 311.7))) * 43758.5453), b = frac(sin(dot(i + float2(1, 0), float2(127.1, 311.7))) * 43758.5453);
    float c = frac(sin(dot(i + float2(0, 1), float2(127.1, 311.7))) * 43758.5453), d = frac(sin(dot(i + 1, float2(127.1, 311.7))) * 43758.5453);
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}
float4 scorch(float4 pos : SV_Position) : SV_Target {
    float3 c = View(pos.xy);
    if (c.z <= 0) return 1;
    float3 up = normalize(more[0].xyz);
    float3 n = Normal(pos.xy, c);
    float dark = 0;
    uint count = min(uint(fog.w), 7u);  // more[] ends at 18: 3 + 7 * 2 rows
    for (uint i = 0; i < count; i++) {
        float4 m = more[3 + i * 2], k = more[4 + i * 2];
        float3 nm = normalize(more[1].xyz * k.z + up * sqrt(saturate(1 - k.z * k.z - k.w * k.w)) + more[2].xyz * k.w);
        float3 d = c - m.xyz;
        float h = abs(dot(d, nm));
        float lie = (1 - smoothstep(0.08 + 0.1 * m.w, 0.2 + 0.25 * m.w, h)) * smoothstep(0.45, 0.75, abs(dot(n, nm)));
        if (lie <= 0) continue;
        float3 ex = normalize(more[1].xyz - nm * dot(more[1].xyz, nm)), ez = cross(ex, nm);
        float2 w = float2(dot(d, ex), dot(d, ez)) / m.w;  // on the floor, in radii
        float r = length(w);
        if (r > 1.3) continue;
        // a ragged blot: lobes round it and grain, darkest in the middle, with a sooty spray past its edge
        float ang = atan2(w.y, w.x);
        float edge = 0.75 + 0.12 * sin(ang * 5 + k.y * 40) + 0.08 * sin(ang * 11 + k.y * 17);
        float g = ScorchNoise(w * 6 + k.y * 91) * 0.6 + ScorchNoise(w * 17 + k.y * 13) * 0.4;
        float blot = 1 - smoothstep(edge * 0.45, edge, r + (g - 0.5) * 0.35);
        float spray = (1 - smoothstep(edge, 1.3, r)) * step(0.62, g) * 0.35;
        dark = max(dark, (blot * (0.75 + 0.25 * g) + spray) * k.x * lie);
    }
    dark *= 1 - fog.z * saturate(fog.x * c.z + fog.y);
    return float4(lerp(1.0.xxx, float3(0.16, 0.14, 0.13), saturate(dark)), 1);
}
)";

}  // namespace gpu

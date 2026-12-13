#pragma once

// The surface pass, after kAoHlsl: waves, reflections, snow and bumps on what the stencil marks (surfaces.h). The
// water's waves and shading, the snow's sparkle, prints and flakes come from 007 Nightfire Remastered (MIT,
// third_party/nightfire_remastered).
// more[0..2]: the view to the world, rows; [3]: seconds, then water, reflections and bumps on or off; [4]: none
// without snow, else 1 and how far off the flakes start, then flakes, wetness, prints; [5]: how far the flakes have come (metres), their brightness; [6] on: kSurfaceLights
// lights, two each (place in the view and reach, colour). prints: the footprints as occlusion.h has them
namespace gpu {

inline constexpr const char* kSurfaceHlsl = R"(
static const int kWater = 1, kIce = 2, kPolished = 3, kSnow = 4, kGround = 5, kStone = 6, kMetal = 7;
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

// the scene where a ray from c along r meets it, and how surely: 0 missed, 1 met
float March(float3 c, float3 r, float2 px, int steps, out float3 hit) {
    hit = 0;
    float len = max(c.z, 1.5) * 1.6 / steps, t = len * 0.9;
    for (int i = 0; i < steps; i++) {
        float3 at = c + r * t;
        if (at.z < c.z * 0.02) return 0;
        float2 q = ToPixel(at);
        if (Outside(q)) return 0;
        float over = at.z - View(q).z;
        if (over > 0.01 * t && over < at.z * 0.05 + len) {
            float a = t - len, b = t;
            for (int k = 0; k < 5; k++) {
                float mid = (a + b) * 0.5;
                float3 m = c + r * mid;
                if (m.z - View(ToPixel(m)).z > 0) b = mid;
                else a = mid;
            }
            q = ToPixel(c + r * b);
            float there = View(q).z;
            // the gun and hands are not in the room
            if (there < 0.7) return 0;
            // the edge of something the ray goes on behind
            if ((c + r * b).z - there > 0.02 * there) {
                t += len;
                len *= 1.07;
                continue;
            }
            float2 edge = min(ToUv(q), 1 - ToUv(q));
            hit = SceneAt(q);
            return saturate(min(edge.x, edge.y) * 10) * (1 - 0.6 * float(i) / steps);
        }
        t += len;
        len *= 1.07;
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

// waves, the ground under it bent and darkened with depth, the room's reflection, the lamps' glints and foam
float3 Water(float2 px, float3 c, float3 col, float3 up) {
    static const float kTurn = 0.0104719755;  // a whole cycle over the clock's 600 seconds
    static const float2 kWay[8] = {float2(0.96, 0.28), float2(-0.37, 0.93), float2(0.71, -0.71), float2(-0.98, -0.2),
                                   float2(0.24, -0.97), float2(0.53, 0.85), float2(-0.8, 0.6), float2(0.9, -0.44)};
    static const float kOften[8] = {1.6, 2.7, 4.1, 6.3, 8.9, 11.7, 15.3, 19.9};
    static const float kHigh[8] = {0.05, 0.032, 0.02, 0.012, 0.007, 0.0045, 0.003, 0.002};
    static const float kFast[8] = {90, 130, 170, 230, 290, 350, 410, 470};
    float2 q = World(c).xz;
    float3 v = normalize(c);
    float facing = saturate(dot(-v, up)), time = more[3].x;
    float2 slope = 0;
    for (int k = 0; k < 8; k++) {
        slope += kWay[k] * kOften[k] * kHigh[k] * cos(dot(q, kWay[k]) * kOften[k] + time * kTurn * kFast[k] + k * 1.7);
    }
    slope *= lerp(0.45, 1, facing) / (1 + c.z * 0.02);
    float3 n = normalize(up - ToView(float3(1, 0, 0)) * slope.x - ToView(float3(0, 0, 1)) * slope.y);

    float depth = max(dot(c - ViewOf(px, under.Load(int3(Within(px), 0)).a), up), 0);
    float2 bent = px + slope * min(depth, 2) * 0.06 / max(c.z, 1) * vp.w * float2(1, -1);
    float4 below = under.Load(int3(Within(bent), 0));
    if (KindAt(Within(bent)) != kWater || ViewOf(bent, below.a).z < c.z) below = under.Load(int3(Within(px), 0));
    float path = min(depth / max(facing, 0.2), 12);
    float2 mid = vp.xy + vp.zw * 0.5;
    float3 room = (SceneAt(mid - vp.zw * float2(0, 0.3)) + SceneAt(mid - vp.zw * float2(0.25, 0.15)) +
                   SceneAt(mid + vp.zw * float2(0.25, -0.15))) * 0.23 + col * 0.3;
    float around = Luma(room);
    // half its own colour, half that of the light it lies in
    float3 tint = lerp(float3(0.035, 0.15, 0.17), room / max(around, 0.01) * 0.13, 0.5);
    float3 deep = tint * (0.1 + around * 2.2);
    float3 through = exp(-float3(0.45, 0.16, 0.12) * path);
    float3 body = below.rgb * through * float3(0.85, 1, 1) + deep * (1 - through);
    body = lerp(body, max(col, body), 0.45);

    float3 r = reflect(v, n), hit;
    float met = March(c, r, px, 40, hit);
    float3 sky = (SceneAt(vp.xy + vp.zw * float2(0.5, 0.08)) + SceneAt(vp.xy + vp.zw * float2(0.2, 0.15)) +
                  SceneAt(vp.xy + vp.zw * float2(0.8, 0.15))) * 0.2 + deep * 0.5;
    float fresnel = saturate(0.1 + 0.9 * pow(1 - saturate(dot(-v, n)), 3));
    float3 sum = lerp(body, lerp(sky, hit, met), fresnel * lerp(0.7, 1, met));
    sum += Glints(c, n, up) * (0.4 + 0.6 * fresnel);
    sum /= 1 + max(Luma(sum) - 0.85, 0);

    float wide = 0.4 * vp.w * 0.5 / (proj.y * c.z), nearest = 1, turn = Dither(px) * 0.785;
    for (int i = 0; i < 8; i++) {
        float2 way = float2(cos(i * 0.785398 + turn), sin(i * 0.785398 + turn) * max(facing, 0.3)) * wide;
        for (int j = 1; j <= 5; j++) {
            if (j / 5.0 < nearest && Edge(px + way * (j / 5.0), c) > 0) nearest = j / 5.0 - 0.1;
        }
    }
    float band = 1 - smoothstep(0, 1, nearest);
    float2 drift = float2(sin(time * kTurn * 5), cos(time * kTurn * 4)) * 3;
    float broken = Noise(q * 4 + drift * 0.7) * 0.6 + Noise(q * 9.1 - drift) * 0.4;
    float foam = smoothstep(0.25, 0.65, band * 0.9 + (broken - 0.5) * 0.55) * band;
    return lerp(sum, float3(0.72, 0.8, 0.8) * (0.05 + around * 1.4), foam * 0.55);
}

// the surface's slope changed by its own picture, darker parts lower, and a fine grain up close
float3 Bumped(float2 px, float3 c, float3 n, int kind, float3 col) {
    float3 x = View(px + float2(1, 0)) - View(px - float2(1, 0));
    float3 y = View(px + float2(0, 1)) - View(px - float2(0, 1));
    float most = 0.04 * c.z;
    if (abs(x.z) > most * 4 || abs(y.z) > most * 4) return n;
    static const float kRise[8] = {0, 0, 0.0006, 0.0008, 0.002, 0.004, 0.005, 0.0025};
    float2 rise = float2(log(Luma(SceneAt(px + float2(1, 0))) + 0.03) - log(Luma(SceneAt(px - float2(1, 0))) + 0.03),
                         log(Luma(SceneAt(px + float2(0, 1))) + 0.03) - log(Luma(SceneAt(px - float2(0, 1))) + 0.03));
    rise = clamp(rise, -0.5, 0.5) * kRise[kind];
    if (kind >= kSnow && kind != kMetal && c.z < 6) {
        float3 w = World(c), wn = abs(float3(dot(more[0].xyz, n), dot(more[1].xyz, n), dot(more[2].xyz, n)));
        float3 wx = World(c + x) - w, wy = World(c + y) - w;
        int skip = wn.y > 0.6 ? 1 : wn.x > wn.z ? 0 : 2;
        float2 at = skip == 1 ? w.xz : skip == 0 ? w.yz : w.xy;
        float2 ax = skip == 1 ? wx.xz : skip == 0 ? wx.yz : wx.xy, ay = skip == 1 ? wy.xz : skip == 0 ? wy.yz : wy.xy;
        float here = Noise(at * 90) + Noise(at * 37) * 1.5;
        rise += (float2(Noise((at + ax) * 90) + Noise((at + ax) * 37) * 1.5,
                        Noise((at + ay) * 90) + Noise((at + ay) * 37) * 1.5) - here) * 0.0016 * saturate(2 - c.z / 3);
    }
    float3 a = cross(y, n), b = cross(n, x);
    float size = dot(x, a);
    if (abs(size) < 1e-12) return n;
    float3 tilt = (a * rise.x + b * rise.y) / size;
    tilt *= min(1, 1.2 / max(length(tilt), 1e-4));
    return normalize(n - tilt);
}

float3 Lit(float3 c, float3 flat_n, float3 n, int kind, float3 col) {
    static const float kShine[8] = {0, 0, 60, 70, 12, 10, 18, 45}, kGloss[8] = {0, 0, 0.5, 0.45, 0.12, 0.1, 0.22, 0.6};
    float3 l = ToView(kSun), v = normalize(-c);
    float was = 0.6 * saturate(dot(flat_n, l)) + 0.4 * saturate(dot(flat_n, v)) + 0.15;
    float now = 0.6 * saturate(dot(n, l)) + 0.4 * saturate(dot(n, v)) + 0.15;
    float shine = pow(saturate(dot(n, normalize(l + v))), kShine[kind]) + 0.5 * pow(saturate(dot(n, v)), kShine[kind] * 2);
    float flat_shine = 0.5 * pow(saturate(dot(flat_n, v)), kShine[kind] * 2);
    return col * clamp(now / was, 0.45, 1.8) + col * max(shine - flat_shine * 0.6, 0) * kGloss[kind];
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
float Flakes(float3 c) {
    static const float kSide[2] = {1.05, 2.6}, kFrom[2] = {0.4, 7}, kTo[2] = {7, 20};
    float3 eye = float3(more[0].w, more[1].w, more[2].w);
    float far = length(c), clear = 1;
    float3 way = World(c / far) - eye;
    way += (abs(way) < 1e-5) * 2e-5;
    float pixel = 2 * proj.y / vp.w;
    for (int layer = 0; layer < 2; layer++) {
        float side = kSide[layer], start = max(kFrom[layer], more[4].x - 1), end = min(far, kTo[layer]);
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
                    clear *= 1 - a * saturate((along - 0.4) * 2);
                }
            }
            if (next.x < next.y && next.x < next.z) { t = next.x; next.x += across.x; cell.x += go.x; }
            else if (next.y < next.z) { t = next.y; next.y += across.y; cell.y += go.y; }
            else { t = next.z; next.z += across.z; cell.z += go.z; }
        }
    }
    return 1 - clear;
}

// the scene as it is, its depth in alpha: what the water about to be drawn lies over
float4 beneath(float4 pos : SV_Position) : SV_Target {
    return float4(scene.Load(int3(pos.xy, 0)).rgb, Raw(int2(pos.xy)));
}

float3 Reflected(float2 px, float3 c, float3 n, float3 up, int kind, float wet, float3 col) {
    static const float kMirror[8] = {0, 0, 0.6, 0.8, 0, 0.5, 0.5, 0.45};
    if (dot(n, up) < 0.75 && kind != kMetal) return col;
    float share = kMirror[kind] * (kind == kGround || kind == kStone ? wet : 1);
    if (share < 0.01) return col;
    float3 v = normalize(c), hit;
    float met = March(c, reflect(v, n), px, 32, hit);
    float fresnel = 0.35 + 0.65 * pow(1 - saturate(dot(-v, n)), 3);
    return lerp(col, hit, saturate(share * fresnel * met));
}

float4 surface(float4 pos : SV_Position) : SV_Target {
    float4 was = scene.Load(int3(pos.xy, 0));
    int kind = KindAt(int2(pos.xy));
    float3 c = View(pos.xy), up = more[1].xyz, col = was.rgb;
    bool near_view = c.z < 0.75;
    bool late = fog.w > 0;  // only the water drawn since
    if (kind == kWater && more[3].y > 0) {
        // a fall, or water's light on a wall, stays the game's
        if (dot(Normal(pos.xy, c), up) > 0.9) col = Water(pos.xy, c, col, up);
    } else if (!late && kind > kWater && !near_view && !Character(pos.xy)) {
        float3 n = Normal(pos.xy, c), bump = n, w = World(c);
        float close = saturate((c.z - 0.75) * 3) * saturate(1.6 - c.z / 12);
        if (more[3].w > 0 && close > 0) {
            bump = Bumped(pos.xy, c, n, kind, col);
            col = lerp(col, Lit(c, n, bump, kind, col), close);
        }
        float wet = more[4].z * smoothstep(0.4, 0.65, Noise(w.xz * 0.7) * 0.7 + Noise(w.xz * 2.3) * 0.3);
        if (more[3].z > 0) col = Reflected(pos.xy, c, normalize(lerp(n, bump, 0.4)), up, kind, wet, col);
        if (more[4].x > 0 && kind == kSnow && dot(n, up) > 0.6) {
            float across = 2 * proj.y * c.z / vp.w;  // a pixel's width there, longer on ground seen from the side
            float2 print = Prints(w, across / sqrt(max(dot(n, normalize(-c)), 0.02)));
            col = lerp(col, col * float3(0.62, 0.69, 0.84), print.x * 0.85) + print.y * 0.12 * col;
            float3 eye = float3(more[0].w, more[1].w, more[2].w);
            col += Sparkle(w, normalize(eye - w), c.z, length(c)) * (1 + 4 * Luma(was.rgb)) * Luma(was.rgb) * float3(0.9, 0.95, 1);
        }
    }
    float fogged = fog.z * saturate(fog.x * c.z + fog.y);
    col = lerp(col, was.rgb, fogged);
    if (more[4].y > 0 && !near_view && !late) {
        float a = Flakes(c);
        col = lerp(col, max(more[5].www * float3(0.95, 0.98, 1), col * 1.05), a);
    }
    if (all(col == was.rgb)) discard;
    return float4(col, was.a);
}
)";

}  // namespace gpu

#pragma once

// The ice of the driving missions mirrors the scene, after kAoHlsl, kSurfaceHlsl and kHazeHlsl. more[0..2]: the view to
// the world, rows. The scene's alpha holds how much the ice mirrors and its normal map (paint.cpp). Nothing here is random
// or changes with time, so the picture stands still: the ice is one level mirror, its unevenness is fixed to
// the ground, and where the screen does not show what it would mirror, the mirroring fades.
namespace gpu {

inline constexpr const char* kIceHlsl = R"(
static const float kFarOff = 20000;
// The normal map is a fine detail: the mirror stays one clear, level picture, as on the floors on foot, and the frost
// only stirs it a little and shades it.
static const float kBumps = 0.008;  // the slope of the steepest
static const float kShade = 0.35;  // how much the frost lightens and darkens what is mirrored
float Depth(float2 px) {
    float z = View(px).z;
    return z <= 0 ? kFarOff : min(z, kFarOff);  // the sky
}

// the ice's unevenness at a place on the ground, as a slope; ground: what a pixel covers there, along the view
float2 Uneven(float2 at, float ground) {
    static const float kWide[2] = {5, 1.7}, kSteep[2] = {0.004, 0.002};
    float2 slope = 0;
    for (int i = 0; i < 2; i++) {
        float there = saturate(1.5 - 4 * ground / kWide[i]);
        if (there <= 0) continue;
        float2 q = at / kWide[i] + i * 19.7;
        slope += (float2(Noise(q), Noise(q + 47.3)) * 2 - 1) * kSteep[i] * there;
    }
    return slope;
}

// 1 well inside the view, 0 at its top and sides
float Inside(float2 px) {
    float2 uv = ToUv(px);
    return smoothstep(0, 0.22, uv.y) * smoothstep(0, 0.06, min(uv.x, 1 - uv.x));
}

// how deep what the screen shows at px is, if a ray z deep there is behind it, else 0; the ice itself is under every ray
float Before(float2 px, float z, float3 c, float3 up) {
    float3 at = View(px);
    return at.z > 0 && z > at.z && dot(at - c, up) > 0.12 + 0.004 * at.z ? at.z : 0;
}

// where the screen shows what a ray from c along r meets, its steps shifted by part of one; .z: 1 there, 0 nowhere
float3 Meets(float3 c, float3 r, float3 up, float shift) {
    static const int kSteps = 24;
    // on the screen the ray is a straight line, along which 1 / z changes evenly
    float far = r.z < 0 ? min(kFarOff, c.z * 0.7 / -r.z) : kFarOff;
    float3 end = c + r * far;
    float2 from = ToPixel(c), way = ToPixel(end) - from;
    float near_w = 1 / c.z, far_w = 1 / end.z;
    // up to the view's edge
    float2 room = (way > 0 ? vp.xy + vp.zw - 1 - from : vp.xy - from) / (abs(way) < 1e-3 ? 1e-3 : way);
    float last = saturate(min(abs(way.x) < 1e-3 ? 1 : room.x, abs(way.y) < 1e-3 ? 1 : room.y));
    float before = 0;
    for (int i = 1; i <= kSteps; i++) {
        float t = last * min(i - shift, kSteps) / kSteps;
        float2 q = from + way * t;
        float z = 1 / lerp(near_w, far_w, t);
        if (Before(q, z, c, up) > 0) {
            float a = before, b = t;
            for (int k = 0; k < 5; k++) {
                float mid = (a + b) * 0.5;
                float2 m = from + way * mid;
                if (Before(m, 1 / lerp(near_w, far_w, mid), c, up) > 0) b = mid;
                else a = mid;
            }
            q = from + way * b;
            z = 1 / lerp(near_w, far_w, b);
            float there = Before(q, z, c, up);
            // else it is the edge of something the ray goes on behind
            if (z - there < 0.4 + 0.35 * there) return float3(q, 1);
        }
        before = t;
    }
    if (last < 1) return float3(from + way * last, 0);
    // the sky, or what stands before the place the ray goes to: then the nearest clear view beside it
    float behind = min(end.z, 400) * 0.25;
    float2 there = from + way;
    if (Depth(there) > behind) return float3(there, 1);
    for (int s = 1; s <= 12; s++) {
        float off = s * 0.02 * vp.z, hidden = off - 0.02 * vp.z;
        bool left = Depth(there - float2(off, 0)) > behind;
        if (!left && Depth(there + float2(off, 0)) <= behind) continue;
        // up to its very edge, so that the picture goes on evenly there
        float side = left ? -1 : 1;
        for (int k = 0; k < 5; k++) {
            float mid = (hidden + off) * 0.5;
            if (Depth(there + float2(side * mid, 0)) > behind) off = mid;
            else hidden = mid;
        }
        return float3(there + float2(side * (off + 0.006 * vp.z), 0), 1);
    }
    return float3(there, 0);
}

// how the ice's normal map leans across and away at the two by two pixels from px on
float2 Bump(int2 px) {
    int2 a = px + int2(1, 0), b = px + int2(0, 1);
    float2 lean = float2(KindAt(a) == kIce ? scene.Load(int3(a, 0)).a : 0.5, KindAt(b) == kIce ? scene.Load(int3(b, 0)).a : 0.5);
    return (lean - 0.5) * 2 * kBumps;
}

// What the ice mirrors, at half the size: pos is in pixels two wide. The colour times how much it is seen; .a: how
// much, or -1 where there is no ice. Ice is a little rough: each block of two by two sends four rays, always the same ones.
float4 ice_found(float4 pos : SV_Position) : SV_Target {
    static const float2 kSpread[4] = {float2(-0.4, -0.9), float2(0.6, -0.3), float2(-0.6, 0.3), float2(0.4, 0.9)};
    int2 at = int2(pos.xy);
    float2 px = at * 2 + 0.5;
    if (KindAt(int2(px)) != kIce) return float4(0, 0, 0, -1);
    float3 up = more[1].xyz, c = View(px), v = normalize(c);
    float facing = max(dot(-v, up), 0.01);
    int which = (at.x & 1) + 2 * (at.y & 1);
    float2 slope = Uneven(World(c).xz, c.z * 2 * proj.y / vp.w / facing);
    float3 side = normalize(cross(up, v)), ahead = cross(side, up);
    // far off, where one looks along the ice, it must not lean past the look itself
    float2 bump = Bump(at * 2), most = facing * float2(0.8, 0.3);
    bump /= 1 + abs(bump) / most;
    float3 n = normalize(up - ToView(float3(slope.x, 0, slope.y)) + side * bump.x - ahead * bump.y +
                         (side * kSpread[which].x + ahead * kSpread[which].y) * 0.005);
    float3 r = reflect(v, n);
    r = normalize(r + up * max(0.002 - dot(r, up), 0));
    float3 met = Meets(c, r, up, which * 0.25);
    float much = met.z * Inside(met.xy);
    if (much <= 0) return 0;
    float2 off = float2(0.35, 1) * max(vp.w * 0.005 * saturate(distance(met.xy, px) / (0.3 * vp.w)), 0.5);
    float3 seen = SceneBetween(met.xy) * 0.4 + (SceneBetween(met.xy - off) + SceneBetween(met.xy + off)) * 0.3;
    return float4(seen, 1) * much;
}

// how much the ice mirrors at px; every other pixel holds it
float Share(int2 px) {
    if (((px.x ^ px.y) & 1) == 0) return scene.Load(int3(px, 0)).a;
    static const int2 kBeside[4] = {int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)};
    float sum = 0, n = 0;
    for (int k = 0; k < 4; k++) {
        int2 q = Within(px + kBeside[k]);
        if (KindAt(q) != kIce || ((q.x ^ q.y) & 1)) continue;
        sum += scene.Load(int3(q, 0)).a;
        n++;
    }
    return n > 0 ? sum / n : 0;
}

// the frost at px as light on its slopes: 1 level, a little more or less where it leans to or from the view
float Shade(int2 px) {
    int2 block = px & ~1;
    float2 lean = 0;
    for (int k = 0; k < 2; k++) {
        int2 q = Within(block + (k ? int2(0, 1) : int2(1, 0)));
        float l = KindAt(q) == kIce ? scene.Load(int3(q, 0)).a : 0.5;
        if (k) lean.y = l; else lean.x = l;
    }
    float2 d = lean - 0.5;
    return 1 + clamp((d.x * 0.4 + d.y) * kShade, -0.12, 0.12);
}

// that laid on the ice, softened
float4 ice(float4 pos : SV_Position) : SV_Target {
    if (KindAt(int2(pos.xy)) != kIce) discard;
    float4 was = scene.Load(int3(pos.xy, 0));
    float3 col = was.rgb, up = more[1].xyz, c = View(pos.xy);
    float share = Share(int2(pos.xy)) * smoothstep(0.86, 0.97, abs(dot(Normal(pos.xy, c), up)));
    if (share <= 0.004) return float4(col, 1);
    float2 at = (pos.xy - 0.5) / 2;
    int2 first = int2(floor(at)), low = int2(vp.xy) / 2, high = int2(vp.xy + vp.zw - 1) / 2;
    float4 seen = 0;
    float all = 0;
    for (int y = -3; y <= 4; y++) {
        for (int x = -2; x <= 3; x++) {
            int2 q = first + int2(x, y);
            float4 one = under.Load(int3(clamp(q, low, high), 0));
            if (one.a < 0) continue;
            float2 d = (q - at) / float2(3, 4);
            float part = saturate(1 - dot(d, d));
            part *= part;
            seen += one * part;
            all += part;
        }
    }
    if (seen.a > 0.001) {
        float fresnel = 0.08 + 0.66 * pow(1 - max(dot(-normalize(c), up), 0.01), 3.5);
        col = lerp(col, seen.rgb / seen.a * Shade(int2(pos.xy)), share * fresnel * seen.a / all);
        col = lerp(col, was.rgb, fog.z * saturate(fog.x * c.z + fog.y));
    }
    return float4(col, 1);
}
)";

}  // namespace gpu

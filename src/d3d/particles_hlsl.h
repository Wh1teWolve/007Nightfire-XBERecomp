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
// in the view; they stand up from the water, their size a half width), 11 a splash's mist. Sparks and fire are added,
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
float4 particles(PartV o) : SV_Target {
    float2 duv_x = ddx(o.uv), duv_y = ddy(o.uv);  // before any discard
    int kind = int(o.info.x + 0.5);
    float t = o.info.y, z = o.info.z;
    float zs = View(o.pos.xy).z;
    if (zs <= 0) zs = 1e6;
    bool snow = kind == 7 || kind == 8;
    if (snow) kind -= 4;
    bool soft = kind == 1 || kind == 2 || kind == 4 || kind == 11;
    // smoke, dust and fire a ball of the quad's radius: the part of its depth through the pixel in front of the
    // scene (a big puff fades into a wall it meets rather than being cut along the wall's edge)
    float h = o.info.w * sqrt(saturate(1 - dot(o.uv, o.uv)));
    float vis = soft ? saturate((zs - (z - h)) / max(2 * h, max(o.info.w * 0.2, 0.05))) : (z < zs + 0.03 ? 1 : 0);
    // a ring lies on the water: each pixel at its own depth, a little under the water's own still shows
    if (kind == 6) vis = o.pos.w < zs + 0.05 + 0.01 * o.pos.w ? 1 : 0;
    vis *= 1 - fog.z * saturate(fog.x * z + fog.y);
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

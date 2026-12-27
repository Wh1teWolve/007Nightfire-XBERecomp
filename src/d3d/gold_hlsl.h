#pragma once

// A gold gun's shaders, put into the game's by gold.cpp.
namespace gpu::gold {

inline constexpr const char* kGoldOutHlsl = R"(    float3 gold_at : TEXCOORD8;
    float3 gold_n : TEXCOORD9;
    nointerpolation float4 gold_view : TEXCOORD10;
    nointerpolation float2 gold_wide : TEXCOORD11;
    float2 gold_along : TEXCOORD12;  // the gun's length and height
)";

// place and normal in the view (x right, y up, z ahead; the game's normals point into the model): the rows that go to
// clip space, less their lengths, are the view's axes in the model; then the view's middle and half size in the target,
// 0 to 1, and what a place's x and y over its z come to in it
inline constexpr const char* kGoldVertexHlsl = R"(    {
        float3 gl = float3(length(c[96].xyz), length(c[97].xyz), length(c[99].xyz));
        float3x3 to_view = float3x3(c[96].xyz / gl.x, c[97].xyz / gl.y, c[99].xyz / gl.z);
        float4 gp = float4(i.v0.xyz, 1);
        o.gold_at = float3(dot(gp, c[96]) / gl.x, dot(gp, c[97]) / gl.y, dot(gp, c[99]) / gl.z);
        o.gold_n = -mul(to_view, i.v1.xyz);
        o.gold_view = float4(c[59].xy, c[58].xy) / surf.xyxy;
        o.gold_wide = gl.xy / gl.z;
        o.gold_along = i.v0.zy;
    }
)";

inline constexpr const char* kGoldPixelHlsl = R"(float GoldLuma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }
// The scene in the mirror: what lies ahead also stands for what lies behind. Blurred, as from brushed metal.
float3 GoldRoom(float3 r, float4 view, float rough) {
    static const float2 kTap[8] = {float2(-0.35, -0.94), float2(0.92, -0.39), float2(-0.81, 0.46), float2(0.3, 0.75),
                                   float2(-0.62, -0.2), float2(0.45, -0.1), float2(0.1, -0.55), float2(0.02, 0.2)};
    float2 at = r.xy / (abs(r.z) + 0.75) * 0.72;
    float3 sum = 0;
    for (int k = 0; k < 8; k++) {
        float2 p = clamp(at + kTap[k] * rough, -0.97, 0.97);
        sum += tex3.SampleLevel(smp0, view.xy + view.zw * p, 0).rgb;
    }
    return sum / 8;
}
// The texture's light and dark as ridges and grooves: the normal leans with them. at: the place in the view.
float3 GoldRidges(float3 n, float3 at, float2 uv) {
    const float kDeep = 0.9 / 256;  // of the texture's width, from black to white
    float2 uvx = ddx(uv), uvy = ddy(uv);
    float3 atx = ddx(at), aty = ddy(at);
    float deep = kDeep * sqrt((dot(atx, atx) + dot(aty, aty)) / max(dot(uvx, uvx) + dot(uvy, uvy), 1e-12));
    float hx = (tex0.SampleGrad(smp0, uv + uvx, uvx, uvy).g - tex0.SampleGrad(smp0, uv, uvx, uvy).g) * deep;
    float hy = (tex0.SampleGrad(smp0, uv + uvy, uvx, uvy).g - tex0.SampleGrad(smp0, uv, uvx, uvy).g) * deep;
    float3 rx = cross(aty, n), ry = cross(n, atx);
    float det = dot(atx, rx);
    float3 lean = (rx * hx + ry * hy) / (abs(det) > 1e-12 ? det : 1e-12);
    return normalize(n - lean * min(1, 0.9 / max(length(lean), 1e-6)));
}
// own: the texture; lit: the game's light on the gun, half its scale
float3 Gold(VOut i, float3 own, float3 lit) {
    float3 n = normalize(i.gold_n), v = normalize(i.gold_at);
    float2 uv = i.tc0.xy / i.tc0.w;
    n = GoldRidges(n, i.gold_at, uv);
    if (dot(n, v) > 0) n = normalize(n - v * dot(n, v) * 1.02);
    float3 r = reflect(v, n);
    float edge = pow(1 - saturate(dot(-v, n)), 5);
    // a colored room would turn gold green or white: most of the color goes, the light and the dark stay
    float3 light = lerp(GoldLuma(lit), lit, 0.25) * 2;
    float3 room = GoldRoom(r, i.gold_view, 0.035);
    room = lerp(GoldLuma(room), room, 0.3);
    room = room * (0.25 + 2 * room);
    // a soft ceiling light, a dark horizon and a dim floor, so that the shape reads in any room
    float up = smoothstep(-0.05, 0.9, r.y), down = smoothstep(-0.1, -0.9, r.y);
    float lamp = smoothstep(0.3, 0.5, r.y) * smoothstep(0.85, 0.65, r.y) * smoothstep(0.8, 0.3, abs(r.x + 0.15));
    float3 studio = light * (0.1 + 0.35 * up + 0.2 * down + 2.2 * lamp);
    // the texture's dark lines and wear; its own painted gleams count for little
    float worn = smoothstep(0.02, 0.45, GoldLuma(own));
    // and how much lighter or darker it is there than round about: ridges, grips and engraving
    float about = 0;
    for (int k = 0; k < 4; k++) about += GoldLuma(tex0.SampleLevel(smp0, uv + float2(k & 1 ? 0.03 : -0.03, k & 2 ? 0.03 : -0.03), 0).rgb);
    float detail = clamp(GoldLuma(own) / max(about / 4, 0.05), 0.3, 1.7);
    float3 power = (room + studio) * lerp(0.25, 1, worn) * detail * sqrt(detail);
    // bright gold goes to pale yellow, dark gold to brown
    return 1 - exp(-power * lerp(float3(2.6, 1.55, 0.42), 2.2, edge * 0.6));
}
)";

// after kGoldPixelHlsl, kPlastic and kPlastics, where the texture is no metal, and kShare, how much of the mirror shows
inline constexpr const char* kSteelPixelHlsl = R"(// drawn: the game's picture of the gun, which stays; own: the texture; lit: the game's light on it, half its scale
float3 Steel(VOut i, float3 drawn, float3 own, float3 lit) {
    float2 uv = i.tc0.xy / i.tc0.w, in_uv = frac(uv);
    if (uv.x > 6 && uv.x < 10) return drawn;  // plastic of our own guns, told by whole turns in u: make_weapons.py
    float metal = 1;
    for (int p = 0; p < kPlastics; p++) {
        float2 inside = min(in_uv - kPlastic[p].xy, kPlastic[p].zw - in_uv);
        metal *= 1 - smoothstep(-0.004, 0.004, min(inside.x, inside.y));
    }
    // brass, red glass and marks keep their own look
    float most = max(own.r, max(own.g, own.b)), least = min(own.r, min(own.g, own.b));
    metal *= 1 - smoothstep(0.08, 0.2, most - least);
    if (metal <= 0) return drawn;
    float3 n = normalize(i.gold_n), v = normalize(i.gold_at);
    n = normalize(n * 2 + GoldRidges(n, i.gold_at, uv));  // the grain of the textures is coarse: a part of it
    if (dot(n, v) > 0) n = normalize(n - v * dot(n, v) * 1.02);
    float3 r = reflect(v, n);
    float edge = pow(1 - saturate(dot(-v, n)), 5);
    float3 light = lerp(GoldLuma(lit), lit, 0.5) * 2;
    float3 room = GoldRoom(r, i.gold_view, 0.1);
    room = lerp(GoldLuma(room), room, 0.55);
    room *= 0.6 + 1.2 * room;
    float up = smoothstep(-0.05, 0.9, r.y);
    float lamp = smoothstep(0.2, 0.5, r.y) * smoothstep(0.9, 0.65, r.y) * smoothstep(0.9, 0.2, abs(r.x + 0.15));
    float3 studio = light * (0.12 * up + 0.5 * lamp);
    // bare steel shines more than blackened, and edges and ridges more than grooves
    float bare = lerp(0.5, 1, smoothstep(0.05, 0.5, GoldLuma(own)));
    float about = 0;
    for (int k = 0; k < 4; k++) about += GoldLuma(tex0.SampleLevel(smp0, uv + float2(k & 1 ? 0.03 : -0.03, k & 2 ? 0.03 : -0.03), 0).rgb);
    float detail = clamp(GoldLuma(own) / max(about / 4, 0.04), 0.55, 1.3);
    float3 shine = (room + studio) * float3(0.95, 0.98, 1.03) * (lerp(0.42, 0.8, edge) * bare * detail * metal * kShare);
    return 1 - (1 - saturate(drawn)) * (1 - saturate(shine));
}
)";

// after kSteelPixelHlsl and kDetail, a d3d::Detail
inline constexpr const char* kDetailPixelHlsl = R"(// guns on the ground are lit far brighter than in hand: a color holds there
float3 DetailLight(float3 color, float3 lit) {
    return color * min(lerp(GoldLuma(lit), lit, 0.6) * 2, 0.9);
}
// the Glock 17's slanted cuts and the grooves across its back, told by whole turns in u: glock.cpp's Finish
float3 Marks(VOut i, float3 drawn, float3 lit) {
    float2 uv = i.tc0.xy / i.tc0.w;
    if (uv.x < 24) return drawn;
    if (uv.x > 40) {  // a groove: its top edge throws a shadow in it, its lower one catches the light
        float down = (uv.y - 0.014) / 0.07, fine = max(fwidth(down), 0.02);
        float lip = smoothstep(0.76 - fine, 0.76 + fine, down);
        return DetailLight(lerp(float3(0.03, 0.03, 0.034) + 0.05 * saturate(down), float3(0.36, 0.35, 0.35), lip), lit);
    }
    float2 p = (uv - float2(32.4, 0.014)) / float2(0.2, 0.07) * float2(4.05, 1);  // in heights of the cut side
    float slanted = (p.x + p.y * 0.45) * 2.9, at_cut = frac(slanted), soft = fwidth(slanted);
    // each cut falls off dark and comes up to a bright edge; only where the whole of one fits
    float cut = smoothstep(0.1 - soft, 0.1 + soft, at_cut) * (1 - smoothstep(0.55 - soft, 0.55 + soft, at_cut));
    float edge = smoothstep(0.55 - soft, 0.55 + soft, at_cut) * (1 - smoothstep(0.66 - soft, 0.66 + soft, at_cut));
    float inside = step(0.06, p.y) * step(p.y, 0.94) * step(4, slanted);  // plain metal behind them
    return drawn * (1 - 0.8 * cut * inside) + DetailLight(float3(0.3, 0.305, 0.32), lit) * edge * inside;
}
float3 Detail(VOut i, float3 drawn, float3 lit) {
    if (kDetail == 3) return Marks(i, drawn, lit);
    // round the tube behind the sight: the mesh in hand is larger than the others
    float2 band = kDetail == 1 ? float2(0.19, 0.014) : float2(0.131, 0.0096);
    float under = kDetail == 1 ? -0.046 : -0.031;  // the tube ends here, and what the grip hangs on starts
    float off = abs(i.gold_along.x - band.x);
    float2 soft = max(fwidth(i.gold_along), 1e-4);
    float on = 1 - smoothstep(band.y - soft.x, band.y + soft.x, off);
    on *= smoothstep(under - soft.y, under + soft.y, i.gold_along.y);
    return lerp(drawn, DetailLight(float3(0.8, 0.56, 0.08), lit), on);
}
)";

// after kGoldPixelHlsl. The room in a pane of glass: hardly seen straight on, more as one looks along it.
inline constexpr const char* kPaneHlsl = R"(float4 Pane(VOut i, float4 c) {
    const float kAway = 4;  // how far off the room is taken to be, in metres
    float3 at = i.gold_at, v = normalize(at), n = normalize(i.gold_n + 1e-6);
    if (dot(n, v) > 0) n = -n;
    float3 r = reflect(v, n), there = at + r * kAway;
    float much = 0.12 + 0.5 * pow(1 - saturate(dot(-v, n)), 3);
    // what is mirrored, where it is on the screen, else the room as a gun's gold has it
    float2 q = there.z > 0.2 ? there.xy / there.z * i.gold_wide : 9;
    float seen = saturate((1 - max(abs(q.x), abs(q.y))) * 4);
    static const float2 kTap[4] = {float2(-0.35, -0.94), float2(0.92, -0.39), float2(-0.81, 0.46), float2(0.3, 0.75)};
    float3 near = 0;
    for (int k = 0; k < 4; k++) {
        near += tex3.SampleLevel(smp0, i.gold_view.xy + i.gold_view.zw * clamp(q + kTap[k] * 0.006, -0.99, 0.99), 0).rgb / 4;
    }
    float3 shine = lerp(GoldRoom(r, i.gold_view, 0.05) * 0.8, near, seen) * float3(0.95, 0.98, 1) * much;
    // the mirrored light does not fade with the glass
    float bright = max(shine.r, max(shine.g, shine.b)), a = c.a + (1 - c.a) * bright;
    return float4((1 - (1 - saturate(c.rgb)) * (1 - shine)) * c.a + shine * (1 - c.a), a) / float4(max(a, 1e-4).xxx, 1);
}
)";

}  // namespace gpu::gold

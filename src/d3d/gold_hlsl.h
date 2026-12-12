#pragma once

// A gold gun's shaders, put into the game's by gold.cpp.
namespace gpu::gold {

inline constexpr const char* kGoldOutHlsl = R"(    float3 gold_at : TEXCOORD8;
    float3 gold_n : TEXCOORD9;
    nointerpolation float4 gold_view : TEXCOORD10;
)";

// place and normal in the view (x right, y up, z ahead; the game's normals point into the model): the rows that go to
// clip space, less their lengths, are the view's axes in the model; then the view's middle and half size in the target,
// 0 to 1
inline constexpr const char* kGoldVertexHlsl = R"(    {
        float3 gl = float3(length(c[96].xyz), length(c[97].xyz), length(c[99].xyz));
        float3x3 to_view = float3x3(c[96].xyz / gl.x, c[97].xyz / gl.y, c[99].xyz / gl.z);
        float4 gp = float4(i.v0.xyz, 1);
        o.gold_at = float3(dot(gp, c[96]) / gl.x, dot(gp, c[97]) / gl.y, dot(gp, c[99]) / gl.z);
        o.gold_n = -mul(to_view, i.v1.xyz);
        o.gold_view = float4(c[59].xy, c[58].xy) / surf.xyxy;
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
// own: the texture; lit: the game's light on the gun, half its scale
float3 Gold(VOut i, float3 own, float3 lit) {
    float3 n = normalize(i.gold_n), v = normalize(i.gold_at);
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
    float3 power = (room + studio) * lerp(0.25, 1, worn);
    // bright gold goes to pale yellow, dark gold to brown
    return 1 - exp(-power * lerp(float3(2.6, 1.55, 0.42), 2.2, edge * 0.6));
}
)";

}  // namespace gpu::gold

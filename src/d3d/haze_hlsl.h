#pragma once

// The heat haze, after kAoHlsl and kSurfaceHlsl. more[0].x: seconds; from [1] fog.w spots, two each: the place in the
// view and its radius, then how strong, a seed and whether it shows on a surface alone
// (common/heat_haze.cpp)
namespace gpu {

inline constexpr const char* kHazeHlsl = R"(
float3 SceneBetween(float2 px) {
    float2 at = px - 0.5, f = frac(at);
    at = floor(at) + 0.5;
    return lerp(lerp(SceneAt(at), SceneAt(at + float2(1, 0)), f.x),
                lerp(SceneAt(at + float2(0, 1)), SceneAt(at + 1), f.x), f.y);
}
float4 haze(float4 pos : SV_Position) : SV_Target {
    const float kHand = 0.8;  // the gun and the hands, nearer than this, stay still
    float z = View(pos.xy).z;
    if (z < kHand) discard;
    float2 push = 0;
    float front = 0;
    for (int i = 0; i < int(fog.w); i++) {
        float4 s = more[1 + i * 2], how = more[2 + i * 2];
        if (s.z < 0.1 || z < s.z - s.w) continue;
        if (how.z > 0 && abs(View(ToPixel(s.xyz)).z - s.z) > 0.15 + s.z * 0.03) continue;
        float size = s.w / s.z / proj.y * 0.5 * vp.w;  // its radius in pixels
        float2 q = (pos.xy - ToPixel(s.xyz)) / size;
        // a column of hot air, taller than wide, standing on the fire
        float2 shape = float2(q.x / (1 + 0.15 * saturate(-q.y)), q.y < 0 ? q.y / 2.2 : q.y * 1.2);
        float much = (1 - smoothstep(0.35, 1, length(shape))) * how.x * smoothstep(s.z - s.w, s.z, z);
        if (much <= 0) continue;
        float2 up = float2(0, more[0].x);
        float fine = clamp(size / (vp.w * 0.035), 3, 10);  // waves over the radius
        float2 a = q * fine + how.y + up * 4, b = q * fine * 2.2 + how.y + up * 6.5;
        float2 wave = float2(Noise(a) + 0.5 * Noise(b), Noise(a + 31.7) + 0.5 * Noise(b + 17.3)) - 0.75;
        push += wave * much * min(size * 0.14, vp.w * 0.012);
        front = max(front, s.z - s.w);
    }
    if (dot(push, push) < 0.01) discard;
    float4 was = scene.Load(int3(pos.xy, 0));
    // nothing in front of the hot air is drawn into it
    if (View(pos.xy + push).z < max(front, kHand)) push = 0;
    return float4(SceneBetween(pos.xy + push), was.a);
}
)";

}  // namespace gpu

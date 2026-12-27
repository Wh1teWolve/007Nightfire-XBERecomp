#pragma once

// A scope's glass, put into the game's pixel shader by glass.cpp.
namespace gpu::glass {

inline constexpr const char* kGlassHlsl = R"(// The quarters' texture runs 0 to 1 towards the middle of the scope; radius: the glass's in a quarter. lamp: where
// the light on it comes from, as game::ScopeLight packs it, and how far over the middle the view goes on, in halves of
// the glass's radius: in split screen another player's view may be past that.
float4 Glass(float2 pixel, float2 quarter, float radius, float4 lamp) {
    float2 step_x = ddx(quarter), step_y = ddy(quarter);
    float2 p = (1 - quarter) / radius * float2(step_x.x > 0 ? -1 : 1, step_y.y > 0 ? -1 : 1);
    float2 size = radius / max(abs(float2(step_x.x, step_y.y)), 1e-6);  // the glass's radius in pixels
    float2 room_size;
    tex3.GetDimensions(room_size.x, room_size.y);
    float2 middle = pixel - p * size;
    float r = length(p), rim = 1 - smoothstep(0.95, 1.0, r);
    uint bits = uint(lamp.r * 255 + 0.5) << 16 | uint(lamp.g * 255 + 0.5) << 8 | uint(lamp.b * 255 + 0.5);
    float turn = (bits >> 13) / 2048.0 * 6.2831853, off = (bits >> 4 & 511) / 511.0, strong = (bits & 15) / 15.0;
    // the room, back to front and shrunk as by a convex lens, and how light it is
    static const float2 kTap[8] = {float2(-0.35, -0.94), float2(0.92, -0.39), float2(-0.81, 0.46), float2(0.3, 0.75),
                                   float2(-0.62, -0.2), float2(0.45, -0.1), float2(0.1, -0.55), float2(0.02, 0.2)};
    float top = middle.y - lamp.a * 2 * size.y + 1;
    float2 at = float2(-p.x, p.y) * (0.5 + 0.45 * r * r);
    float3 room = 0, all = 0;
    for (int k = 0; k < 8; k++) {
        float2 from = middle + (at + kTap[k] * 0.03) * size, light_from = middle + kTap[k] * 0.85 * size;
        room += tex3.SampleLevel(smp0, float2(from.x, max(from.y, top)) / room_size, 0).rgb;
        all += tex3.SampleLevel(smp0, float2(light_from.x, max(light_from.y, top)) / room_size, 0).rgb;
    }
    room /= 8, all /= 8;
    float light = 0.2 + dot(all, float3(0.3, 0.59, 0.11));
    // Two crescents of light near the edge, one on the light's side and one across from it, where the light that went
    // in meets the far side, and a band between them. They go round as one turns under the light; as it comes ahead or
    // behind they lie closer to the rim and spread to a ring.
    float2 to = float2(cos(turn), sin(turn));
    float aside = sin(off * 3.1415927), wide = lerp(3.6, 1.15, smoothstep(0.05, 0.55, aside));
    float2 high = p + to * (0.06 + 0.18 * aside), low = p - to * (0.04 + 0.12 * aside);
    float arc = length(high), far_arc = length(low);
    float round_high = acos(clamp(dot(high, to) / max(arc, 1e-4), -1, 1));
    float round_low = acos(clamp(dot(low, -to) / max(far_arc, 1e-4), -1, 1));
    float gleam = smoothstep(0.8, 1.06, arc) * smoothstep(wide, wide * 0.25, round_high) +
                  0.2 * smoothstep(0.95, 1.25, arc);
    float ghost = smoothstep(0.8, 1.06, far_arc) * smoothstep(wide, wide * 0.25, round_low) +
                  0.12 * smoothstep(0.95, 1.2, far_arc);
    float across = dot(p, to) - (0.8 - 1.6 * off);
    float band = smoothstep(0.2, 0.0, abs(across)) + 0.6 * smoothstep(0.05, 0.0, abs(across - 0.32));
    // from behind it only falls on the eyepiece
    light *= strong * lerp(0.55, 1.1, smoothstep(0.75, 0.35, off));
    float3 coat = lerp(float3(0.75, 0.85, 1), float3(0.8, 0.6, 1), saturate(r));  // the lens's coating
    float3 sum = room * coat * (0.05 + 0.3 * r * r * r);
    sum += light * (gleam * float3(0.45, 0.48, 0.66) + ghost * float3(0.15, 0.32, 0.26));
    sum += light * band * float3(0.07, 0.08, 0.1) * smoothstep(0.1, 0.6, r);
    // nothing in the middle, where one aims, and more and more toward the edge
    sum *= rim * smoothstep(0.35, 0.95, r);
    // added to the view, or laid over it, as the draw blends
    float most = saturate(max(sum.r, max(sum.g, sum.b)));
    return float4(saturate(sum / max(most, 1e-4)), most);
}
)";

// the glass of the scope on a gun
inline constexpr const char* kLensHlsl = R"(// The map's light in the glass, for a way in the view that the glass mirrors: one small soft glint
// where the light comes from, going round as the player turns. A light ahead has it near the rim, fainter.
float LensGlint(float3 way, float lamp) {
    uint bits = uint(lamp);
    float turn = (bits >> 13) / 2048.0 * 6.2831853, off = (bits >> 4 & 511) / 511.0, strong = (bits & 15) / 15.0;
    float away = max(off, 0.74) * 3.1415927;
    float3 to = float3(cos(turn) * sin(away), -sin(turn) * sin(away), cos(away));
    float apart = acos(clamp(dot(way, to), -1, 1));
    float glint = exp(-apart * apart / 0.011) + 0.14 * exp(-apart * apart / 0.12);
    return glint * strong * lerp(0.15, 1, smoothstep(0.2, 0.75, off));
}
// A highlight that is always there, small and soft: on the light's side of the glass, so that it goes round as the
// player turns, with a fainter one across from it. at: on the glass, right and down.
float LensSpot(float2 at, float lamp) {
    uint bits = uint(lamp);
    float turn = (bits >> 13) / 2048.0 * 6.2831853, off = (bits >> 4 & 511) / 511.0, strong = (bits & 15) / 15.0;
    float2 to = float2(cos(turn), sin(turn)) * (0.3 + 0.22 * sin(off * 3.1415927));
    float2 away = at - to, across = at + to * 0.9;
    float spot = exp(-dot(away, away) / 0.022) + 0.22 * exp(-dot(away, away) / 0.16);
    return (spot + 0.2 * exp(-dot(across, across) / 0.03)) * lerp(0.6, 1, strong);
}
// drawn: the gun's own pixel; own: its texture; lit: the game's light on it, half its scale; place, outer,
// inner, edge, stain, spot and keep: LensPlace's; lamp: where the light comes from, glass::Lamp's
float3 Lens(VOut i, float3 drawn, float3 own, float3 lit, float4 place, float4 outer, float3 inner, float edge,
            float stain, float spot, float keep, float lamp) {
    float2 p = (i.tc0.xy / i.tc0.w - place.xy) / place.zw / edge;
    float2 px = ddx(p), py = ddy(p);
    float3 ax = ddx(i.gold_at), ay = ddy(i.gold_at);
    float det = px.x * py.y - py.x * px.y, r = length(p), thin = max(fwidth(r), 0.001);
    if (r * edge >= 1) return drawn;
    float3 v = normalize(i.gold_at), flat_n = normalize(i.gold_n);
    if (dot(flat_n, v) > 0) flat_n = -flat_n;
    // The flat glass bulges out: its normal leans away from the middle. The thin faces' own slopes are too rough to lean
    // by, so it leans along the view's right and down, whichever way round the texture is.
    float3 right = normalize(float3(1, 0, 0) - flat_n * flat_n.x + 1e-6);
    float3 low = normalize(float3(0, -1, 0) + flat_n * flat_n.y + 1e-6);
    float2 seen = p * float2(dot(ax * py.y - ay * px.y, right) * det < 0 ? -1 : 1,
                             dot(ay * px.x - ax * py.x, low) * det < 0 ? -1 : 1);
    float3 lean = right * seen.x + low * seen.y;
    float3 n = normalize(flat_n + 0.6 * lean), back = normalize(flat_n - 0.4 * lean);
    float facing = saturate(dot(-v, n));
    float3 light = lerp(GoldLuma(lit), lit, 0.25) * 2;
    // the front of the glass mirrors the room, the back of it once more, upside down and faint
    float3 far = reflect(v, n), near = reflect(v, back);
    float3 room = GoldRoom(far, i.gold_view, 0.02), again = GoldRoom(near, i.gold_view, 0.05);
    float glint = LensGlint(far, lamp);
    room = lerp(GoldLuma(room), room, outer.w), again = lerp(GoldLuma(again), again, outer.w);
    float3 coat = lerp(outer.rgb, inner, smoothstep(0.35, 0.95, facing));  // the coating
    float rim = pow(1 - facing, 3);
    float3 sum = room * lerp(coat, lerp(coat, 1, outer.w), rim) * (0.55 + 0.9 * rim) + again * outer.rgb * 0.4;
    sum += (0.3 + light) * glint * float3(0.6, 0.64, 0.7);
    sum += light * (0.06 * coat * (0.3 + r * r));
    if (spot > 0) sum += (0.22 + 0.6 * light) * LensSpot(seen, lamp) * spot * float3(0.95, 0.98, 1);
    // deep inside it is dark; of the texture its color stays, the painted gleams go
    float grey = min(own.r, min(own.g, own.b));
    sum += (own - grey * 0.85) * light * 0.9 * stain;
    if (keep > 0) sum += drawn * keep;
    if (edge == 1) return lerp(saturate(sum), drawn, smoothstep(0.92, 1, r));
    // a black metal rim stands up around the glass, rounded across, and shades its border
    float over = (r - 1) / (1 / edge - 1);
    float3 ring_n = normalize(flat_n + lean / r * cos(3.14159 * saturate(over)) * -1.1);
    float3 ring = GoldLuma(GoldRoom(reflect(v, ring_n), i.gold_view, 0.3)) * 0.08 + light * 0.005;
    sum *= 1 - 0.75 * smoothstep(0.82, 1, r);
    sum = lerp(sum, ring, smoothstep(1 - thin, 1 + thin, r));
    return lerp(saturate(sum), drawn, smoothstep(0.94, 1, r * edge));
}
)";

// after kLensHlsl: the middle of the AIMS-20's own sight (game/scope_pictures.cpp, DrawAims) in its eyepiece
inline constexpr const char* kAimsSightHlsl = R"(float3 AimsSight(VOut i, float3 drawn, float4 place) {
    float2 p = (i.tc0.xy / i.tc0.w - place.xy) / (place.zw * 0.8), q = abs(p);
    float r = length(p), px = max(fwidth(p.x), fwidth(p.y)), fine = max(0.006, 0.5 * px), wide = max(0.014, 0.7 * px);
    float disc = saturate((0.40 - r) / px + 0.5);
    float dark = saturate((fine - abs(r - 0.25)) / px + 0.5);
    dark = max(dark, saturate((fine - q.y) / px + 0.5) * step(q.x, 0.25));
    dark = max(dark, saturate((fine - q.x) / px + 0.5) * max(step(q.y, 0.035), step(0.25, q.y) * step(q.y, 0.40)));
    float across = min(q.x, q.y), along = max(q.x, q.y);
    float cross_ = saturate((fine - across) / px + 0.5) * step(0.40, along) * step(along, 0.60) * 0.5;
    cross_ = max(cross_, saturate((wide - across) / px + 0.5) * step(0.60, along) * step(along, 0.78));
    drawn += float3(0.13, 0.021, 0.017) * disc + float3(0.30, 0.05, 0.04) * cross_;
    return drawn * (1 - 0.8 * dark);
}
)";

}  // namespace gpu::glass

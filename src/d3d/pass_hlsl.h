#pragma once

// HLSL of the renderers' own full screen passes: blits, depth copies, HDR10 output, SMAA, ambient occlusion, TAA
namespace gpu {

inline constexpr const char* kBlitHlsl = R"(
cbuffer B : register(b1) { float4 uvrect; float4 opts; float4 colour[3]; };
Texture2D img : register(t0);
Texture2D lut : register(t1);
SamplerState ls : register(s0);
SamplerState ps : register(s1);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    float2 t = float2((id << 1) & 2, id & 2);
    o.p = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = uvrect.xy + t * uvrect.zw;
    return o;
}
float Grain(float2 p) {
    uint2 q = uint2(int2(p) + 65536) * uint2(1597334673u, 3812015801u);
    uint n = (q.x ^ q.y) * 1597334673u;
    n = (n ^ (n >> 15)) * 2246822519u;
    return float(n >> 8) / 16777215.0;
}
// The night vision (3), infrared (4) and x-ray (6) glasses: what their tubes and their lens do to the scene. colour[0]: seconds,
// the turn and the pitch of the view, which; [1]: the view in the target, 0 to 1; [2]: its width by its height, and
// its height in pixels
float3 Goggles(float2 uv, float2 pixel) {
    bool night = colour[0].w < 3.5, xray = colour[0].w > 5.5;
    float2 size = colour[1].zw * 0.5, mid = colour[1].xy + size, q = (uv - mid) / size;
    // the lens is as wide as the view, with round corners, and bends and splits the light toward its edge
    float r = pow(pow(abs(q.x), 3.2) + pow(abs(q.y), 3.2), 1 / 3.2), r3 = r * r * r;
    float2 texel;
    img.GetDimensions(texel.x, texel.y);
    texel = 0.5 / texel;  // a tap filters no further than the view, which may have another beside it
    float2 at = mid + q * size * (1 - 0.045 * r3), split = q * size * 0.0045 * r3;
    float3 c = float3(img.SampleLevel(ls, at + split, 0).r, img.SampleLevel(ls, at, 0).g, img.SampleLevel(ls, at - split, 0).b);
    // the tube turns itself up in the dark and down in daylight
    float mean = 0;
    for (int j = 0; j < 36; j++) {
        float3 s = img.SampleLevel(ls, colour[1].xy + (float2(j % 6, j / 6) + 0.5) / 6 * colour[1].zw, 0).rgb;
        mean += dot(s, float3(0.35, 0.5, 0.15)) / 36;
    }
    float from = max(0.35, min(mean * 1.4, 0.85));
    // bright lights bloom in the tube
    float frame = floor(colour[0].x * 30), turn = Grain(pixel + frame * 17) * 6.2831853;
    float3 glow = 0;
    for (int k = 0; k < (xray ? 0 : 24); k++) {
        float f = (k + 0.5) / 24, a = k * 2.3999632 + turn;
        float2 p = clamp(at + float2(cos(a), sin(a) * colour[2].x) * (f * 0.11 / colour[2].x * 2 * size.x), colour[1].xy + texel, colour[1].xy + colour[1].zw - texel);
        float3 s = img.SampleLevel(ls, p, 0).rgb;
        glow += s * (smoothstep(from, from + 0.4, max(s.r, max(s.g, s.b))) * (1 - f));
    }
    glow *= (1 - 0.5 * saturate(mean * 1.5)) / 12;
    // grain about two console pixels wide, anew thirty times a second
    float2 speck = floor(pixel / max(colour[2].y / 480, 1));
    float grain = Grain(speck + frame * float2(37, 91)) + Grain(speck + frame * float2(53, 29) + 400) - 1;
    if (xray) {  // the film of colour[0].w 2 below, a little grain on it
        float v = smoothstep(0.02, 0.58, dot(c, float3(0.3, 0.59, 0.11)));
        c = float3(0.005, 0.012, 0.022) + v * lerp(float3(0.78, 0.94, 1.08), float3(1, 1, 1), v) + grain * 0.03;
    } else if (night) {
        float v = 1 - exp(-min(1.05 / (mean + 0.08), 5) * dot(c, float3(0.35, 0.5, 0.15))) + dot(glow, float3(0.35, 0.5, 0.15));
        v += grain * lerp(0.13, 0.05, saturate(v));
        c = float3(0.14, 1, 0.3) * v + 0.4 * pow(saturate(v), 6);
    } else {
        // what is warm is drawn red, and red stands out of the cold blue: from a dark red up to orange
        float heat = smoothstep(0.1, 0.4, c.r - max(c.g, c.b)), warm = saturate(dot(c, float3(0.7, 0.4, 0.1)) * 1.3);
        float3 hot = lerp(float3(0.62, 0.02, 0.06), float3(1, 0.5, 0.12), warm * warm);
        c = lerp(float3(0.02, 0.02, 0.5) + c * 0.9 + glow * 0.8, hot + glow * 0.25, heat) + grain * 0.05;
    }
    // the rim: a little darker to the corners, with gleams on the glass that slide as the view turns, as a scope's do.
    // The lens goes on past the view's corners: the gleams fade out before they would turn round them
    float around = atan2(-q.y, q.x) - 2.2 + sin(colour[0].y) * 0.9 + colour[0].z;
    float gleam = pow(saturate(cos(around)), 4) + 0.35 * pow(saturate(cos(around + 3.6)), 8);
    float ring = exp(-pow((r - 0.975) / 0.032, 2)) * (1 - smoothstep(0.3, 0.7, min(abs(q.x), abs(q.y))));
    c = saturate(c) * lerp(1, 0.58, smoothstep(0.9, 1.25, r));
    float3 tint = xray ? float3(0.8, 0.9, 1) : night ? float3(0.5, 1, 0.6) : float3(0.55, 0.7, 1);
    return c + ring * gleam * 0.6 * tint;
}
// A scope zooming (5): the scene as it went by since a moment ago, smeared towards the view's middle or away from it.
// colour[0].y: how many times as large it is now as then; [1]: the view in the target
float3 Zooming(float2 uv, float2 pixel) {
    const int kSteps = 40;
    float2 mid = colour[1].xy + colour[1].zw * 0.5, texel;
    img.GetDimensions(texel.x, texel.y);
    texel = 0.5 / texel;
    float3 c = 0;
    float all = 0, off = Grain(pixel), far = log(colour[0].y);
    for (int k = 0; k < kSteps; k++) {
        float ago = (k + off) / kSteps, share = 1 - 0.75 * ago;
        float2 p = clamp(mid + (uv - mid) * exp(far * ago), colour[1].xy + texel, colour[1].xy + colour[1].zw - texel);
        c += img.SampleLevel(ls, p, 0).rgb * share;
        all += share;
    }
    return c / all;
}
float4 psmain(O i) : SV_Target {
    if (colour[0].w > 5.5) return float4(saturate(Goggles(i.uv, i.p.xy)), img.SampleLevel(ls, i.uv, 0).a);
    if (colour[0].w > 4.5) return float4(Zooming(i.uv, i.p.xy), img.SampleLevel(ls, i.uv, 0).a);
    if (colour[0].w > 2.5) return float4(saturate(Goggles(i.uv, i.p.xy)), img.SampleLevel(ls, i.uv, 0).a);
    float4 c = 0;
    int n = max((int)opts.z, 1);
    float2 px = fwidth(i.uv);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) c += img.SampleLevel(ls, i.uv + px * ((float2(x, y) + 0.5) / n - 0.5), 0);
    c /= n * n;
    c.rgb *= opts.w;
    if (opts.x > 0) c.rgb = float3(lut.Sample(ps, float2(c.r, 0.5)).r, lut.Sample(ps, float2(c.g, 0.5)).g, lut.Sample(ps, float2(c.b, 0.5)).b);
    // colour[0].w 2: x-ray film. Grey alone, the darks crushed and the lights driven to white, cold in between
    if (colour[0].w > 1.5) {
        float l = dot(c.rgb, float3(0.3, 0.59, 0.11));
        float v = smoothstep(0.02, 0.58, l);
        c.rgb = saturate(float3(0.005, 0.012, 0.022) + v * lerp(float3(0.78, 0.94, 1.08), float3(1, 1, 1), v));
    } else if (colour[0].w > 0) {  // 1: the rows hold a colour matrix, applied to linear colour
        float3x3 m = float3x3(colour[0].xyz, colour[1].xyz, colour[2].xyz);
        c.rgb = pow(saturate(mul(m, pow(saturate(c.rgb), 2.2))), 1 / 2.2);
    }
    return float4(c.rgb, opts.y > 0 ? c.a : 1);
}
)";

inline constexpr const char* kDepthHlsl = R"(
Texture2D<float> img : register(t0);
SamplerState ps : register(s1);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float psmain(O i) : SV_Depth { return img.SampleLevel(ps, i.uv, 0); }
)";

// HDR10 output: the frame with the panel over it, its highlights stretched towards the display's peak
inline constexpr const char* kHdrHlsl = R"(
cbuffer P : register(b1) { float4 p0; float4 p1; };
Texture2D frame : register(t0);
Texture2D ui : register(t1);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    float2 t = float2((id << 1) & 2, id & 2);
    o.p = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = t;
    return o;
}
static const float3 kLum = float3(0.2126, 0.7152, 0.0722);
static const float3x3 k709To2020 = {0.6274, 0.3293, 0.0433, 0.0691, 0.9195, 0.0114, 0.0164, 0.0880, 0.8956};
// gamma 2.2 as SDR monitors show it; sRGB's linear toe lifts the darks, Windows decodes SDR with it (p0.z)
float3 to_linear(float3 c) {
    if (p0.z <= 0) return pow(c, 2.2);
    return lerp(c / 12.92, pow((c + 0.055) / 1.055, 2.4), step(0.04045, c));
}
// inverse Reinhard on luminance so hues keep: the brighter, the more it gains, white reaches most
float3 expand(float3 c, float most) {
    return c / (1 - dot(c, kLum) * (1 - 1 / most));
}
float3 pq(float3 nits) {
    float3 y = pow(saturate(nits / 10000), 0.1593017578125);
    return pow((0.8359375 + 18.8515625 * y) / (1 + 18.6875 * y), 78.84375);
}
// p0: SDR white nits, peak nits, SDR output
float4 hdr10(O i) : SV_Target {
    int3 px = int3(i.p.xy, 0);
    float3 f = min(expand(to_linear(frame.Load(px).rgb), max(p0.y / p0.x, 1)) * p0.x, p0.y);
    float4 u = ui.Load(px);
    float3 panel = to_linear(u.a > 0 ? u.rgb / u.a : 0) * p0.x;
    return float4(pq(mul(k709To2020, lerp(f, panel, u.a))), 1);
}
)";

// SMAA's settings and the sampling its reference shader asks for (kSmaaHlsl comes after)
inline constexpr const char* kSmaaConfig = R"(
cbuffer P : register(b1) { float4 metrics; float4 view; };  // view: its first and last pixels' middles, in uv
#define SMAA_RT_METRICS metrics
#define SMAA_CUSTOM_SL
#define SMAA_THRESHOLD 0.05
#define SMAA_MAX_SEARCH_STEPS 16
#define SMAA_MAX_SEARCH_STEPS_DIAG 8
#define SMAA_CORNER_ROUNDING 25
SamplerState LinearSampler : register(s0);
SamplerState PointSampler : register(s1);
#define SMAATexture2D(tex) Texture2D tex
#define SMAATexturePass2D(tex) tex
#define SMAASampleLevelZero(tex, coord) tex.SampleLevel(LinearSampler, coord, 0)
#define SMAASampleLevelZeroPoint(tex, coord) tex.SampleLevel(PointSampler, coord, 0)
#define SMAASampleLevelZeroOffset(tex, coord, offset) tex.SampleLevel(LinearSampler, coord, 0, offset)
#define SMAASample(tex, coord) tex.Sample(LinearSampler, coord)
#define SMAASamplePoint(tex, coord) tex.Sample(PointSampler, coord)
#define SMAASampleOffset(tex, coord, offset) tex.Sample(LinearSampler, coord, offset)
#define SMAAGather(tex, coord) tex.Gather(LinearSampler, coord, 0)
#define SMAA_FLATTEN [flatten]
#define SMAA_BRANCH [branch]
)";

// after kSmaaHlsl: edges from the frame's luma, blend weights from edges, area and search, then the frame blended
inline constexpr const char* kSmaaPasses = R"(
Texture2D tex0 : register(t0);
Texture2D tex1 : register(t1);
Texture2D tex2 : register(t2);
struct SmaaEdgeV { float4 p : SV_Position; float2 uv : TEXCOORD0; float4 o[3] : TEXCOORD1; };
struct SmaaWeightV { float4 p : SV_Position; float2 uv : TEXCOORD0; float2 pix : TEXCOORD1; float4 o[3] : TEXCOORD2; };
struct SmaaBlendV { float4 p : SV_Position; float2 uv : TEXCOORD0; float4 o : TEXCOORD1; };
float4 corner(uint id, out float2 uv) {
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
SmaaEdgeV vs_edges(uint id : SV_VertexID) {
    SmaaEdgeV o;
    o.p = corner(id, o.uv);
    SMAAEdgeDetectionVS(o.uv, o.o);
    return o;
}
SmaaWeightV vs_weights(uint id : SV_VertexID) {
    SmaaWeightV o;
    o.p = corner(id, o.uv);
    SMAABlendingWeightCalculationVS(o.uv, o.pix, o.o);
    return o;
}
SmaaBlendV vs_blend(uint id : SV_VertexID) {
    SmaaBlendV o;
    o.p = corner(id, o.uv);
    SMAANeighborhoodBlendingVS(o.uv, o.o);
    return o;
}
// what lies past the view is as its last pixels are, so where two views meet there is no edge
float4 smaa_edges(SmaaEdgeV i) : SV_Target {
    for (int k = 0; k < 3; k++) i.o[k] = clamp(i.o[k], view.xyxy, view.zwzw);
    return float4(SMAALumaEdgeDetectionPS(i.uv, i.o, tex0), 0, 0);
}
float4 smaa_weights(SmaaWeightV i) : SV_Target { return SMAABlendingWeightCalculationPS(i.uv, i.pix, i.o, tex0, tex1, tex2, 0); }
float4 smaa_blend(SmaaBlendV i) : SV_Target { return SMAANeighborhoodBlendingPS(i.uv, i.o, tex0, tex1); }
)";

// from the scene's depth: occlusion pass, then a blur across and one down that multiplies it into the colour
// the sky is far enough that nothing reaches it
inline constexpr const char* kAoHlsl = R"(
cbuffer A : register(b1) { float4 proj; float4 zp; float4 vp; float4 opt; float4 fog; float4 more[18]; uint4 prints[3328]; };
// stencil bit 6: a character, left unoccluded itself but still occluding what is behind it; bits 3 to 5: surfaces.h's
#ifdef MS
Texture2DMS<float> depth : register(t0);
Texture2DMS<uint2> stencil : register(t2);
float Raw(int2 p) { return depth.Load(p, 0); }
uint Marks(int2 p) { return stencil.Load(p, 0).g; }
#elif defined(FLAT)
Texture2D<float2> depth : register(t0);  // flattened's
float Raw(int2 p) { return depth.Load(int3(p, 0)).x; }
uint Marks(int2 p) { return uint(depth.Load(int3(p, 0)).y); }
#else
Texture2D<float> depth : register(t0);
Texture2D<uint2> stencil : register(t2);
float Raw(int2 p) { return depth.Load(int3(p, 0)); }
uint Marks(int2 p) { return stencil.Load(int3(p, 0)).g; }
#endif
bool Character(float2 px) { return Marks(int2(px)) & 0x40; }
bool Casts(float2 px) { return Marks(int2(px)) & 0x80; }
int KindAt(int2 p) { return int(Marks(p) >> 3 & 7); }
Texture2D under : register(t1);  // the pass before
Texture2D scene : register(t3);
float4 vs(uint id : SV_VertexID) : SV_Position { return float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1); }
// view space position of a pixel from reversed depth d. proj: 1 / scale xy, centre xy; zp: z = x / (1 - d - y), or
// w / (d + z) when z is set (a w buffer); vp: viewport in pixels
float3 ViewOf(float2 px, float d) {
    int2 p = clamp(int2(px), int2(vp.xy), int2(vp.xy + vp.zw) - 1);
    float z = zp.z != 0 ? zp.w / (d + zp.z) : zp.x / (1 - d - zp.y);
    float2 ndc = (p + 0.5 - vp.xy) / vp.zw * float2(2, -2) + float2(-1, 1);
    return float3((ndc - proj.zw) * proj.xy * z, z);
}
float3 View(float2 px) { return ViewOf(px, Raw(clamp(int2(px), int2(vp.xy), int2(vp.xy + vp.zw) - 1))); }
static const float kDither[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
// normal from the nearer neighbour each way, for no bend over depth edges; past the view's edge there is none. across, along: from the neighbour on
// one side to the other
float3 NormalAcross(float2 px, float3 c, out float3 across, out float3 along) {
    float3 l = View(px - float2(1, 0)), r = View(px + float2(1, 0));
    float3 u = View(px - float2(0, 1)), d = View(px + float2(0, 1));
    bool right = l.x == c.x || (r.x != c.x && abs(r.z - c.z) < abs(c.z - l.z));
    bool down = u.y == c.y || (d.y != c.y && abs(d.z - c.z) < abs(c.z - u.z));
    float3 dx = right ? r - c : c - l;
    float3 dy = down ? d - c : c - u;
    across = r - l;
    along = d - u;
    return normalize(cross(dx, dy));
}
float3 Normal(float2 px, float3 c) {
    float3 across, along;
    return NormalAcross(px, c, across, along);
}
// opt: world radius, most pixels it may span; out: occlusion, view z
float2 occlusion(float4 pos : SV_Position) : SV_Target {
    float3 c = View(pos.xy);
    float2 rad = opt.x * 0.5 * vp.zw / (proj.xy * c.z);
    float span = max(rad.x, rad.y);
    if (span < 1 || Character(pos.xy)) return float2(1, c.z);
    float3 n = Normal(pos.xy, c);
    float k = min(1, opt.y / span), R = opt.x * k;
    int2 cell = int2(pos.xy) & 3;
    float turn = kDither[cell.y * 4 + cell.x] * (6.2831853 / 16), a = 0;
    for (int i = 0; i < 16; i++) {
        float f = (i + 0.5) / 16, t = i * 2.3999632 + turn;
        float3 v = (View(pos.xy + float2(cos(t), sin(t)) * rad * (k * f)) - c) / R;
        float vv = dot(v, v), w = max(1 - vv, 0);
        a += w * w * w * max((dot(v, n) - 0.05) / (vv + 0.01), 0);
    }
    return float2(max(1 - a * 0.25, 0), c.z);
}
static const float kHalfPi = 1.5707963;
static const float3 kThin = float3(1, 1, 3);
// GTAO (Jimenez 2016) at XeGTAO's high preset: 3 slices, 3 steps a side, squared step spread, falloff over the outer
// 61.5% of the radius, power 2.2. Per slice the highest horizon each side, the visible arc between integrated against
// the normal projected into the slice
float2 gtao(float4 pos : SV_Position) : SV_Target {
    float3 c = View(pos.xy);
    float2 rad = opt.x * 0.5 * vp.zw / (proj.xy * c.z);
    float span = max(rad.x, rad.y);
    if (span < 1 || Character(pos.xy)) return float2(1, c.z);
    float3 n = Normal(pos.xy, c);
    float3 v = normalize(-c);
    float k = min(1, opt.y / span), R = opt.x * k;
    int2 cell = int2(pos.xy) & 3;
    float slice_noise = kDither[cell.y * 4 + cell.x] / 16;
    float step_noise = kDither[cell.x * 4 + cell.y] / 16;
    float vis = 0;
    for (int s = 0; s < 3; s++) {
        float phi = (s + slice_noise) * (kHalfPi * 2 / 3);
        float3 dir = float3(cos(phi), sin(phi), 0);
        // in pixels; screen y runs down, view y up
        float2 omega = float2(dir.x, -dir.y) * rad * k;
        float3 ortho = dir - dot(dir, v) * v;
        float3 axis = normalize(cross(ortho, v));
        float3 pn = n - axis * dot(n, axis);
        float pn_len = max(length(pn), 1e-4);
        float cos_n = saturate(dot(pn, v) / pn_len);
        float an = sign(dot(ortho, pn)) * acos(cos_n);
        // x: the +omega side, y: the -omega side; lowest is flat along the slice's tangent
        float2 low = float2(cos(an + kHalfPi), cos(an - kHalfPi));
        float2 hc = low;
        for (int j = 0; j < 3; j++) {
            float f = (j + step_noise) / 3;
            // at least 1.3 pixels out, off the centre pixel
            float2 off = omega * (f * f + 1.3 / length(omega));
            float3 d0 = View(pos.xy + off) - c;
            float3 d1 = View(pos.xy - off) - c;
            float2 len = max(float2(length(d0), length(d1)), 1e-4);
            // XeGTAO's thin occluder compensation: what is well in front, as a gun over the floor, may be thin
            float2 off_len = float2(length(d0 * kThin), length(d1 * kThin));
            float2 w = saturate((R - off_len) / (R * 0.615));
            float2 sc = float2(dot(d0, v), dot(d1, v)) / len;
            hc = max(hc, lerp(low, sc, w));
        }
        float h0 = an + clamp(-acos(hc.y) - an, -kHalfPi, kHalfPi);
        float h1 = an + clamp(acos(hc.x) - an, -kHalfPi, kHalfPi);
        float sin_n = sin(an);
        float arc0 = (cos_n + 2 * h0 * sin_n - cos(2 * h0 - an)) / 4;
        float arc1 = (cos_n + 2 * h1 * sin_n - cos(2 * h1 - an)) / 4;
        vis += pn_len * (arc0 + arc1);
    }
    return float2(pow(saturate(vis / 3), 2.2), c.z);
}
// a multisampled depth and its stencil in one plain texture, for a pass that reads them many times at each pixel: reading
// here and there in one of 8 samples took most of the time over Phoenix's roof pools
float2 flattened(float4 pos : SV_Position) : SV_Target { return float2(Raw(int2(pos.xy)), Marks(int2(pos.xy))); }
// for contact's marches, whether a pixel casts shadows and the view's z: far quicker to read here and there than a depth
// buffer of many samples
float2 depths(float4 pos : SV_Position) : SV_Target {
    return float2(more[0].w == 0 || Casts(pos.xy), View(pos.xy).z);
}
// contact shadows, after depths: short marches from the pixel up (more[0]) and away from its surface, spread over a cone. What one
// passes just behind shades it, more the nearer it is; what it is far behind only hides it from the eye
float2 contact(float4 pos : SV_Position) : SV_Target {
    static const int kRays = 4, kSteps = 8;
    static const float kReach = 0.3, kShade = 0.75, kFar = 40, kSpread = 0.9, kThick = 0.05, kEase = 0.12, kStepPixels = 4;
    float3 c = View(pos.xy), up = more[0].xyz;
    if (c.z > kFar || Character(pos.xy)) return float2(1, c.z);
    float3 n = Normal(pos.xy, c);
    float3 side = normalize(cross(up, abs(up.x) < 0.7 ? float3(1, 0, 0) : float3(0, 0, 1))), ahead = cross(side, up);
    int2 cell = int2(pos.xy) & 3;
    float turn = kDither[cell.y * 4 + cell.x] / 16, start = (kDither[cell.x * 4 + cell.y] + 0.5) / 16;
    float bias = 0.006 + 0.003 * c.z, thick = kThick + 0.01 * c.z, dark = 0;
    // no more steps than the reach spans pixels for
    int steps = clamp(int(kReach * vp.w / (2 * proj.y * c.z * kStepPixels)), 2, kSteps);
    for (int r = 0; r < kRays; r++) {
        float around = (r + turn) / kRays * 6.2831853;
        float3 way = normalize(up + n * 0.5 + (side * cos(around) + ahead * sin(around)) * kSpread);
        if (dot(way, n) < 0.15) continue;
        float most = 0;
        for (int i = 0; i < steps; i++) {
            float t = (i + start) / steps;
            float3 at = c + n * bias + way * (kReach * t);
            float2 px = ((at.xy / at.z / proj.xy + proj.zw) * float2(0.5, -0.5) + 0.5) * vp.zw + vp.xy;
            if (any(px < vp.xy) || any(px >= vp.xy + vp.zw)) break;
            float2 there = under.Load(int3(px, 0)).xy;
            float behind = at.z - there.y;
            if (there.x > 0 && behind > bias) most = max(most, (1 - t) * saturate(1 - (behind - thick) / kEase));
        }
        dark += most / kRays;
    }
    return float2(1 - kShade * dark * (1 - c.z / kFar), c.z);
}
// the passing lights (fog.w of them) over the scene, coloured by what they fall on; the game lights characters itself
float4 lights(float4 pos : SV_Position) : SV_Target {
    if (Character(pos.xy)) return 0;
    float3 c = View(pos.xy), n = Normal(pos.xy, c), sum = 0;
    for (int i = 0; i < int(fog.w); i++) {
        float3 to = more[i * 2].xyz - c;
        float far = saturate(dot(to, to) / (more[i * 2].w * more[i * 2].w));
        float facing = saturate(dot(n, to) / max(length(to), 1e-3));
        sum += more[i * 2 + 1].rgb * ((1 - far) * (1 - far) * (0.2 + 0.8 * facing));
    }
    float3 under = scene.Load(int3(pos.xy, 0)).rgb;
    float3 paint = under / (max(under.r, max(under.g, under.b)) + 0.2);
    float fogged = fog.z * saturate(fog.x * c.z + fog.y);
    return float4(sum * paint * (1 - fogged), 0);
}
// opt.zw: step; 5 taps average the 4 pixel dither, depth edges left out
float Smooth(float2 pos, out float z) {
    int2 p = int2(pos), lo = int2(vp.xy), hi = int2(vp.xy + vp.zw) - 1;
    z = under.Load(int3(p, 0)).y;
    float sum = 0, n = 0;
    for (int i = -2; i <= 2; i++) {
        float2 s = under.Load(int3(clamp(p + i * int2(opt.zw), lo, hi), 0)).xy;
        float w = (abs(i) == 2 ? 0.5 : 1) * saturate(2 - abs(s.y - z) / (z * 0.02));
        sum += s.x * w;
        n += w;
    }
    return sum / n;
}
float2 occlusion_blur(float4 pos : SV_Position) : SV_Target {
    float z, a = Smooth(pos.xy, z);
    return float2(a, z);
}
// fog: the game's, already blended over the scene, fades the occlusion out as it thickens
float4 occlusion_apply(float4 pos : SV_Position) : SV_Target {
    float z, a = Smooth(pos.xy, z);
    float fogged = fog.z * saturate(fog.x * z + fog.y);
    a = lerp(a, 1, fogged);
    if (a > 0.997) discard;  // a multisampled scene is slow to blend
    return float4(a.xxx, 1);
}
)";

// TAA's motion over a view of the scene: what the draws wrote, else its depth reprojected into last frame's view
// (TaaFrame::MotionConstants)
inline constexpr const char* kMotionHlsl = R"(
cbuffer P : register(b1) {
    row_major float4x4 reproject;  // this frame's view space to last frame's clip space
    float4 proj;  // 1 / the projection's x and y scale, its x and y centre
    float4 zp;    // view z from reversed depth d: x / (1 - d - y), or w / (d + z) when z is set (a w buffer)
    float4 vp;    // the view in pixels
    float4 jit;   // the jitter in pixels, then the target's size
};
Texture2D<float> depth : register(t0);
Texture2D<float4> drawn : register(t1);
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}
// in split screen, what was past the view's edge was another player's
float2 Kept(float2 px, float2 m) {
    float2 from = px + m * jit.zw;
    bool past = any(from < vp.xy) || any(from > vp.xy + vp.zw);
    return past && all(from >= 0) && all(from <= jit.zw) ? 2 : m;
}
// last frame's uv minus this one's; 2 where last frame's camera can't see it
float2 motion(float4 pos : SV_Position) : SV_Target {
    int3 p = int3(pos.xy, 0);
    float2 m = drawn.Load(p).xy;
    if (m.x < 16384) return Kept(pos.xy, m);
    float d = depth.Load(p);
    float z = zp.z != 0 ? zp.w / (d + zp.z) : zp.x / (1 - d - zp.y);
    // where the unjittered view drew this pixel's point
    float2 ndc = (pos.xy - jit.xy - vp.xy) / vp.zw * float2(2, -2) + float2(-1, 1);
    float4 last = mul(reproject, float4((ndc - proj.zw) * proj.xy * z, z, 1));
    if (last.w <= 0) return 2;
    return Kept(pos.xy, clamp((last.xy / last.w - ndc) * float2(0.5, -0.5) * vp.zw / jit.zw, -2, 2));
}
)";

// bloom: the scene past a brightness halved level by level, then each added to the one above it and the first to the
// scene. p0: the source's texel, the brightness it starts at, the share added; p1: the part of the source that is the
// view's, its corner and size in uv. Nothing is read past it, where another player's view may be
inline constexpr const char* kBloomHlsl = R"(
cbuffer P : register(b1) { float4 p0; float4 p1; };
Texture2D src : register(t0);
SamplerState ls : register(s0);
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
V vs(uint id : SV_VertexID) {
    V o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = p1.xy + o.uv * p1.zw;
    return o;
}
float3 tap(float2 uv, float x, float y) {
    float2 at = clamp(uv + float2(x, y) * p0.xy, p1.xy + p0.xy * 0.5, p1.xy + p1.zw - p0.xy * 0.5);
    return src.SampleLevel(ls, at, 0).rgb;
}
// Jimenez's 13 taps: five overlapping boxes, so small lights don't flicker as they move
float3 halved(float2 uv) {
    float3 inner = tap(uv, -1, -1) + tap(uv, 1, -1) + tap(uv, -1, 1) + tap(uv, 1, 1);
    float3 sides = tap(uv, 0, -2) + tap(uv, -2, 0) + tap(uv, 2, 0) + tap(uv, 0, 2);
    float3 corners = tap(uv, -2, -2) + tap(uv, 2, -2) + tap(uv, -2, 2) + tap(uv, 2, 2);
    return (inner + tap(uv, 0, 0)) * 0.125 + sides * 0.0625 + corners * 0.03125;
}
float4 bright(V i) : SV_Target {
    float3 c = halved(i.uv);
    float over = saturate((max(c.r, max(c.g, c.b)) - p0.z) / (1 - p0.z));
    return float4(c * over * over, 1);
}
float4 down(V i) : SV_Target { return float4(halved(i.uv), 1); }
float3 spread(float2 uv) {
    float3 sides = tap(uv, 0, -1) + tap(uv, -1, 0) + tap(uv, 1, 0) + tap(uv, 0, 1);
    float3 corners = tap(uv, -1, -1) + tap(uv, 1, -1) + tap(uv, -1, 1) + tap(uv, 1, 1);
    return (tap(uv, 0, 0) * 4 + sides * 2 + corners) / 16 * p0.w;
}
float4 up(V i) : SV_Target { return float4(spread(i.uv), 0); }
// levelled off, so a lamp's faint halo shows and a bright sky's doesn't wash the scene out
float4 glow(V i) : SV_Target {
    float3 c = spread(i.uv);
    return float4(c / (max(c.r, max(c.g, c.b)) + 0.1), 0) * 0.25;
}
)";

// TAA: the scene blended into its history where its motion carries it back, the history clipped to the scene around
// each pixel. p0.xy the jitter in uv, p0.z 1 when the history holds nothing; view: its first pixel and the one past its
// last. Nothing is read past it, where another player's view may be
inline constexpr const char* kTaaHlsl = R"(
cbuffer P : register(b1) { float4 p0; float4 view; };
Texture2D scene : register(t0);
Texture2D history : register(t1);
Texture2D<float2> motion : register(t2);
Texture2D<float4> drawn : register(t3);
SamplerState ls : register(s0);
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}
float3 ycocg(float3 c) {
    return float3(dot(c, float3(0.25, 0.5, 0.25)), dot(c, float3(0.5, 0, -0.5)), dot(c, float3(-0.25, 0.5, -0.25)));
}
float3 rgb(float3 c) { return float3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }
float2 Inside(float2 uv, float2 size) { return clamp(uv, (view.xy + 0.5) / size, (view.zw - 0.5) / size); }
// Catmull Rom from nine bilinear taps, so the history stays sharp as it moves
float3 history_at(float2 uv, float2 size) {
    float2 p = uv * size - 0.5;
    float2 f = frac(p);
    float2 c = (floor(p) + 0.5) / size;
    float2 w0 = f * (-0.5 + f * (1 - 0.5 * f));
    float2 w1 = 1 + f * f * (-2.5 + 1.5 * f);
    float2 w2 = f * (0.5 + f * (2 - 1.5 * f));
    float2 w3 = f * f * (-0.5 + 0.5 * f);
    float2 at[3] = {c - 1 / size, c + w2 / (w1 + w2) / size, c + 2 / size};
    float2 w[3] = {w0, w1 + w2, w3};
    float3 r = 0;
    for (int y = 0; y < 3; y++) {
        for (int x = 0; x < 3; x++) r += history.SampleLevel(ls, Inside(float2(at[x].x, at[y].y), size), 0).rgb * w[x].x * w[y].y;
    }
    return max(r, 0);
}
float4 taa(float4 pos : SV_Position) : SV_Target {
    int2 px = int2(pos.xy);
    float2 size;
    scene.GetDimensions(size.x, size.y);
    float2 uv = pos.xy / size;
    // alpha holds the game's own masks: the scene's, unjittered
    float alpha = scene.SampleLevel(ls, Inside(uv + p0.xy, size), 0).a;
    float3 c = ycocg(scene.Load(int3(px, 0)).rgb);
    float3 sum = 0;
    float3 sq = 0;
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            float3 n = ycocg(scene.Load(int3(clamp(px + int2(x, y), int2(view.xy), int2(view.zw) - 1), 0)).rgb);
            sum += n;
            sq += n * n;
        }
    }
    float2 mv = motion.Load(int3(px, 0));
    float2 last = uv + mv;
    if (p0.z > 0 || any(abs(mv) >= 2) || any(last < view.xy / size) || any(last > view.zw / size)) return float4(rgb(c), alpha);
    float3 mean = sum / 9;
    float3 spread = sqrt(max(sq / 9 - mean * mean, 0)) * 1.25 + 1e-5;
    float3 h = ycocg(history_at(last, size));
    float3 v = abs(h - mean) / spread;
    float out_by = max(v.x, max(v.y, v.z));
    if (out_by > 1) h = mean + (h - mean) / out_by;
    // weighted by inverse luma so bright specks don't flicker; a sprite's cover takes the history away, as it moves
    // with nothing the motion knows
    float keep = 1 - drawn.Load(int3(px, 0)).z;
    float wc = 0.1 / (1 + c.x);
    float wh = 0.9 * keep / (1 + h.x);
    return float4(rgb((c * wc + h * wh) / (wc + wh)), alpha);
}
)";

// AMD CAS around ffx_a.h and ffx_cas.h (cas_shader.h, CasHlsl): TAA's or FSR's frame sharpened, a pixel each, its
// alpha from alpha_src shifted by the jitter. view: the part of img drawn, as kTaaHlsl's
inline constexpr const char* kCasDefines = "#define A_GPU 1\n#define A_HLSL 1\n";
inline constexpr const char* kCasLoad = R"(
cbuffer P : register(b1) { uint4 const1; float4 alpha_shift; float4 view; };
Texture2D img : register(t0);
Texture2D alpha_src : register(t1);
SamplerState ls : register(s0);
AF3 CasLoad(ASU2 p) { return img.Load(int3(clamp(p, int2(view.xy), int2(view.zw) - 1), 0)).rgb; }
void CasInput(inout AF1 r, inout AF1 g, inout AF1 b) {}
)";
inline constexpr const char* kCasPass = R"(
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 unjittered(float4 pos) {
    float2 size, texels;
    img.GetDimensions(size.x, size.y);
    alpha_src.GetDimensions(texels.x, texels.y);
    float2 uv = clamp(pos.xy / size + alpha_shift.xy, view.xy / size + 0.5 / texels, view.zw / size - 0.5 / texels);
    return alpha_src.SampleLevel(ls, uv, 0);
}
float4 cas(float4 pos : SV_Position) : SV_Target {
    AF3 c;
    // sharpening alone reads no scaling constants
    CasFilter(c.r, c.g, c.b, AU2(pos.xy), AU4(0, 0, 0, 0), const1, true);
    return float4(c, unjittered(pos).a);
}
// the scene stretched over the output when FSR fails
float4 stretch(float4 pos : SV_Position) : SV_Target { return unjittered(pos); }
)";

}  // namespace gpu

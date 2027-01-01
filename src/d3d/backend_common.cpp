#include "d3d/backend_common.h"

#include <wrl/client.h>

#include <algorithm>
#include <bit>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <utility>

#include "app/app.h"
#include "common/aspect.h"
#include "common/options.h"
#include "common/photo_mode.h"
#include "core/diag.h"
#include "core/log.h"
#include "d3d/dynamic_lights.h"
#include "d3d/glass.h"
#include "d3d/late_vertices.h"
#include "d3d/gold.h"
#include "d3d/paint.h"
#include "d3d/sky.h"
#include "d3d/surfaces.h"
#include "d3d/tv_static.h"
#include "d3d/wall_light.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

using Microsoft::WRL::ComPtr;

namespace gpu {

namespace {

constexpr float kSdrWhiteUnit = 0.08f;  // Windows' SDR white level: 1000 is 80 nits

constexpr uint32_t kFmtD16 = 0x2C;     // D3DFMT_D16
constexpr uint32_t kFmtLinD16 = 0x30;  // D3DFMT_LIN_D16

// MemSig hashes a surface up to kSigWholeMax bytes whole, a bigger one as evenly spaced samples
constexpr uint32_t kSigWholeMax = 65536;
constexpr uint32_t kSigSamples = 64;
constexpr uint32_t kSigSampleBytes = 64;

constexpr uint32_t kCullCw = 0x900;          // D3DCULL_CW

// vertex shader cache key salts
constexpr uint64_t kDeclarationSalt = 0x10000;    // fixed function seed, above the 16 bit register mask
constexpr uint64_t kPretransformedSalt = 0x5A5A;  // screen space fixed function vertices, apart from untransformed
constexpr uint64_t kQuadSalt = 0xC3C30000;        // the QuadHlsl variant, apart from the plain shader
constexpr uint64_t kSpriteSalt = 0x3C3C0000;      // the SpriteSizeHlsl variant
constexpr uint64_t kMotionSalt = 0x3C3C00000000;  // the MotionVertexHlsl variant
constexpr uint64_t kFilmSalt = 0xF11A0000F11Aull;
constexpr uint64_t kGoldSalt = 0x601D0000601Dull;
constexpr uint64_t kGlassSalt = 0x61A5500061A55ull;
constexpr uint64_t kLensSalt = 0x1E45000001E45ull;
constexpr uint64_t kSkySalt = 0x5C1E0005C1E1ull;
constexpr uint64_t kLightsSalt = 0x11640000116400ull;
constexpr uint64_t kPaintSalt = 0x9A1270000009A127ull;
constexpr uint64_t kFadeSalt = 0xFADE00000000FADEull;
constexpr uint64_t kGlowSalt = 0x610A000000610Aull;
constexpr uint32_t kFormatYuy2 = 0x24;
constexpr uint64_t kSceneOutputSalt = 0xA5A50000;  // pixel shaders by SceneOutput

// a point sprite's program hands its point size to SpriteHlsl in tc3, whose coordinates the sprite makes
std::string SpriteSizeHlsl(std::string s) {
    const char* tc3 = "    o.tc3 = oT3;\n";
    size_t at = s.find(tc3);
    if (at == std::string::npos) {
        LOGE("renderer: a vertex shader no longer fits SpriteSizeHlsl");
        return s;
    }
    s.replace(at, std::strlen(tc3), "    o.tc3 = oPts;\n");
    return s;
}

// Reversed depth for every vertex shader: a w buffer's from the clip w alone, ext.x * (ext.y / w - 1), exact where
// z / w had already rounded away; a z buffer's 1 - z
const char* kReversedClipHlsl = R"(float ReversedClip(float z, float w) {
    if (ext.x != 0) return ext.x * (ext.y - (w + ext.z));
    return w - z - ext.z * w;
}
)";

bool InsertAfter(std::string& s, const char* at, const char* text) {
    size_t p = s.find(at);
    if (p == std::string::npos) return false;
    s.insert(p + std::strlen(at), text);
    return true;
}

bool OffsetsPolygons(const State& s, Topology topology) {
    return topology == Topology::Triangles && SimpleState(s, kMSolidOffsetEnable);
}

// polygon offset slopes are per console pixel, an upscaled target's pixels are smaller
float HostSlopeScale(const State& s, const TargetBase* ds) {
    return Bits(SimpleState(s, kMSlopeScale)) * (ds ? float(ds->h) / ds->gh : 1.0f);
}

constexpr uint32_t kStencilAlways = 0x207;    // D3DCMP_ALWAYS
constexpr uint32_t kStencilKeep = 0x1E00;     // D3DSTENCILOP_KEEP
constexpr uint32_t kStencilReplace = 0x1E01;  // D3DSTENCILOP_REPLACE

// alpha test off: compare always, in CmpFunc() minus 1 terms like the enabled test
constexpr float kAlphaTestAlways = 7.0f;

// D3DRS_FOGTABLEMODE values
constexpr uint32_t kFogTableNone = 0;
constexpr float kFogTableLinear = 3.0f;

constexpr float kGlowBoxTexels = 3.0f;  // console texels across the box each wide tap averages

void FillTexelConstants(int i, const TextureDesc& d, const StageInfo& stages, DrawConstants& c) {
    c.texsize[i][0] = float(d.width);
    c.texsize[i][1] = float(d.height);
    if (!stages.rt[i]) return;
    float k = stages.k[i];
    // a 3 console texel box per tap keeps the console chain's glow width and brightness
    if (stages.wide[i] > 0) {
        float n = std::ceil(kGlowBoxTexels * stages.wide[i] * 0.5f);
        c.spread[i][0] = kGlowBoxTexels / (n * float(d.width) * k);
        c.spread[i][1] = kGlowBoxTexels / (n * float(d.height) * k);
        c.spread[i][2] = n;
    }
}

void MatMul(const float* x, const float* y, float* o) {
    for (int r = 0; r < 4; r++) {
        for (int col = 0; col < 4; col++) {
            o[r * 4 + col] = x[r * 4] * y[col] + x[r * 4 + 1] * y[4 + col] + x[r * 4 + 2] * y[8 + col] +
                             x[r * 4 + 3] * y[12 + col];
        }
    }
}

// HLSL mul(row vector, matrix) with column major packing wants the transpose
void Transpose(const float* m, float* o) {
    for (int r = 0; r < 4; r++) {
        for (int col = 0; col < 4; col++) o[col * 4 + r] = m[r * 4 + col];
    }
}

void InverseTranspose3x3(const float* wv, float* n) {
    float det = wv[0] * (wv[5] * wv[10] - wv[6] * wv[9]) - wv[1] * (wv[4] * wv[10] - wv[6] * wv[8]) +
                wv[2] * (wv[4] * wv[9] - wv[5] * wv[8]);
    float id = det != 0 ? 1.0f / det : 0.0f;
    for (int r = 0; r < 3; r++) {
        for (int col = 0; col < 3; col++) {
            int r1 = (r + 1) % 3;
            int r2 = (r + 2) % 3;
            int c1 = (col + 1) % 3;
            int c2 = (col + 2) % 3;
            n[r * 4 + col] = (wv[r1 * 4 + c1] * wv[r2 * 4 + c2] - wv[r1 * 4 + c2] * wv[r2 * 4 + c1]) * id;
        }
    }
}

// D3DTRANSFORMSTATETYPE indices into s.transforms
constexpr size_t kTsView = 2;
constexpr size_t kTsProjection = 3;
constexpr size_t kTsTexture0 = 16;
constexpr size_t kTsWorld = 256;

// D3DLIGHT8 as floats: Type, Diffuse[4], Specular[4], Ambient[4], Position[3], Direction[3], Range, Falloff,
// Attenuation0 to 2, Theta, Phi
constexpr int kLightFloats = 26;
constexpr int kLightDiffuse = 1;
constexpr int kLightSpecular = 5;
constexpr int kLightAmbient = 9;
constexpr int kLightPosition = 13;
constexpr int kLightDirection = 16;
constexpr int kLightRange = 19;
constexpr int kLightFalloff = 20;
constexpr int kLightAttenuation0 = 21;
constexpr int kLightAttenuation1 = 22;
constexpr int kLightAttenuation2 = 23;
constexpr int kLightTheta = 24;
constexpr int kLightPhi = 25;

void LightToView(const std::array<uint32_t, kLightFloats>& l, const float* vm, float (&o)[7][4]) {
    float f[kLightFloats];
    std::memcpy(f, l.data(), sizeof(f));
    for (int j = 0; j < 4; j++) {
        o[0][j] = f[kLightDiffuse + j];
        o[1][j] = f[kLightSpecular + j];
        o[2][j] = f[kLightAmbient + j];
    }
    const float* pos = f + kLightPosition;
    const float* dir = f + kLightDirection;
    for (int j = 0; j < 3; j++) {
        o[3][j] = pos[0] * vm[j] + pos[1] * vm[4 + j] + pos[2] * vm[8 + j] + vm[12 + j];
        o[4][j] = dir[0] * vm[j] + dir[1] * vm[4 + j] + dir[2] * vm[8 + j];
    }
    o[3][3] = f[kLightRange];
    o[4][3] = f[kLightFalloff];
    o[5][0] = f[kLightAttenuation0];
    o[5][1] = f[kLightAttenuation1];
    o[5][2] = f[kLightAttenuation2];
    o[6][0] = std::cos(f[kLightTheta] * 0.5f);
    o[6][1] = std::cos(f[kLightPhi] * 0.5f);
}

// the projection's near and far clip w as D3DDevice_SetTransform finds them (0x1039C4)
WRange ProjectionWRange(const float* m) {
    float m33 = m[10];
    float m34 = m[11];
    float m43 = m[14];
    float m44 = m[15];
    if (m33 == m34 || m33 == 0) return {0, 1};
    return {m44 - m43 / m33 * m34, (m44 - m43) / (m33 - m34) * m34 + m44};
}

// NV097_SET_CLIP_MIN and MAX in buffer units, sent by D3DDevice_SetDepthClipPlanes (0x101180)
constexpr uint32_t kMClipMin = 0x394;
constexpr uint32_t kMClipMax = 0x398;
constexpr float kFallbackNear = 1.0f / 65536;  // of the far w, when no range is known

// CopyRects' guest lists: src_rects RECTs, dst_points POINTs, all int32
constexpr uint32_t kGuestRectBytes = 16;
constexpr uint32_t kRectLeft = 0;
constexpr uint32_t kRectTop = 4;
constexpr uint32_t kRectRight = 8;
constexpr uint32_t kRectBottom = 12;
constexpr uint32_t kGuestPointBytes = 8;
constexpr uint32_t kPointX = 0;
constexpr uint32_t kPointY = 4;

constexpr uint32_t kPointList = 1;   // D3DPT_POINTLIST
constexpr uint32_t kTopDisable = 1;  // the XDK's D3DTOP_DISABLE
constexpr int kSpriteStage = 3;

// Colour blind modes: Machado 2009 simulation at full severity, then Fidaner's daltonize, which moves the difference
// the eye loses into channels it still sees. Rows of protanopia, deuteranopia, tritanopia.
constexpr float kColourBlindSimulate[3][9] = {
    {0.152286f, 1.052583f, -0.204868f, 0.114503f, 0.786281f, 0.099216f, -0.003882f, -0.048116f, 1.051998f},
    {0.367322f, 0.860646f, -0.227968f, 0.280085f, 0.672501f, 0.047413f, -0.011820f, 0.042940f, 0.968881f},
    {1.255528f, -0.076749f, -0.178779f, -0.078411f, 0.930809f, 0.147602f, 0.004733f, 0.691367f, 0.303900f},
};
constexpr float kColourBlindShift[3][9] = {
    {0, 0, 0, 0.7f, 1, 0, 0.7f, 0, 1},
    {0, 0, 0, 0.7f, 1, 0, 0.7f, 0, 1},
    {1, 0, 0.7f, 0, 1, 0.7f, 0, 0, 0},
};

// shadow tests on reversed depth: r turned like the texels, the sampler keeps the console's test (StageSampler)
struct ReversedShadows : ShaderHooks {
    std::string Shadow() const override {
        return R"(float4 shadow(Texture2D<float> t, SamplerComparisonState s, float2 uv, float z, int fmt, float2 px, float2 size) {
    float mx = fmt == 2 ? 65535.0 : 16777215.0;
    return t.SampleCmpLevelZero(s, uv, 1 - clamp(z, 0, mx) / mx).xxxx;
}
)";
    }
};

// the viewport and the scissor's corners into the largest 16:9 box of the target, at side of its spare width
void FitWideBox(ViewRect& vp, LONG& x0, LONG& y0, LONG& x1, LONG& y1, float side) {
    float kx = game::WideBoxWidth();
    float ky = game::WideBoxHeight();
    vp.x = vp.w * (1 - kx) * side;
    vp.y = vp.h * (1 - ky) / 2;
    vp.w *= kx;
    vp.h *= ky;
    x0 = LONG(vp.x + float(x0) * kx);
    y0 = LONG(vp.y + float(y0) * ky);
    x1 = LONG(vp.x + float(x1) * kx);
    y1 = LONG(vp.y + float(y1) * ky);
}

}  // namespace

Perf g_perf;

double PerfMs(PerfClock::time_point t) {
    return std::chrono::duration<double, std::milli>(PerfClock::now() - t).count();
}

bool CaptureOn() { return logx::kVerbose; }

static Perf g_perf_was;  // at the frame before

// a frame far longer than the rest, and what it spent its time on
void LogHitch() {
    constexpr double kLong = 25;
    static PerfClock::time_point last = PerfClock::now();
    Perf& was = g_perf_was;
    double took = PerfMs(last);
    last = PerfClock::now();
    const Perf& p = g_perf;
    if (took > kLong) {
        LOGR("perf: a frame of %.0f ms: compile %.1f (%llu shaders), pipelines %.1f (%llu), pack images %.1f, "
             "textures %.1f (%llu), read-backs %.1f, GPU %.1f, swap %.1f",
             took, p.compile - was.compile, (unsigned long long)(p.shaders - was.shaders), p.pso - was.pso,
             (unsigned long long)(p.psos - was.psos), p.pack - was.pack, p.texup - was.texup,
             (unsigned long long)(p.texups - was.texups), p.sync - was.sync, p.wait - was.wait, p.swap - was.swap);
    }
    was = p;
}

void LogPerf() {
    LogHitch();
    static PerfClock::time_point perf_start = PerfClock::now();
    static uint64_t tsc_start = __rdtsc();
    static uint64_t perf_frames = 0;
    perf_frames++;
    double el = PerfMs(perf_start);
    if (el >= 1000.0) {
        Perf& p = g_perf;
        double n = double(perf_frames);
        double ms_per_tick = el / double(__rdtsc() - tsc_start);
        double draw = double(p.draw_ticks) * ms_per_tick;
        double host = draw + p.clear + p.copy + p.present + p.sync;
        LOGR("perf: %.1f fps %.2f ms/frame | host %.2f (draw %.2f: texture check %.2f, upload %.2f, compile %.2f; "
             "clear %.2f copy %.2f sync %.2f present %.2f [swap %.2f wait %.2f]) other %.2f",
             n * 1000.0 / el, el / n, host / n, draw / n, p.sig / n, p.texup / n,
             p.compile / n, p.clear / n, p.copy / n, p.sync / n, p.present / n, p.swap / n, p.wait / n,
             (el - host) / n);
        LOGR("perf: title thread per frame: recording %.2f ms, waiting %.2f ms (%.1f waits: read-back %.2f "
             "resource %.2f fence %.2f flush %.2f copy %.2f, next frame %.2f) | read-backs waited for: %.1f lock, "
             "%.1f NOOVERWRITE",
             g_perf_capture_ns.exchange(0) / n / 1e6, g_perf_wait_ns.exchange(0) / n / 1e6,
             g_perf_waits.exchange(0) / n, g_perf_wait_kind_ns[0].exchange(0) / n / 1e6,
             g_perf_wait_kind_ns[1].exchange(0) / n / 1e6, g_perf_wait_kind_ns[2].exchange(0) / n / 1e6,
             g_perf_wait_kind_ns[3].exchange(0) / n / 1e6, g_perf_wait_kind_ns[4].exchange(0) / n / 1e6,
             g_perf_wait_kind_ns[5].exchange(0) / n / 1e6, g_perf_sync_block.exchange(0) / n,
             g_perf_sync_late.exchange(0) / n);
        LOGR("perf: per frame %.0f draws (%.0f raw) %.0fk verts %.1f MB upload %.1f overflow | %.0f checks %.2f MB "
             "hashed | %.1f tex uploads %.2f MB, %.1f new tex, %.1f new targets, %.1f target uploads, %.1f shrinks, "
             "%.1f read-backs %.1f late | %llu shaders %llu psos this second",
             p.draws / n, p.raw / n, p.verts / n / 1000.0, p.upload / n / 1048576.0, p.overflow / n, p.sigs / n,
             p.sig_bytes / n / 1048576.0, p.texups / n, p.texup_bytes / n / 1048576.0, p.newtex / n,
             p.targets / n, p.rtups / n, p.shrinks / n, p.syncs / n, p.lates / n,
             (unsigned long long)p.shaders, (unsigned long long)p.psos);
        g_perf = g_perf_was = Perf{};
        perf_start = PerfClock::now();
        tsc_start = __rdtsc();
        perf_frames = 0;
    }
}

float Bits(uint32_t v) {
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

void Color(uint32_t argb, float* o) {
    o[0] = ((argb >> 16) & 255) / 255.0f;
    o[1] = ((argb >> 8) & 255) / 255.0f;
    o[2] = (argb & 255) / 255.0f;
    o[3] = (argb >> 24) / 255.0f;
}

uint32_t CmpFunc(uint32_t v) {
    uint32_t n = v >= 0x200 && v <= 0x207 ? v - 0x200 : 7;
    return n + 1;
}

DXGI_FORMAT HostFormat(Host h) {
    switch (h) {
        case Host::BC1: return DXGI_FORMAT_BC1_UNORM;
        case Host::BC2: return DXGI_FORMAT_BC2_UNORM;
        case Host::BC3: return DXGI_FORMAT_BC3_UNORM;
        case Host::R32F: return DXGI_FORMAT_R32_FLOAT;
        default: return DXGI_FORMAT_B8G8R8A8_UNORM;
    }
}

// TexInfo::shadow of a depth texture
uint8_t ShadowDepthKind(uint32_t format) { return format == kFmtD16 || format == kFmtLinD16 ? 2 : 1; }

// bytes per row of a 32 bit surface in guest memory, rounded to 64
uint32_t GuestPitch(uint32_t width) { return (width * 4 + 63) & ~63u; }

uint32_t SimpleState(const State& s, uint32_t method) {
    return s.simple[method >> 2];
}

TexKind TextureKind(const TextureDesc& d) {
    if (d.cube) return kTexCube;
    if (d.depth > 1) return kTex3D;
    return kTex2D;
}

// a P8 texture is decoded with the stage's palette: 256 colours, fewer by the size code in the top two bits
void ReadStagePalette(const State& s, int stage, const TextureDesc& d, StagePalette& palette) {
    constexpr uint32_t kFmtP8 = 0x0B;          // D3DFMT_P8
    constexpr uint32_t kPaletteCommon = 0;     // D3DPalette: Common, its top two bits the size code
    constexpr uint32_t kPaletteData = 4;       // D3DPalette: Data, physical address of the colours
    constexpr uint32_t kPaletteSizeShift = 30;
    if (d.format != kFmtP8 || !s.palettes[size_t(stage)]) return;
    uint32_t header = s.palettes[size_t(stage)];
    palette.va = mem::VirtualFromPhysical(kernel::R32(header + kPaletteData));
    uint32_t size_code = kernel::R32(header + kPaletteCommon) >> kPaletteSizeShift;
    size_t bytes = (std::size(palette.colours) >> size_code) * sizeof(uint32_t);
    std::memcpy(palette.colours, kernel::HostPtr(palette.va), bytes);
    palette.hash = Hash(palette.colours, sizeof(palette.colours));
}

uint64_t MemSig(uint32_t data, uint32_t total) {
    const uint8_t* p = static_cast<const uint8_t*>(kernel::HostPtr(data));
    uint64_t sig = Hash(&total, sizeof(total));
    g_perf.sigs++;
    g_perf.sig_bytes += total <= kSigWholeMax ? total : kSigSamples * kSigSampleBytes;
    if (total <= kSigWholeMax) return Hash(p, total, sig);
    for (uint32_t i = 0; i < kSigSamples; i++) {
        const uint8_t* sample = p + uint64_t(total - kSigSampleBytes) * i / (kSigSamples - 1);
        sig = Hash(sample, kSigSampleBytes, sig);
    }
    return sig;
}

// MemSig samples a big surface and misses small writes (XFONT text): after a Sync every byte is compared
bool Changed(const TargetBase& t) {
    if (t.drawn || t.read.empty()) return false;
    uint32_t row = t.gw * 4;
    uint32_t pitch = GuestPitch(t.gw);
    const uint8_t* p = static_cast<const uint8_t*>(kernel::HostPtr(t.data));
    for (uint32_t y = 0; y < t.gh; y++) {
        if (std::memcmp(p + size_t(y) * pitch, &t.read[size_t(y) * row], row)) return true;
    }
    return false;
}

// a lock alone proves nothing, reads lock too: only changed bytes mean the CPU wrote it
bool LatchCpuWrite(TargetBase& t) {
    uint64_t e = DirtyEpoch(t.data);
    if (e <= t.epoch) return false;
    t.epoch = e;
    uint64_t sig = MemSig(t.data, t.bytes);
    if (sig == t.sig && !Changed(t)) return false;
    t.sig = sig;
    return true;
}

// the pixels the CPU changed since the last Sync, opaque, the rest 0; t.read takes them
std::vector<uint8_t> LatchCpuChanges(TargetBase& t) {
    std::vector<uint8_t> px(t.read.size(), 0);
    uint32_t guest_pitch = GuestPitch(t.gw);
    const uint8_t* guest = static_cast<const uint8_t*>(kernel::HostPtr(t.data));
    for (uint32_t y = 0; y < t.gh; y++) {
        for (uint32_t x = 0; x < t.gw; x++) {
            const uint8_t* c = guest + size_t(y) * guest_pitch + x * 4;
            size_t i = (size_t(y) * t.gw + x) * 4;
            if (!std::memcmp(c, &t.read[i], 4)) continue;
            std::memcpy(&t.read[i], c, 4);
            std::memcpy(&px[i], c, 3);
            px[i + 3] = 255;
        }
    }
    return px;
}

// targets_ key of a surface's colour or depth target
uint64_t TargetMapKey(uint32_t data, bool depth) { return uint64_t(data) << 1 | (depth ? 1 : 0); }

// a guest rect scaled to the target and clamped to it
RECT ScaledRect(const TargetBase& t, int x0, int y0, int x1, int y1) {
    float sx = float(t.w) / t.gw;
    float sy = float(t.h) / t.gh;
    return {std::clamp<LONG>(LONG(x0 * sx), 0, t.w), std::clamp<LONG>(LONG(y0 * sy), 0, t.h),
            std::clamp<LONG>(LONG(x1 * sx), 0, t.w), std::clamp<LONG>(LONG(y1 * sy), 0, t.h)};
}

// the viewport in the target's pixels, clamped to it
RECT ScaledViewportRect(const Viewport& v, const TargetBase& rt) {
    float sx = float(rt.w) / float(rt.gw);
    float sy = float(rt.h) / float(rt.gh);
    LONG w = LONG(rt.w);
    LONG h = LONG(rt.h);
    LONG x0 = std::clamp<LONG>(LONG(v.x * sx), 0, w);
    LONG y0 = std::clamp<LONG>(LONG(v.y * sy), 0, h);
    LONG x1 = std::clamp<LONG>(LONG((v.x + v.w) * sx), 0, w);
    LONG y1 = std::clamp<LONG>(LONG((v.y + v.h) * sy), 0, h);
    return {x0, y0, x1, y1};
}

RECT BloomPart(const RECT& view, int level) {
    if (level < 0) return view;
    return {0, 0, LONG(BloomSide(uint32_t(view.right - view.left), level)),
            LONG(BloomSide(uint32_t(view.bottom - view.top), level))};
}

std::array<float, kBloomConstants> BloomConstants(const RECT& view, uint32_t w, uint32_t h, int from, float share) {
    RECT part = BloomPart(view, from);
    float x = 1.0f / float(BloomSide(w, from)), y = 1.0f / float(BloomSide(h, from));
    return {x, y, kBloomFrom, share, float(part.left) * x, float(part.top) * y,
            float(part.right - part.left) * x, float(part.bottom - part.top) * y};
}

void SceneViews::Add(uint32_t id, const Viewport& v) {
    for (auto& [known, viewport] : views_) {
        if (known != id) continue;
        viewport = v;
        return;
    }
    views_.emplace_back(id, v);
}

std::vector<RECT> SceneViews::In(const TargetBase& rt) const {
    auto holds = [](const RECT& a, const RECT& b) {
        return a.left <= b.left && a.top <= b.top && a.right >= b.right && a.bottom >= b.bottom;
    };
    std::vector<RECT> out;
    for (const auto& [id, viewport] : views_) {
        RECT r = ScaledViewportRect(viewport, rt);
        if (r.right <= r.left || r.bottom <= r.top) continue;
        if (std::ranges::any_of(out, [&](const RECT& o) { return holds(o, r); })) continue;
        std::erase_if(out, [&](const RECT& o) { return holds(r, o); });
        out.push_back(r);
    }
    return out;
}

std::vector<RECT> SceneViews::Covering(const TargetBase& rt) const {
    std::vector<RECT> out = In(rt);
    uint64_t covered = 0;
    for (const RECT& r : out) covered += uint64_t(r.right - r.left) * uint64_t(r.bottom - r.top);
    if (covered < uint64_t(rt.w) * rt.h) out.insert(out.begin(), RECT{0, 0, LONG(rt.w), LONG(rt.h)});
    return out;
}

std::array<float, 8> SmaaConstants(const RECT& view, uint32_t w, uint32_t h) {
    float x = 1.0f / float(w), y = 1.0f / float(h);
    return {x, y, float(w), float(h), (float(view.left) + 0.5f) * x, (float(view.top) + 0.5f) * y,
            (float(view.right) - 0.5f) * x, (float(view.bottom) - 0.5f) * y};
}

std::array<float, kTaaConstants> TaaConstants(const float jitter[2], const TargetBase& rt, bool reset, const RECT& view) {
    return {jitter[0] / float(rt.w), jitter[1] / float(rt.h), reset ? 1.0f : 0.0f, 0,
            float(view.left), float(view.top), float(view.right), float(view.bottom)};
}

RECT VisionRect(const uint8_t* vision, const TargetBase& rt) {
    Vision p;
    std::memcpy(&p, vision, sizeof(p));
    Viewport v{};
    v.x = decltype(v.x)(p.x);
    v.y = decltype(v.y)(p.y);
    v.w = decltype(v.w)(p.w);
    v.h = decltype(v.h)(p.h);
    return ScaledViewportRect(v, rt);
}

std::array<float, 12> VisionRows(const uint8_t* vision, const RECT& r, const TargetBase& rt) {
    Vision p;
    std::memcpy(&p, vision, sizeof(p));
    float w = float(r.right - r.left), h = float(r.bottom - r.top);
    return {p.seconds, p.turn, p.pitch, p.kind, float(r.left) / float(rt.w), float(r.top) / float(rt.h),
            w / float(rt.w), h / float(rt.h), w / h, h};
}

ViewRect ViewportScissorRect(const State& s, uint32_t gw, uint32_t gh, float w, float h, bool wide, float side) {
    ViewRect vp{0, 0, w, h, {}};
    float sx = w / gw;
    float sy = h / gh;
    LONG x0 = LONG(s.viewport.x * sx);
    LONG y0 = LONG(s.viewport.y * sy);
    LONG x1 = LONG((s.viewport.x + s.viewport.w) * sx);
    LONG y1 = LONG((s.viewport.y + s.viewport.h) * sy);
    if (s.scissor_count) {
        x0 = std::max(x0, LONG(s.scissors[0] * sx));
        y0 = std::max(y0, LONG(s.scissors[1] * sy));
        x1 = std::min(x1, LONG(s.scissors[2] * sx));
        y1 = std::min(y1, LONG(s.scissors[3] * sy));
    }
    if (wide) FitWideBox(vp, x0, y0, x1, y1, side);
    vp.scissor = {std::clamp<LONG>(x0, 0, LONG(w)), std::clamp<LONG>(y0, 0, LONG(h)), std::clamp<LONG>(x1, 0, LONG(w)),
                  std::clamp<LONG>(y1, 0, LONG(h))};
    return vp;
}

GuestExtent ScreenshotSize(uint32_t w, uint32_t h) {
    float aspect = game::OutputAspect();
    float shown = std::min(float(w), float(h) * aspect);
    return {std::max(uint32_t(std::lround(shown)), 1u), std::max(uint32_t(std::lround(shown / aspect)), 1u)};
}

// the films are the one thing the game draws from YUY2
bool ReadsFilm(const State& s) {
    TextureDesc d;
    return s.textures[0] && Describe(s.textures[0], d) && d.format == kFormatYuy2 && d.width > 1 && d.height > 1;
}

DrawShaders ClassifyShaders(const State& s, const Assembled& a, uint32_t count) {
    DrawShaders sh;
    // a shader made from a declaration alone (no program) is the fixed function pipeline on those inputs
    sh.prog = (s.vs_handle & 1) && s.vs && !s.vs->program.empty();
    // up to a quad with no depth test: it may be a pass over the whole target, see QuadHlsl; points never are
    bool points = a.topology == Topology::Points;
    sh.quad = count <= kQuadVertices && !s.rs[kRsZEnable] && !points;
    sh.fixed_transform = !sh.prog && !a.pretransformed;
    sh.sprite = points && sh.prog && s.rs[kRsPointSpriteEnable];
    if (!sh.prog) sh.fk = MakeFixedKey(s);
    sh.film = game::Opt().sharp_movies && ReadsFilm(s);
    return sh;
}

// the program's hash is cached in the guest shader object
void EnsureProgramHash(const State& s) {
    if (!s.vs->hash) s.vs->hash = Hash(s.vs->program.data(), s.vs->program.size() * 4) | 1;
}

uint64_t VertexKey(const State& s, const Assembled& a, const DrawShaders& sh) {
    uint64_t seed = sh.prog ? s.vs->hash ^ a.regs : Hash(&s.vs_handle, 4, a.regs | kDeclarationSalt);
    uint64_t vkey = Hash(&a.decode, 8, seed);
    if (!sh.prog && a.pretransformed) vkey ^= kPretransformedSalt;
    if (sh.quad) vkey ^= kQuadSalt;
    if (sh.sprite) vkey ^= kSpriteSalt;
    if (sh.output == SceneOutput::Motion) vkey ^= kMotionSalt;
    if (sh.metal || sh.lens) vkey ^= kGoldSalt;
    if (sh.sky) vkey ^= kSkySalt * (sky::Sunset(sh.sky) ? 3 : sky::Island(sh.sky) ? 5 : 1);
    if (sh.lights) vkey ^= kLightsSalt;
    if (sh.paint == paint::kWallLight) vkey ^= paint::kWallLight * kPaintSalt;
    if (!sh.prog) vkey = Hash(&sh.fk, sizeof(sh.fk), vkey);
    return vkey;
}

namespace {

std::string VertexHlslOf(const std::vector<uint32_t>& program, uint16_t regs, bool pretransformed, uint64_t decode,
                         const DrawShaders& sh) {
    if (sh.prog) {
        std::string src = VertexProgramHlsl(program, regs, decode);
        if (sh.metal || sh.lens) src = gold::VertexHlsl(std::move(src));
        if (sh.sky) src = sky::VertexHlsl(std::move(src), sh.sky);
        if (sh.lights) src = lights::VertexHlsl(std::move(src), sh.lights);
        if (sh.paint == paint::kWallLight) src = wall_light::VertexHlsl(std::move(src));
        if (sh.output == SceneOutput::Motion) return MotionVertexHlsl(std::move(src));
        return sh.sprite ? SpriteSizeHlsl(std::move(src)) : src;
    }
    std::string src = FixedVertexHlsl(regs, pretransformed, decode, sh.fk);
    return sh.sky && !pretransformed ? sky::VertexHlsl(std::move(src), sh.sky) : src;  // a screen with static (tv_static.h)
}

std::string DrawVertexHlslOf(const std::vector<uint32_t>& program, uint16_t regs, bool pretransformed, uint64_t decode,
                             const DrawShaders& sh) {
    std::string src = InsertReversedClip(VertexHlslOf(program, regs, pretransformed, decode, sh));
    return sh.quad ? QuadHlsl(std::move(src)) : src;
}

// a recipe: this, then a vertex program's words
constexpr uint32_t kRecipeVersion = 1;  // raised when this changes, and the one after with it
constexpr uint32_t kFixedKindsVersion = 2;
struct RecipeHead {
    uint32_t version;
    uint32_t vertex;
    uint32_t flags;  // prog, quad, fixed_transform, sprite, glass, film, pretransformed
    uint32_t metal, paint, lens, sky, lights, fade, glow, soft, output;
    uint32_t regs, words;
    uint64_t decode;
    FixedKey fk;
    PixelKey pk;
};

// Metal, lens and sky hold a surfaces::Kind in their low byte. Those from TiledGround on had other numbers in builds
// before they were fixed, when new kinds came in between: a recipe with one has a version of its own, and one of
// version 1 is not read, as its shader would be made for another kind.
uint32_t VersionOf(const RecipeHead& h) {
    auto moved = [](uint32_t part) { return (part & 0xFF) >= uint32_t(surfaces::Kind::TiledGround); };
    return moved(h.metal) || moved(h.lens) || moved(h.sky) ? kFixedKindsVersion : kRecipeVersion;
}

// the recipe's head, or a template's after its own; false for one this build can't read
bool ReadHead(const uint8_t* recipe, size_t size, RecipeHead& h) {
    if (size < sizeof(h)) return false;
    std::memcpy(&h, recipe, sizeof(h));
    return h.version == VersionOf(h) && size == sizeof(h) + size_t(h.words) * 4;
}

std::vector<uint8_t> Recipe(const DrawShaders& sh, bool vertex, const std::vector<uint32_t>* program, uint16_t regs,
                            bool pretransformed, uint64_t decode, const PixelKey* pk) {
    RecipeHead h;
    std::memset(&h, 0, sizeof(h));
    h.vertex = vertex;
    h.flags = uint32_t(sh.prog) | uint32_t(sh.quad) << 1 | uint32_t(sh.fixed_transform) << 2 |
              uint32_t(sh.sprite) << 3 | uint32_t(sh.glass) << 4 | uint32_t(sh.film) << 5 |
              uint32_t(pretransformed) << 6;
    h.metal = sh.metal, h.paint = sh.paint, h.lens = sh.lens, h.sky = sh.sky, h.lights = sh.lights;
    h.fade = sh.fade, h.glow = uint32_t(sh.glow), h.soft = sh.soft, h.output = uint32_t(sh.output);
    h.regs = regs, h.decode = decode, h.fk = sh.fk;
    h.version = VersionOf(h);
    if (pk) h.pk = *pk;
    size_t words = program && vertex && sh.prog ? program->size() : 0;
    h.words = uint32_t(words);
    std::vector<uint8_t> out(sizeof(h) + words * 4);
    std::memcpy(out.data(), &h, sizeof(h));
    if (words) std::memcpy(out.data() + sizeof(h), program->data(), words * 4);
    return out;
}

}  // namespace

std::string VertexHlsl(const State& s, const Assembled& a, const DrawShaders& sh) {
    static const std::vector<uint32_t> none;
    return VertexHlslOf(sh.prog ? s.vs->program : none, a.regs, a.pretransformed, a.decode, sh);
}

std::string DrawVertexHlsl(const State& s, const Assembled& a, const DrawShaders& sh) {
    static const std::vector<uint32_t> none;
    return DrawVertexHlslOf(sh.prog ? s.vs->program : none, a.regs, a.pretransformed, a.decode, sh);
}

std::vector<uint8_t> VertexRecipe(const State& s, const Assembled& a, const DrawShaders& sh) {
    return Recipe(sh, true, sh.prog ? &s.vs->program : nullptr, a.regs, a.pretransformed, a.decode, nullptr);
}

std::vector<uint8_t> PixelRecipe(const PixelKey& pk, const DrawShaders& sh) {
    return Recipe(sh, false, nullptr, 0, false, 0, &pk);
}

bool RecipeHlsl(const uint8_t* recipe, size_t size, std::string& src, bool& vertex) {
    RecipeHead h;
    if (!ReadHead(recipe, size, h)) return false;
    DrawShaders sh;
    sh.prog = h.flags & 1, sh.quad = h.flags >> 1 & 1, sh.fixed_transform = h.flags >> 2 & 1;
    sh.sprite = h.flags >> 3 & 1, sh.glass = h.flags >> 4 & 1, sh.film = h.flags >> 5 & 1;
    sh.metal = h.metal, sh.paint = h.paint, sh.lens = h.lens, sh.sky = h.sky, sh.lights = h.lights;
    sh.fade = h.fade, sh.glow = GlowKind(h.glow), sh.soft = h.soft, sh.output = SceneOutput(h.output);
    sh.fk = h.fk;
    vertex = h.vertex != 0;
    if (!vertex) {
        src = DrawPixelHlsl(h.pk, sh);
        return true;
    }
    std::vector<uint32_t> program(h.words);
    if (h.words) std::memcpy(program.data(), recipe + sizeof(h), size_t(h.words) * 4);
    if (sh.prog && program.empty()) return false;
    src = DrawVertexHlslOf(program, uint16_t(h.regs), h.flags >> 6 & 1, h.decode, sh);
    return true;
}

namespace {

// the PixelKey fields MakePixelKey copies from the definition, in one order for both
constexpr size_t kCombinerWords = 8 * 4 + 6;
void CombinersOfKey(const PixelKey& k, uint32_t (&w)[kCombinerWords]) {
    for (int i = 0; i < 8; i++) w[i] = k.a_in[i], w[8 + i] = k.a_out[i], w[16 + i] = k.rgb_in[i], w[24 + i] = k.rgb_out[i];
    w[32] = k.count, w[33] = k.final_abcd, w[34] = k.final_efg, w[35] = k.dot_mapping, w[36] = k.input_texture;
    w[37] = k.compare_mode;
}
// D3DPIXELSHADERDEF dwords as MakePixelKey reads them
void CombinersOfDef(const uint32_t* d, uint32_t (&w)[kCombinerWords]) {
    for (int i = 0; i < 8; i++) w[i] = d[i], w[8 + i] = d[26 + i], w[16 + i] = d[34 + i], w[24 + i] = d[45 + i];
    w[32] = d[53], w[33] = d[8], w[34] = d[9], w[35] = d[55], w[36] = d[56], w[37] = d[42];
}
void SetCombiners(PixelKey& k, const uint32_t (&w)[kCombinerWords]) {
    for (int i = 0; i < 8; i++) k.a_in[i] = w[i], k.a_out[i] = w[8 + i], k.rgb_in[i] = w[16 + i], k.rgb_out[i] = w[24 + i];
    k.count = w[32], k.final_abcd = w[33], k.final_efg = w[34], k.dot_mapping = w[35], k.input_texture = w[36];
    k.compare_mode = w[37];
}

// a template: this, then the recipe without its program's words and with its combiners zeroed
struct TemplateHead {
    uint32_t kind;  // TemplateFrom
    uint32_t pad;
    uint64_t from;
};

}  // namespace

bool ReadsRecipe(const uint8_t* recipe, size_t size) {
    RecipeHead h;
    return ReadHead(recipe, size, h);
}

bool ReadsTemplate(const uint8_t* tmpl, size_t size) {
    return size > sizeof(TemplateHead) && ReadsRecipe(tmpl + sizeof(TemplateHead), size - sizeof(TemplateHead));
}

uint64_t ProgramHash(const uint32_t* words, size_t count) { return Hash(words, count * 4, 0x50524F47); }

uint64_t CombinersHash(const uint32_t* def) {
    uint32_t w[kCombinerWords];
    CombinersOfDef(def, w);
    return Hash(w, sizeof(w), 0x434F4D42);
}

std::vector<uint8_t> RecipeTemplate(const uint8_t* recipe, size_t size, TemplateFrom& kind, uint64_t& from) {
    RecipeHead h;
    if (!ReadHead(recipe, size, h)) return {};
    kind = TemplateFrom::Nothing;
    from = 0;
    if (h.vertex && h.words) {
        kind = TemplateFrom::Program;
        from = ProgramHash(reinterpret_cast<const uint32_t*>(recipe + sizeof(h)), h.words);
        h.words = 0;
    } else if (!h.vertex && h.pk.programmable) {
        uint32_t w[kCombinerWords];
        CombinersOfKey(h.pk, w);
        kind = TemplateFrom::Combiners;
        from = Hash(w, sizeof(w), 0x434F4D42);
        std::memset(w, 0, sizeof(w));
        SetCombiners(h.pk, w);
    }
    TemplateHead t{uint32_t(kind), 0, from};
    std::vector<uint8_t> out(sizeof(t) + sizeof(h));
    std::memcpy(out.data(), &t, sizeof(t));
    std::memcpy(out.data() + sizeof(t), &h, sizeof(h));
    return out;
}

bool FillTemplate(const uint8_t* tmpl, size_t size, const std::vector<uint32_t>* program, const uint32_t* def,
                  bool outputs, std::vector<uint8_t>& recipe) {
    TemplateHead t;
    RecipeHead h;
    if (!ReadsTemplate(tmpl, size)) return false;
    std::memcpy(&t, tmpl, sizeof(t));
    std::memcpy(&h, tmpl + sizeof(t), sizeof(h));
    if (!outputs) h.output = uint32_t(SceneOutput::None);
    size_t words = 0;
    if (TemplateFrom(t.kind) == TemplateFrom::Program) {
        if (!program || program->empty()) return false;
        words = program->size();
        h.words = uint32_t(words);
    } else if (TemplateFrom(t.kind) == TemplateFrom::Combiners) {
        if (!def) return false;
        uint32_t w[kCombinerWords];
        CombinersOfDef(def, w);
        SetCombiners(h.pk, w);
    }
    recipe.resize(sizeof(h) + words * 4);
    std::memcpy(recipe.data(), &h, sizeof(h));
    if (words) std::memcpy(recipe.data() + sizeof(h), program->data(), words * 4);
    return true;
}

// A film's picture enlarged as 007 Nightfire Remastered does (third_party/nightfire_remastered/LICENSE), in the draw
// itself: Lanczos 2 over 4x4 texels kept within the nearest 2x2's range, so hard edges don't ring, then contrast
// adaptive sharpening as AMD's RCAS, each pixel pushed from its four neighbours as far as their range allows.
constexpr char kFilmTapHlsl[] = R"(float lanczos2(float x) {
    x = abs(x);
    if (x < 1e-4) return 1;
    if (x >= 2) return 0;
    float a = 3.14159265 * x;
    return 2 * sin(a) * sin(a * 0.5) / (a * a);
}
float3 filmup(Texture2D t, float2 uv, float2 size) {
    float2 pos = uv * size - 0.5;
    float2 base = floor(pos);
    float2 f = pos - base;
    float3 sum = 0;
    float3 mn = 1e9;
    float3 mx = -1e9;
    float ws = 0;
    [unroll] for (int y = -1; y <= 2; y++) {
        float wy = lanczos2(y - f.y);
        [unroll] for (int x = -1; x <= 2; x++) {
            float3 c = t.Load(int3(clamp(base + float2(x, y), 0, size - 1), 0)).rgb;
            float w = lanczos2(x - f.x) * wy;
            sum += c * w;
            ws += w;
            if (x >= 0 && x <= 1 && y >= 0 && y <= 1) {
                mn = min(mn, c);
                mx = max(mx, c);
            }
        }
    }
    return clamp(sum / ws, mn, mx);
}
float4 filmtap(Texture2D t, SamplerState s, float2 uv) {
    float2 size;
    t.GetDimensions(size.x, size.y);
    float2 dx = ddx(uv);
    float2 dy = ddy(uv);
    float4 plain = t.Sample(s, uv);
    float3 e = filmup(t, uv, size);
    if (max(length(dx * size), length(dy * size)) >= 1) return plain;  // not enlarged
    float3 b = filmup(t, uv - dy, size);
    float3 h = filmup(t, uv + dy, size);
    float3 l = filmup(t, uv - dx, size);
    float3 r = filmup(t, uv + dx, size);
    float3 mn = min(min(b, h), min(l, r));
    float3 mx = max(max(b, h), max(l, r));
    float3 hit_min = mn / (4 * mx + 1e-4);
    float3 hit_max = (1 - mx) / (4 * mn - 4 - 1e-4);
    float3 lobes = max(-hit_min, hit_max);
    float lobe = max(-0.1875, min(max(lobes.r, max(lobes.g, lobes.b)), 0)) * 0.8;
    return float4(saturate((lobe * (b + h + l + r) + e) / (4 * lobe + 1)), plain.a);
}
)";

std::string FilmHlsl(std::string s) {
    constexpr std::string_view kTap = "tex0.Sample(smp0, ";
    constexpr std::string_view kFilmTap = "filmtap(tex0, smp0, ";
    size_t at = s.find(kTap);
    if (at == std::string::npos) return s;
    s.replace(at, kTap.size(), kFilmTap);
    s.insert(s.find("float4 main(VOut i, bool front"), kFilmTapHlsl);
    return s;
}

// a render target's reads move as many console pixels across as down, which on a widened target is more host pixels
static std::string WideTargetShift(std::string s) {
    for (int i = 0; i < 4; i++) {
        std::string stage = std::to_string(i);
        std::string shift = " + rtshift[" + stage + "] * (";
        std::string across = "spread[" + stage + "].w * ";
        for (size_t at = s.find(shift + "ddx("); at != std::string::npos; at = s.find(shift + "ddx(", at)) {
            s.insert(at + shift.size(), across);
        }
    }
    return s;
}

// a thing far off coming into view, d3d::FadeDraws: of each four by four pixels, the share in the fade (ext.w, from
// FillDepthConstants), spread evenly. The share is a constant, not written into the shader: a car coming nearer goes
// through all the steps in a second or two, and a shader for each step of each of its parts stopped the game a moment
// each frame, a few seconds of slowdown at the start of Enemies Vanquished on a first play.
std::string FadeHlsl(std::string s) {
    constexpr const char* kMain = "float4 main(VOut i, bool front : SV_IsFrontFace) : SV_Target {\n";
    size_t at = s.find(kMain);
    if (at == std::string::npos) return s;
    s.insert(at + std::strlen(kMain), "    {\n"
        "        static const uint kBayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};\n"
        "        uint2 p = uint2(i.pos.xy) & 3;\n"
        "        if (kBayer[p.y * 4 + p.x] >= uint(ext.w)) discard;\n"
        "    }\n");
    return s;
}

// The fire's sprites fade by how far behind them the scene is, from the depth on kSoftStage. ReversedClip's depth is
// x (far - w) / w for a w buffer (ext.x the x), near enough near / w for a z buffer (ext.x 0): either way w goes as
// 1 / (d + ext.x), so the scene's w over the sprite's is (fd + ext.x) / (sd + ext.x). The gap is a share of the
// sprite's distance, which keeps far fire as soft as near.
constexpr const char* kSoftFireHlsl = R"({
    float sd = SOFT_LOAD, fd = i.pos.z;
    outc *= saturate(((fd + ext.x) / max(sd + ext.x, 1e-7) - 1) / 0.07);
}
)";

std::string SoftHlsl(std::string s, bool ms) {
    size_t at = s.find("float4 outc = ");
    constexpr std::string_view kStage3 = "Texture2D tex3 : register(t3);";
    size_t decl = s.find(kStage3);
    // stage 3 declared and read by nothing else
    bool fits = at != std::string::npos && decl != std::string::npos && s.find("tex3", decl + kStage3.size()) == std::string::npos;
    if (fits) {
        s.replace(decl, kStage3.size(), ms ? "Texture2DMS<float> soft_z : register(t3);" : "Texture2D<float> soft_z : register(t3);");
        at = s.find('\n', s.find("float4 outc = "));
        fits = at != std::string::npos;
    }
    if (!fits) {
        LOGE("renderer: a pixel shader no longer fits SoftHlsl");
        return s;
    }
    std::string code = kSoftFireHlsl;
    code.replace(code.find("SOFT_LOAD"), 9, ms ? "soft_z.Load(int2(i.pos.xy), 0)" : "soft_z.Load(int3(i.pos.xy, 0))");
    s.insert(at + 1, code);
    return s;
}

// The explosions' glow, flash and fire (GlowDraw): quads facing the camera at the middle of the fire, so the walls and
// floor round it cut them in straight lines. The fire and the flash fade by the depth behind them (SoftHlsl); the
// glow, which reaches past the flash, is tested a third of the way nearer the camera (reversed depth: d over 1 - f).
// The glow and the flash fade to nothing in a circle inside their quads, and the glow by ext.w over its life too.
std::string GlowPixelHlsl(std::string s, GlowKind kind, uint32_t soft) {
    if (soft) s = SoftHlsl(std::move(s), soft == 2);
    if (kind == GlowKind::Fire) return s;
    size_t at = s.find("float4 outc = ");
    bool fits = at != std::string::npos && (at = s.find('\n', at)) != std::string::npos;  // after the fog too
    const char* fade = kind == GlowKind::Glow ? "outc *= ext.w * (1 - smoothstep(0.2, 0.66, length(i.tc0.xy / i.tc0.w * 2 - 1)));\n"
                                              : "outc *= 1 - smoothstep(0.15, 0.95, length(i.tc0.xy / i.tc0.w * 2 - 1));\n";
    if (fits) s.insert(at + 1, fade);
    if (kind != GlowKind::Glow) return s;
    size_t face = s.find("bool front : SV_IsFrontFace");
    size_t open = face == std::string::npos ? face : s.find('\n', face);
    fits = fits && open != std::string::npos;
    if (fits) {
        s.insert(open + 1, "    glow_depth = min(i.pos.z / 0.67, 1);\n");
        s.insert(face + std::strlen("bool front : SV_IsFrontFace"), ", out float glow_depth : SV_Depth");
    }
    if (!fits) LOGE("renderer: a pixel shader no longer fits GlowPixelHlsl");
    return s;
}

// the explosions' glow keeps ext.w for its brightness
static bool Fades(const DrawShaders& sh) { return sh.fade && sh.glow != GlowKind::Glow; }

std::string DrawPixelHlsl(const PixelKey& pk, const DrawShaders& sh) {
    std::string src = WideTargetShift(PixelHlsl(pk));
    if (sh.film) src = FilmHlsl(std::move(src));
    if (sh.metal) src = gold::PixelHlsl(std::move(src), sh.metal);
    if (sh.glass) src = glass::PixelHlsl(std::move(src));
    if (sh.paint) src = paint::PixelHlsl(std::move(src), paint::Look(sh.paint));
    if (sh.lens) src = glass::LensPixelHlsl(std::move(src), sh.lens);
    if (sh.sky) src = sky::PixelHlsl(std::move(src), sh.sky);
    if (sh.lights) src = lights::PixelHlsl(std::move(src));
    if (Fades(sh)) src = FadeHlsl(std::move(src));
    src = ScenePixelHlsl(std::move(src), sh.output);
    if (sh.sky == sky::kTvStatic && sh.output != SceneOutput::None) src = tv::CoverHlsl(std::move(src));
    return sh.glow != GlowKind::None ? GlowPixelHlsl(std::move(src), sh.glow, sh.soft) : src;
}

uint64_t PixelShaderKey(const PixelKey& pk, const DrawShaders& sh) {
    return Hash(&pk, sizeof(pk)) ^ kSceneOutputSalt * uint64_t(sh.output) ^ (sh.film ? kFilmSalt : 0) ^
           kGoldSalt * sh.metal ^ (sh.glass ? kGlassSalt : 0) ^ sh.lens * kLensSalt ^
           sh.paint * kPaintSalt ^ sh.sky * kSkySalt ^ (sh.lights ? kLightsSalt : 0) ^ (Fades(sh) ? kFadeSalt : 0) ^
           kGlowSalt * (uint64_t(sh.glow) + 4 * uint64_t(sh.soft));
}

std::string InsertReversedClip(std::string s) {
    size_t entry = s.find("VOut main(");
    bool fits = entry != std::string::npos;
    if (fits) s.insert(entry, kReversedClipHlsl);
    bool program = InsertAfter(s, "    o.pos = q;\n", "    o.pos.z = ReversedClip(q.z, q.w);\n");
    bool fixed = InsertAfter(s, "    o.pos = cp;\n", "    o.pos.z = ReversedClip(cp.z, cp.w);\n");
    if (!fits || !(program || fixed)) LOGE("renderer: a vertex shader no longer fits InsertReversedClip");
    return s;
}

// A point sprite is a square of the program's point size in console pixels (oPts, which SpriteSizeHlsl passes in
// tc3.x) with the sprite's coordinates across it, 0 to 1 from the top left, as the console makes them for stage 3.
std::string SpriteHlsl() {
    std::string s = PointHlsl();
    s.erase(s.find("[maxvertexcount"));
    return s + R"([maxvertexcount(4)]
void main(point VOut v[1], inout TriangleStream<VOut> strip) {
    float2 half_size = v[0].tc3.x * v[0].pos.w / surf.xy;  // in clip units, the target spans 2 across surf.xy pixels
    for (int i = 0; i < 4; i++) {
        VOut o = v[0];
        float2 corner = float2(i & 1, i >> 1);
        o.pos.x += (corner.x * 2 - 1) * half_size.x;
        o.pos.y -= (corner.y * 2 - 1) * half_size.y;
        o.tc0 = float4(corner, 0, 1);  // stage 3 drawn as stage 0 (SpriteStageZero)
        o.tc3 = o.tc0;
        strip.Append(o);
    }
}
)";
}

const ShaderHooks& ReversedShadowHooks() {
    static const ReversedShadows hooks;
    return hooks;
}

void KeyBlend(const State& s, PsoKey& k) {
    k.blend = SimpleState(s, kMBlendEnable) != 0;
    if (k.blend) {
        k.src = SimpleState(s, kMSrcBlend);
        k.dst = SimpleState(s, kMDestBlend);
        k.op = SimpleState(s, kMBlendOp);
    }
    uint32_t cw = SimpleState(s, kMColorWriteEnable);
    // console ARGB bytes to Direct3D RGBA bits
    k.wmask = ((cw >> 16) & 1) | ((cw >> 8) & 1) << 1 | (cw & 1) << 2 | ((cw >> 24) & 1) << 3;
}

void KeyDepthStencil(const State& s, const Assembled& a, const TargetBase* ds, PsoKey& k) {
    k.zen = s.rs[kRsZEnable] != 0;
    if (k.zen) {
        k.zwrite = SimpleState(s, kMZWriteEnable) != 0;
        k.zfunc = SimpleState(s, kMZFunc);
    }
    k.sten = s.rs[kRsStencilEnable] != 0;
    if (k.sten) {
        k.sfunc = SimpleState(s, kMStencilFunc);
        k.smask = SimpleState(s, kMStencilMask) & 0xFF;
        k.swmask = SimpleState(s, kMStencilWriteMask) & 0xFF;
        k.sfail = s.rs[kRsStencilFail];
        k.szfail = SimpleState(s, kMStencilZFail);
        k.spass = SimpleState(s, kMStencilPass);
    }
    // polygon offset: the slope here, toward the camera is up on reversed depth; the units are in ReversedClip
    if (OffsetsPolygons(s, a.topology)) k.zslope = -HostSlopeScale(s, ds);
}

void KeyMarks(PsoKey& k, const TargetBase* ds, uint32_t guest_w, uint32_t guest_h, uint32_t surface) {
    if (!(game::MarksCharacters() || game::MarksSurfaces()) || k.sten || !k.zen) return;
    if (!ds || ds->gw != guest_w || ds->gh != guest_h) return;
    // a shadow's sheet wrote its own depth and mark over the floor, whose mirror then stopped at the sheet's edge
    if (k.blend && surface == uint32_t(surfaces::Kind::Shade)) k.zwrite = 0;
    // water added over what is under it leaves no depth of its own
    if (game::Opt().water && surface == uint32_t(surfaces::Kind::Water)) k.zwrite = 1;
    if (!k.zwrite) return;
    k.ao_mark = 1;
    k.sten = 1;
    k.sfunc = kStencilAlways;
    k.swmask = kCastsBit | kAoCharacterBit | kSurfaceBits;
    k.sfail = kStencilKeep;
    k.szfail = kStencilKeep;
    k.spass = kStencilReplace;
}

uint32_t MarkRef(bool character, uint32_t object, uint32_t surface) {
    if (object & kSkyOfSea) surface = uint32_t(surfaces::Kind::Water);
    if (surface == uint32_t(surfaces::Kind::LakeIce)) surface = uint32_t(surfaces::Kind::Ice);
    if (surface == uint32_t(surfaces::Kind::IslandSea)) surface = uint32_t(surfaces::Kind::Water);
    // snow on what moves, as The Exchange's truck with the ground's own picture on its roof: the glints and prints lie
    // still in the world, and would swim over it
    if ((object & kMovingObject) && surface == uint32_t(surfaces::Kind::Snow)) surface = 0;
    bool casts = object & kCastingObject;
    if (surface > uint32_t(surfaces::Kind::Metal)) surface = 0;  // no bits for these
    uint32_t mark = character ? kAoCharacterBit : (surface << kSurfaceShift) & kSurfaceBits;
    return casts ? mark | kCastsBit : mark;
}

const char* SurfaceEntry(int kind) {
    return kind == kAoSurface ? kSurfaceEntries[game::SurfaceQuality()] : kAoEntries[kind];
}

bool WeakGpu(const DXGI_ADAPTER_DESC1& d) {
    constexpr SIZE_T kOwnMemory = SIZE_T(1) << 30;  // a card has more
    return d.VendorId == kIntel && d.DedicatedVideoMemory < kOwnMemory;
}

void KeyRasterizer(const State& s, const Assembled& a, PsoKey& k) {
    uint32_t cull = s.rs[kRsCullMode];
    k.cull = cull != 0 && a.topology == Topology::Triangles;
    k.ccw = cull == kCullCw;  // culling clockwise leaves counter clockwise as the front
    k.fill = s.rs[kRsFillMode];
}

// A small draw whose every float2 input lies in 0..1: sprites, HUD pieces, text, full screen passes. The console's
// pixel centres sample such a quad from its first texel to half a texel short of its far edge; upscaled, the far
// edge's last half texel is drawn too, and wrapped it blends in the opposite edge (thin dark lines on HUD sprites).
// Clamped, it takes the edge texel instead, which a wrapped texture used once over 0..1 has there anyway.
bool UnitTexcoords(const Assembled& a) {
    constexpr float kLo = -1e-4f;
    constexpr float kHi = 1.0001f;
    constexpr uint32_t kSmallDrawVertices = 4096;  // most vertices a small draw has
    if (!a.vertices.empty() || !a.vertex_count || a.vertex_count > kSmallDrawVertices) return false;
    bool any = false;
    constexpr int kPositionRegister = 0;  // screen space 2D sprites send x,y in pixels as FLOAT2
    for (int r = kPositionRegister + 1; r < 16; r++) {
        const VertexElement& e = a.elements[size_t(r)];
        if (!(a.regs >> r & 1) || e.format != DXGI_FORMAT_R32G32_FLOAT) continue;
        const VertexBuffer& vb = a.buffers[e.buffer];
        if (!vb.src || !vb.stride || uint64_t(a.vertex_count) * vb.stride > vb.bytes) return false;
        for (uint32_t v = 0; v < a.vertex_count; v++) {
            float uv[2];
            std::memcpy(uv, vb.src + size_t(v) * vb.stride + e.offset, sizeof(uv));
            if (!(uv[0] >= kLo && uv[0] <= kHi && uv[1] >= kLo && uv[1] <= kHi)) return false;
        }
        any = true;
    }
    return any;
}

// UnitTexcoords only changes stages that wrap
bool AnyStageWraps(const State& s) {
    for (const auto& t : s.tss) {
        if (t[kTssAddressU] == kTaddressWrap || t[kTssAddressV] == kTaddressWrap) return true;
    }
    return false;
}

D3D_PRIMITIVE_TOPOLOGY PrimitiveTopology(const Assembled& a) {
    if (a.topology == Topology::Points) return D3D_PRIMITIVE_TOPOLOGY_POINTLIST;
    if (a.topology == Topology::Lines) {
        return a.strip ? D3D_PRIMITIVE_TOPOLOGY_LINESTRIP : D3D_PRIMITIVE_TOPOLOGY_LINELIST;
    }
    return a.strip ? D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP : D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
}

// a program's point sprites under the fixed function stages: the XDK builds their combiners from stage 3 alone,
// the stage with the sprite's coordinates; a pixel shader reads t3 itself. SpriteStageZero disables stage 3.
bool SpriteOnStage3(const State& s, uint32_t prim) {
    bool prog = (s.vs_handle & 1) && s.vs && !s.vs->program.empty();
    bool stage3 = s.tss[kSpriteStage][kTssColorOp] != kTopDisable;
    return prim == kPointList && prog && !s.ps && s.rs[kRsPointSpriteEnable] && stage3;
}

// stage 3 drawn as stage 0, the only stage
State SpriteStageZero(const State& s) {
    State moved = s;
    moved.tss[0] = s.tss[kSpriteStage];
    moved.textures[0] = s.textures[kSpriteStage];
    moved.palettes[0] = s.palettes[kSpriteStage];
    for (int i = 1; i < 4; i++) {
        moved.tss[i][kTssColorOp] = kTopDisable;
        moved.tss[i][kTssAlphaOp] = kTopDisable;
        moved.textures[i] = 0;
    }
    return moved;
}

// table mode none under a vertex program: oFog is the blend factor, passed on as linear fog from 1 to 0
void FillFogConstants(const State& s, bool vertex_program, DrawConstants& c) {
    if (!s.rs[kRsFogEnable]) return;
    if (vertex_program && s.rs[kRsFogTableMode] == kFogTableNone) {
        c.fog[0] = 1.0f;
        c.fog[1] = 0.0f;
        c.fog[2] = 0.0f;
        c.fog[3] = kFogTableLinear;
        return;
    }
    c.fog[0] = Bits(s.rs[kRsFogStart]);
    c.fog[1] = Bits(s.rs[kRsFogEnd]);
    c.fog[2] = Bits(s.rs[kRsFogDensity]);
    c.fog[3] = float(s.rs[kRsFogTableMode]);
}

// The console's cut-out pictures (DXT1) have an alpha of 0 or 255, and the games draw whatever of them is over 0. The
// texture pack's have a grain of 1 to 3 where nothing is to be seen, and a soft edge: specks all round a cable.
constexpr uint32_t kDxt1Format = 0x0C;
float AlphaRef(const State& s, const StageInfo& stages) {
    constexpr uint32_t kFromGrain = 32;
    uint32_t ref = SimpleState(s, kMAlphaRef) & 0xFF;
    TextureDesc d;
    if (ref >= kFromGrain || !stages.pack[0] || !Describe(s.textures[0], d) || d.format != kDxt1Format) return float(ref);
    return float(kFromGrain);
}

void FillSurfaceConstants(const State& s, const StageInfo& stages, GuestExtent size, DrawConstants& c) {
    c.surf[0] = float(size.w);
    c.surf[1] = float(size.h);
    c.surf[2] = 1.0f / s.zscale;
    Color(s.rs[kRsFogColor], c.fog_color);
    c.misc[0] = AlphaRef(s, stages);
    c.misc[1] = SimpleState(s, kMAlphaTestEnable) ? float(CmpFunc(SimpleState(s, kMAlphaFunc)) - 1) : kAlphaTestAlways;
    c.misc[2] = float(CmpFunc(s.rs[kRsShadowFunc]) - 1);
    c.misc[3] = s.rs[kRsSpecularEnable] ? 1.0f : 0.0f;
}

void FillCombinerConstants(const State& s, DrawConstants& c) {
    for (int i = 0; i < 8; i++) {
        Color(SimpleState(s, kMPsConstant0 + i * 4), c.pc[i * 2]);
        Color(SimpleState(s, kMPsConstant1 + i * 4), c.pc[i * 2 + 1]);
    }
    Color(SimpleState(s, kMPsFinalConstant0), c.pc[16]);
    Color(SimpleState(s, kMPsFinalConstant1), c.pc[17]);
    Color(s.rs[kRsTextureFactor], c.tfactor);
}

// ReversedClip's ext: x the w buffer's scale (0 for a z buffer), y its far w, z the polygon offset in units of the
// clip w for a w buffer, of depth for a z buffer
void FillDepthConstants(const State& s, const DrawShaders& sh, const PsoKey& k, DrawConstants& c) {
    c.ext[3] = sh.glow == GlowKind::Glow ? GlowBrightness() : float(sh.fade);  // GlowPixelHlsl, else FadeHlsl
    bool offset = OffsetsPolygons(s, Topology(k.topo));
    float units = offset ? Bits(SimpleState(s, kMDepthOffset)) : 0;
    if (s.rs[kRsZEnable] != kZUseW) {
        c.ext[2] = units / s.zscale;
        return;
    }
    WRange r = DrawWRange(s, sh.prog);
    c.ext[0] = r.near_w / (r.far_w - r.near_w);
    c.ext[1] = r.far_w;
    c.ext[2] = sh.prog ? units : units * r.far_w / s.zscale;
}

// the XDK's screen space offset puts the console's positions half a pixel right and down of the host's, unless a
// program writes them without c-37; render target reads move back that far (TexUv)
float RenderTargetShift(const State& s, const DrawShaders& sh, float target_scale) {
    bool offset = !sh.prog || ReadsViewportOffset(s.vs->program);
    return offset ? -0.5f * target_scale : 0.0f;
}

void FillTextureConstants(const State& s, const StageInfo& stages, float rt_shift, float stretch, DrawConstants& c) {
    for (int i = 0; i < 4; i++) {
        TextureDesc d;
        if (s.textures[size_t(i)] && Describe(s.textures[size_t(i)], d)) FillTexelConstants(i, d, stages, c);
        if (stages.rt[i]) {
            c.rtshift[i] = rt_shift;
            c.spread[i][3] = stretch;  // for WideTargetShift
        }
        const auto& t = s.tss[size_t(i)];
        c.bump[i][0] = Bits(t[kTssBumpEnvMat00]);
        c.bump[i][1] = Bits(t[kTssBumpEnvMat01]);
        c.bump[i][2] = Bits(t[kTssBumpEnvMat10]);
        c.bump[i][3] = Bits(t[kTssBumpEnvMat11]);
        c.bumpl[i][0] = Bits(t[kTssBumpEnvLScale]);
        c.bumpl[i][1] = Bits(t[kTssBumpEnvLOffset]);
    }
}

void FillTransformConstants(const State& s, GuestExtent size, DrawConstants& c) {
    uint32_t gw = size.w;
    uint32_t gh = size.h;
    // world, view, projection, then the viewport inside the target
    float wv[16];
    float wvp[16];
    MatMul(s.transforms[kTsWorld].data(), s.transforms[kTsView].data(), wv);
    MatMul(wv, s.transforms[kTsProjection].data(), wvp);
    const auto& v = s.viewport;
    float sx = float(v.w) / gw;
    float sy = float(v.h) / gh;
    float ox = (2.0f * v.x + v.w) / gw - 1;
    float oy = 1 - (2.0f * v.y + v.h) / gh;
    float vpm[16] = {sx, 0, 0, 0, 0, sy, 0, 0, 0, 0, v.max_z - v.min_z, 0, ox, oy, v.min_z, 1};
    float full[16];
    MatMul(wvp, vpm, full);
    Transpose(full, c.wvp);
    Transpose(wv, c.wv);
    // normals take the inverse transpose of the upper 3x3
    float n[16] = {};
    InverseTranspose3x3(wv, n);
    Transpose(n, c.wvn);
    for (int t = 0; t < 4; t++) Transpose(s.transforms[kTsTexture0 + size_t(t)].data(), c.tm[t]);
}

void FillLightConstants(const State& s, const FixedKey& fk, DrawConstants& c) {
    std::memcpy(c.mat, s.material.data(), sizeof(float) * 16);
    c.mat[4][0] = s.material[16];
    Color(s.rs[kRsAmbient], c.amb);
    // lights to view space
    const float* vm = s.transforms[kTsView].data();
    for (int i = 0; i < 8; i++) {
        if (!((fk.types >> (i * 2)) & 3)) continue;
        LightToView(s.lights[size_t(i)], vm, c.lt[i]);
    }
}

// Fixed function clip w is the host's view depth over the projection's range; a program's is in buffer units up to
// zscale, its near end the clip minimum the title sent
WRange DrawWRange(const State& s, bool program) {
    WRange r{0, s.zscale};
    if (!program) {
        r = ProjectionWRange(s.transforms[kTsProjection].data());
    } else if (SimpleState(s, kMClipMax)) {
        r.near_w = Bits(SimpleState(s, kMClipMin));
    }
    if (r.near_w <= 0 || r.near_w >= r.far_w) r.near_w = r.far_w * kFallbackNear;
    return r;
}

GuestRect ReadGuestRect(uint32_t rects, uint32_t i) {
    uint32_t r = rects + i * kGuestRectBytes;
    GuestRect g;
    g.left = int32_t(kernel::R32(r + kRectLeft));
    g.top = int32_t(kernel::R32(r + kRectTop));
    g.right = int32_t(kernel::R32(r + kRectRight));
    g.bottom = int32_t(kernel::R32(r + kRectBottom));
    return g;
}

GuestPoint ReadGuestPoint(uint32_t points, uint32_t i) {
    uint32_t p = points + i * kGuestPointBytes;
    GuestPoint g;
    g.x = int32_t(kernel::R32(p + kPointX));
    g.y = int32_t(kernel::R32(p + kPointY));
    return g;
}

// without dst_points the rect lands where it is
DrawnRect ReadDrawnRect(uint32_t src_rects, uint32_t dst_points, uint32_t i) {
    GuestRect g = ReadGuestRect(src_rects, i);
    DrawnRect r;
    r.x0 = float(g.left);
    r.y0 = float(g.top);
    r.x1 = float(g.right);
    r.y1 = float(g.bottom);
    r.dx = r.x0;
    r.dy = r.y0;
    if (dst_points) {
        GuestPoint p = ReadGuestPoint(dst_points, i);
        r.dx = float(p.x);
        r.dy = float(p.y);
    }
    return r;
}

// a guest coordinate read as unsigned, times the host scale
UINT ScaleUnsigned(int32_t v, float sc) { return UINT(uint32_t(v) * sc); }

// the output showing monitor mon, false when no adapter has it
bool FindOutput(IDXGIFactory4* factory, HMONITOR mon, DXGI_OUTPUT_DESC1& desc) {
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT a = 0; factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; a++) {
        ComPtr<IDXGIOutput> output;
        for (UINT o = 0; adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; o++) {
            ComPtr<IDXGIOutput6> output6;
            if (FAILED(output.As(&output6)) || FAILED(output6->GetDesc1(&desc))) continue;
            if (desc.Monitor == mon) return true;
        }
    }
    return false;
}

// Windows' SDR content brightness on monitor mon, in nits
float SdrWhiteNits(HMONITOR mon) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    UINT32 path_count = 0;
    UINT32 mode_count = 0;
    if (!GetMonitorInfoW(mon, &info)) return kDefaultPaperNits;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) != ERROR_SUCCESS) {
        return kDefaultPaperNits;
    }
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(path_count);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(mode_count);
    LONG queried = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(),
                                      nullptr);
    if (queried != ERROR_SUCCESS) return kDefaultPaperNits;
    for (UINT32 i = 0; i < path_count; i++) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof(source);
        source.header.adapterId = paths[i].sourceInfo.adapterId;
        source.header.id = paths[i].sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS) continue;
        if (std::wcscmp(source.viewGdiDeviceName, info.szDevice) != 0) continue;
        DISPLAYCONFIG_SDR_WHITE_LEVEL white{};
        white.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL;
        white.header.size = sizeof(white);
        white.header.adapterId = paths[i].targetInfo.adapterId;
        white.header.id = paths[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&white.header) != ERROR_SUCCESS) break;
        return float(white.SDRWhiteLevel) * kSdrWhiteUnit;
    }
    return kDefaultPaperNits;
}

namespace {

// mode 1 to 3: identity + shift * (identity - simulate)
std::array<float, 9> ColourBlindMatrix(uint32_t mode) {
    const float* sim = kColourBlindSimulate[mode - 1];
    const float* shift = kColourBlindShift[mode - 1];
    std::array<float, 9> m{};
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            float lost = 0;
            for (int k = 0; k < 3; k++) lost += shift[r * 3 + k] * (float(k == c) - sim[k * 3 + c]);
            m[r * 3 + c] = float(r == c) + lost;
        }
    }
    return m;
}

}  // namespace

std::optional<std::array<float, 9>> FrameColour() {
    std::array<float, 9> photo{};
    bool graded = game::PhotoColour(photo);
    uint32_t mode = game::Opt().colour_blind;
    if (!mode) return graded ? std::optional(photo) : std::nullopt;
    std::array<float, 9> blind = ColourBlindMatrix(mode);
    if (!graded) return blind;
    std::array<float, 9> both{};
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            for (int k = 0; k < 3; k++) both[r * 3 + c] += blind[r * 3 + k] * photo[k * 3 + c];
        }
    }
    return both;
}

namespace {

// s.vsc holds the 192 vertex shader constants in hardware order: D3D register + 96
constexpr int kVsConstants = 192;
constexpr int kVsConstantBias = 96;

// BITMAPFILEHEADER and BITMAPINFOHEADER byte offsets
constexpr int kBmpHeaderBytes = 54;
constexpr int kBmpFileSize = 2;
constexpr int kBmpPixelOffset = 10;
constexpr int kBmpInfoSize = 14;
constexpr int kBmpWidth = 18;
constexpr int kBmpHeight = 22;  // negative: rows top down
constexpr int kBmpPlanes = 26;
constexpr int kBmpBitCount = 28;
constexpr int kBmpImageSize = 34;
constexpr uint32_t kBmpInfoBytes = 40;

void CaptureInputs(CaptureLog& cap, const State& s, const Assembled& a, const DrawConstants& c) {
    fprintf(cap.file, "\n     verts");
    uint32_t n = 0;
    for (int r = 0; r < 16; r++) n += (a.regs >> r) & 1;
    for (size_t v = 0; v < std::min<size_t>(4, n ? a.vertices.size() / (n * 4) : 0); v++) {
        fprintf(cap.file, " [");
        for (uint32_t k = 0; k < n * 4; k++) fprintf(cap.file, " %g", a.vertices[v * n * 4 + k]);
        fprintf(cap.file, " ]");
    }
    for (int r = 0; r < kVsConstants; r++) {
        const auto& v = s.vsc[r];
        if (v[0] || v[1] || v[2] || v[3]) {
            fprintf(cap.file, "\n     c%d %g %g %g %g", r - kVsConstantBias, v[0], v[1], v[2], v[3]);
        }
    }
    fprintf(cap.file, "\n     pc");
    for (size_t r = 0; r < std::size(c.pc); r++) {
        fprintf(cap.file, " (%.3f %.3f %.3f %.3f)", c.pc[r][0], c.pc[r][1], c.pc[r][2], c.pc[r][3]);
    }
}

// each shader once, as translated
void CaptureShader(CaptureLog& cap, const char* kind, uint64_t key, const std::string& src) {
    if (!cap.shaders.insert(key).second) return;
    char name[48];
    snprintf(name, sizeof(name), "%s_%016llX.hlsl", kind, (unsigned long long)key);
    if (FILE* f = _wfopen((cap.dir / name).c_str(), L"w")) {
        fwrite(src.data(), 1, src.size(), f);
        fclose(f);
    }
    fprintf(cap.file, "     %s\n", name);
}

// XBE_CAPTURE_DIR, else captures beside the exe
std::filesystem::path CaptureFolder() {
    const std::filesystem::path& dir = diag::CaptureDir();
    return dir.empty() ? std::filesystem::path("captures") : dir;
}

}  // namespace

void StartCapture(CaptureLog& cap) {
    SYSTEMTIME tm;
    GetLocalTime(&tm);
    char stamp[32];
    snprintf(stamp, sizeof(stamp), "%02u%02u%02u", tm.wHour, tm.wMinute, tm.wSecond);
    std::error_code ec;
    cap.dir = std::filesystem::weakly_canonical(app::ExeDir() / CaptureFolder() / stamp, ec);
    std::filesystem::create_directories(cap.dir, ec);
    cap.file = _wfopen((cap.dir / "frame.txt").c_str(), L"w");
    cap.i = cap.rt = 0;
    cap.seen.clear();
    cap.shaders.clear();
}

void WriteDrawLine(CaptureLog& cap, const State& s, const DrawCall& d, const PsoKey& k, const DrawConstants& c) {
    fprintf(cap.file,
            "%04u draw rt %08X ds %08X prim %u count %u vs %08X ps %08X blend %u %X %X zen %u %X zwrite %u "
            "zbias %d %.2f cull %u cw %X c0 %.3f %.3f %.3f %.3f",
            cap.i++, s.rt.data, d.ds, d.prim, d.count, s.vs_handle, s.ps ? s.ps->handle : 0, k.blend, k.src, k.dst,
            k.zen, k.zfunc, k.zwrite, k.zbias, k.zslope, k.cull, k.wmask, c.pc[0][0], c.pc[0][1], c.pc[0][2],
            c.pc[0][3]);
}

// small draws: their inputs and constants; then ends the draw's line
void EndDrawLine(CaptureLog& cap, const State& s, const Assembled& a, uint32_t count, const DrawConstants& c) {
    if (count <= kQuadVertices) CaptureInputs(cap, s, a, c);
    fputc('\n', cap.file);
}

void CaptureShaders(CaptureLog& cap, const State& s, const Assembled& a, const DrawShaders& sh, const PixelKey& pk) {
    std::string src = InsertReversedClip(VertexHlsl(s, a, sh));
    CaptureShader(cap, "vs", sh.vkey, sh.quad ? QuadHlsl(std::move(src)) : src);
    CaptureShader(cap, "ps", sh.pkey, DrawPixelHlsl(pk, sh));
}

// top down 32 bit
void WriteBmp(const CaptureLog& cap, const char* name, const std::vector<uint8_t>& px, uint32_t w, uint32_t h) {
    FILE* f = _wfopen((cap.dir / (std::string(name) + ".bmp")).c_str(), L"wb");
    if (!f) return;
    uint8_t hd[kBmpHeaderBytes] = {'B', 'M'};
    auto put = [&](int o, uint32_t v) { std::memcpy(hd + o, &v, 4); };
    put(kBmpFileSize, kBmpHeaderBytes + uint32_t(px.size()));
    put(kBmpPixelOffset, kBmpHeaderBytes);
    put(kBmpInfoSize, kBmpInfoBytes);
    put(kBmpWidth, w);
    put(kBmpHeight, uint32_t(-int32_t(h)));
    hd[kBmpPlanes] = 1;
    hd[kBmpBitCount] = 32;
    put(kBmpImageSize, uint32_t(px.size()));
    fwrite(hd, 1, kBmpHeaderBytes, f);
    fwrite(px.data(), 1, px.size(), f);
    fclose(f);
}

// TAA

namespace {

constexpr uint32_t kTaaPhases = 8;  // jitter positions before they repeat
constexpr uint32_t kVsConstantFloats = 192 * 4;
// the console's D3DCMP_EQUAL and D3DBLEND_SRCALPHA
constexpr uint32_t kZEqual = 0x202;
constexpr uint32_t kSrcAlpha = 0x302;

// The SDK's program HLSL, as MotionVertexHlsl cuts it: the prologue's first and last lines, then the epilogue's start
constexpr const char* kPrologueStart = "    int a0 = 0;\n";
constexpr const char* kPrologueEnd =
    "    float4 oT0 = float4(0, 0, 0, 1), oT1 = float4(0, 0, 0, 1), oT2 = float4(0, 0, 0, 1), oT3 = float4(0, 0, 0, 1);\n";
constexpr const char* kEpilogueStart = "    VOut o;\n";
constexpr const char* kVertexConstants = "cbuffer VC : register(b0) { float4 c[192]; };\n";
constexpr const char* kFogOut = "    float fogamt : TEXCOORD4;\n";
constexpr const char* kPositionOut = "    o.pos = q;\n";
constexpr const char* kPixelMain = "float4 main(VOut i, bool front : SV_IsFrontFace) : SV_Target {\n";
constexpr const char* kPixelReturn = "return outc;\n}\n";

// last frame's constants after this frame's, then 1 in matched.x when the draw matched one
constexpr const char* kMotionConstantsHlsl =
    "cbuffer VC : register(b0) { float4 c[192]; float4 cp[192]; float4 matched; };\n";
constexpr const char* kMotionOutHlsl = "    float4 mcur : TEXCOORD6;\n    float4 mprev : TEXCOORD7;\n";
// last frame's position to clip space as the epilogue takes this frame's; mprev.z carries matched
constexpr const char* kMotionPositionHlsl = R"(    o.mcur = q;
    precise float4 mp = prev;
    mp.w = mp.w == 0 ? 1 : magclamp(mp.w);
    o.mprev = float4((mp.x * 2 / surf.x - 1) * mp.w, (1 - mp.y * 2 / surf.y) * mp.w, matched.x, mp.w);
)";
// last frame's uv minus this one's; kNoMotion unmatched, 2 behind last frame's camera
constexpr const char* kMotionPixelHlsl = R"(float2 Motion(VOut i) {
    if (i.mprev.z == 0) return 32768;
    if (i.mprev.w <= 0) return 2;
    return (i.mprev.xy / i.mprev.w - i.mcur.xy / i.mcur.w) * float2(0.5, -0.5);
}
)";
constexpr const char* kSceneMainHlsl =
    "float4 main(VOut i, bool front : SV_IsFrontFace, out float4 scene_out : SV_Target1) : SV_Target {\n";

bool Replace(std::string& s, const char* at, const std::string& with) {
    size_t p = s.find(at);
    if (p == std::string::npos) return false;
    s.replace(p, std::strlen(at), with);
    return true;
}

bool Identifier(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

// the body with its constant reads moved to last frame's bank
std::string LastFrameBody(std::string body) {
    for (size_t p = body.find("c["); p != std::string::npos; p = body.find("c[", p + 1)) {
        if (p > 0 && Identifier(body[p - 1])) continue;
        body.replace(p, 2, "cp[");
    }
    return body;
}

void Multiply(const float a[16], const float b[16], float out[16]) {
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            float v = 0;
            for (int k = 0; k < 4; k++) v += a[r * 4 + k] * b[k * 4 + c];
            out[r * 4 + c] = v;
        }
    }
}

// Gauss Jordan with partial pivoting
bool Invert(const float m[16], float out[16]) {
    double a[4][8];
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            a[r][c] = m[r * 4 + c];
            a[r][c + 4] = r == c ? 1 : 0;
        }
    }
    for (int c = 0; c < 4; c++) {
        int pivot = c;
        for (int r = c + 1; r < 4; r++) {
            if (std::fabs(a[r][c]) > std::fabs(a[pivot][c])) pivot = r;
        }
        if (std::fabs(a[pivot][c]) < 1e-12) return false;
        std::swap(a[c], a[pivot]);
        double inv = 1 / a[c][c];
        for (double& v : a[c]) v *= inv;
        for (int r = 0; r < 4; r++) {
            if (r == c) continue;
            double f = a[r][c];
            for (int k = 0; k < 8; k++) a[r][k] -= f * a[c][k];
        }
    }
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) out[r * 4 + c] = float(a[r][c + 4]);
    }
    return true;
}

// clip w is view z, and x and y scale with nothing but view x and y and z
bool Perspective(const float p[16]) {
    bool w_is_z = p[12] == 0 && p[13] == 0 && p[14] == 1 && p[15] == 0;
    return w_is_z && p[0] != 0 && p[5] != 0 && p[1] == 0 && p[4] == 0;
}

// the radical inverse of i in base b, 0 to 1
float Halton(uint32_t i, uint32_t b) {
    float f = 1;
    float r = 0;
    for (; i; i /= b) {
        f /= float(b);
        r += f * float(i % b);
    }
    return r;
}

// summed distance of two constant banks, given up once past limit; a bank's NaN counts as far
float Gap(const float* a, const float* b, float limit) {
    constexpr float kFar = 1e30f;
    float sum = 0;
    for (uint32_t i = 0; i < kVsConstantFloats && sum < limit; i++) {
        if (std::memcmp(a + i, b + i, 4) == 0) continue;
        float d = std::fabs(a[i] - b[i]);
        sum += d == d ? d : kFar;
    }
    return sum;
}

// the index contents, as the render thread hands each frame a fresh copy
uint64_t IndexHash(const DrawRange& r) { return r.indices ? Hash(r.indices, size_t(r.count) * 2) : 0; }

// a vertex buffer's name from frame to frame: one posed anew has a new header copy each time, which says whose it is
uint32_t MeshName(uint32_t vb) {
    if (!vb || !g_finish_vertices.load(std::memory_order_relaxed)) return vb;
    return kernel::R32(vb + kPosedAt) == kPosed ? kernel::R32(vb + kPosedAt + 4) : vb;
}

// the same mesh and program each frame
uint64_t MotionSignature(const State& s, const DrawRange& r) {
    uint64_t parts[8] = {s.vs->hash, IndexHash(r), uint64_t(r.prim) << 32 | r.start, r.count, s.base_vertex};
    for (size_t i = 0; i < 3; i++) parts[5 + i] = uint64_t(MeshName(s.streams[i].vb)) << 32 | s.streams[i].stride;
    return Hash(parts, sizeof(parts));
}

// a draw's mesh alone: the passes layered over a surface share it
uint64_t GeometryKey(const State& s, const DrawRange& r) {
    const auto& st = s.streams[0];
    uint64_t parts[5] = {IndexHash(r), uint64_t(r.prim) << 32 | r.start, r.count, s.base_vertex,
                         uint64_t(st.vb) << 32 | st.stride};
    return Hash(parts, sizeof(parts));
}

}  // namespace

std::string MotionVertexHlsl(std::string s) {
    size_t prologue = s.find(kPrologueStart);
    size_t body = s.find(kPrologueEnd);
    size_t epilogue = s.find(kEpilogueStart);
    bool cut = prologue != std::string::npos && body != std::string::npos && epilogue != std::string::npos;
    if (cut) body += std::strlen(kPrologueEnd);
    if (!cut || epilogue < body) {
        LOGE("renderer: a vertex shader no longer fits MotionVertexHlsl");
        return s;
    }
    // the program again over last frame's constants, in a scope of its own, its position kept in prev
    std::string declarations = s.substr(prologue, body - prologue);
    std::string last = LastFrameBody(s.substr(body, epilogue - body));
    s.insert(epilogue, "    precise float4 prev = oPos;\n    {\n" + declarations + last + "    prev = oPos;\n    }\n");
    bool fits = Replace(s, kVertexConstants, kMotionConstantsHlsl);
    fits = fits && Replace(s, kFogOut, std::string(kFogOut) + kMotionOutHlsl);
    fits = fits && Replace(s, kPositionOut, std::string(kPositionOut) + kMotionPositionHlsl);
    if (!fits) LOGE("renderer: a vertex shader no longer fits MotionVertexHlsl");
    return s;
}

std::string ScenePixelHlsl(std::string s, SceneOutput out) {
    if (out == SceneOutput::None) return s;
    std::string first = "    scene_out = 0;\n";
    if (out == SceneOutput::Motion) {
        Replace(s, kFogOut, std::string(kFogOut) + kMotionOutHlsl);
        first = "    scene_out = float4(Motion(i), 0, 0);\n";
    }
    std::string main = out == SceneOutput::Motion ? std::string(kMotionPixelHlsl) + kSceneMainHlsl : kSceneMainHlsl;
    bool fits = Replace(s, kPixelMain, main + first);
    if (out != SceneOutput::Motion) {
        // the most of any sprite stays, by the pipeline's blend; capped so some history is always kept
        const char* cover = out == SceneOutput::CoverAlpha ? "outc.a" : "max(outc.r, max(outc.g, outc.b))";
        size_t at = s.rfind(kPixelReturn);
        fits = fits && at != std::string::npos;
        if (fits) s.insert(at, std::string("scene_out = float4(0, 0, min(saturate(") + cover + "), 0.9), 0);\n");
    }
    if (!fits) LOGE("renderer: a pixel shader no longer fits ScenePixelHlsl");
    return s;
}

void MotionHistory::Begin() {
    now_ ^= 1;
    Frame& f = frames_[now_];
    f.constants.clear();
    f.taken.clear();
    f.by_signature.clear();
}

const float* MotionHistory::Match(uint64_t signature, const float* constants) {
    Frame& f = frames_[now_];
    f.by_signature[signature].push_back(uint32_t(f.taken.size()));
    f.taken.push_back(false);
    f.constants.insert(f.constants.end(), constants, constants + kVsConstantFloats);
    Frame& last = frames_[now_ ^ 1];
    auto it = last.by_signature.find(signature);
    if (it == last.by_signature.end()) return nullptr;
    uint32_t best = UINT32_MAX;
    float best_gap = INFINITY;
    for (uint32_t i : it->second) {
        if (last.taken[i]) continue;
        float gap = Gap(constants, &last.constants[size_t(i) * kVsConstantFloats], best_gap);
        if (gap >= best_gap) continue;
        best_gap = gap;
        best = i;
    }
    if (best == UINT32_MAX) return nullptr;
    last.taken[best] = true;
    return &last.constants[size_t(best) * kVsConstantFloats];
}

void TaaFrame::View(const SceneView& v, const Viewport& viewport, uint64_t present, float upscale) {
    if (!open_) {
        // one scene a present: a view drawn after the resolve stays unjittered
        if (present == scene_present_) return;
        open_ = true;
        scene_present_ = present;
        // the phases for each output pixel a scene pixel covers
        uint32_t phases = uint32_t(std::ceil(float(kTaaPhases) * upscale * upscale));
        uint32_t n = phase_++ % phases + 1;
        jitter_[0] = Halton(n, 2) - 0.5f;
        jitter_[1] = Halton(n, 3) - 0.5f;
        views_.clear();
        draws_.Begin();
        surfaces_.clear();
        motion_draws_ = 0;
        matched_ = 0;
    }
    for (ViewDraw& d : views_) {
        if (d.view.id != v.id) continue;
        d = {v, viewport};
        return;
    }
    views_.push_back({v, viewport});
}

bool TaaFrame::Close() { return std::exchange(open_, false); }

// the first view's planes and vertical field of view from its projection, where depth = m10 + m11 / z
void TaaFrame::Camera(float& near_plane, float& far_plane, float& fov_y) const {
    near_plane = far_plane = fov_y = 0;
    if (views_.empty()) return;
    const float* p = views_[0].view.projection;
    // m10 = 1 is a far plane at infinity
    constexpr float kFarthest = 1e7f;
    near_plane = p[10] != 0 ? -p[11] / p[10] : 0;
    far_plane = p[10] < 1 ? p[11] / (1 - p[10]) : kFarthest;
    fov_y = 2 * std::atan(1 / p[5]);
}

void TaaFrame::Resolved(bool ok) {
    resolved_present_ = ok ? scene_present_ : UINT64_MAX;
    last_.clear();
    if (!ok) return;
    for (const ViewDraw& d : views_) last_[d.view.id] = d.view;
}

bool TaaFrame::Reset() const {
    if (resolved_present_ == UINT64_MAX || scene_present_ - resolved_present_ > 1) return true;
    for (const ViewDraw& d : views_) {
        if (!last_.count(d.view.id)) return true;
    }
    return false;
}

SceneOutput TaaFrame::Output(const State& s, const DrawShaders& sh, const Assembled& a, const DrawRange& r) {
    if (!open_ || !s.rs[kRsZEnable]) return SceneOutput::None;
    uint64_t geometry = GeometryKey(s, r);
    if (SimpleState(s, kMZWriteEnable)) {
        surfaces_.insert(geometry);
        LatchDepth(s, sh.prog);
        // points go through a geometry shader, which hands on the plain outputs alone
        bool program = sh.prog && !sh.sprite && a.topology != Topology::Points;
        return program ? SceneOutput::Motion : SceneOutput::None;
    }
    // blended over the depth without writing it; EQUAL passes light a surface already drawn, and so do passes
    // layered over a surface's own mesh
    bool sprite = SimpleState(s, kMBlendEnable) && SimpleState(s, kMZFunc) != kZEqual;
    if (!sprite || surfaces_.count(geometry)) return SceneOutput::None;
    return SimpleState(s, kMSrcBlend) == kSrcAlpha ? SceneOutput::CoverAlpha : SceneOutput::CoverColour;
}

const float* TaaFrame::Match(const State& s, const DrawRange& r) {
    const float* last = draws_.Match(MotionSignature(s, r), s.vsc[0].data());
    motion_draws_++;
    matched_ += last != nullptr;
    return last;
}

void TaaFrame::LatchDepth(const State& s, bool program) {
    w_buffer_ = s.rs[kRsZEnable] == kZUseW;
    if (w_buffer_) w_range_ = DrawWRange(s, program);
}

// kMotionHlsl's reproject, proj, zp, vp and jit
bool TaaFrame::MotionConstants(size_t i, const TargetBase& rt, float out[kMotionConstants]) const {
    const ViewDraw& d = views_[i];
    const float* p = d.view.projection;
    const Viewport& vp = d.viewport;
    float zr = vp.max_z - vp.min_z;
    float inverse[16];
    if (!Perspective(p) || zr <= 0 || d.view.clip_scale == 0 || !Invert(d.view.camera, inverse)) return false;
    auto it = last_.find(d.view.id);
    const SceneView& last = Reset() || it == last_.end() ? d.view : it->second;
    // this frame's view space to last frame's clip space
    float last_clip[16];
    Multiply(last.projection, last.camera, last_clip);
    Multiply(last_clip, inverse, out);
    out[16] = 1 / p[0];
    out[17] = 1 / p[5];
    out[18] = p[2];
    out[19] = p[6];
    // view z from reversed depth d: x / (1 - d - y), or a w buffer's w / (d + z), clip w being view z times clip_scale
    float* zp = out + 20;
    if (w_buffer_) {
        float scale = w_range_.near_w / (w_range_.far_w - w_range_.near_w);
        zp[0] = 0;
        zp[1] = 0;
        zp[2] = scale;
        zp[3] = scale * w_range_.far_w / d.view.clip_scale;
    } else {
        zp[0] = p[11] * zr;
        zp[1] = vp.min_z + p[10] * zr;
        zp[2] = 0;
        zp[3] = 0;
    }
    RECT r = ScaledViewportRect(vp, rt);
    out[24] = float(r.left);
    out[25] = float(r.top);
    out[26] = float(r.right - r.left);
    out[27] = float(r.bottom - r.top);
    out[28] = jitter_[0];
    out[29] = jitter_[1];
    out[30] = float(rt.w);
    out[31] = float(rt.h);
    return out[26] > 0 && out[27] > 0;
}

void LogTaa(const char* what) {
    static std::string last;
    if (what == last) return;
    last = what;
    LOGR("TAA: %s", what);
}

void CasConstants(float shift_x, float shift_y, const RECT& view, float out[kCasConstants]) {
    // AMD's default sharpness, the least ringing
    constexpr float kSharpness = 0.0f;
    // const1 as bits: -1 / lerp(8, 5, sharpness), its half pair unused, then 8
    const float p[kCasConstants] = {-1.0f / std::lerp(8.0f, 5.0f, kSharpness), 0, 8, 0, shift_x, shift_y, 0, 0,
                                    float(view.left), float(view.top), float(view.right), float(view.bottom)};
    std::copy(p, p + kCasConstants, out);
}

app::Renderer Renderer(app::Renderer setting) { return setting; }

std::unique_ptr<Backend> CreateRenderer(app::Renderer setting) {
    switch (setting) {
        case app::Renderer::D3D11: return CreateD3D11Backend();
        case app::Renderer::Vulkan: return CreateVulkanBackend();
        default: return CreateBackend();
    }
}

namespace {

constexpr uint32_t kDxt1 = 0x0C;
constexpr uint32_t kBlendOne = 1;  // D3DBLEND_ONE
// the game's explosion sprites, by their size and their level 0's bytes; where their bytes are, 0 while not loaded
struct Sprite {
    GlowKind kind;
    uint32_t side;
    uint64_t hash;
    uint32_t at;
};
Sprite g_sprites[] = {
    {GlowKind::Glow, 32, 0x98333F6ECC5D997Full, 0},
    {GlowKind::Flash, 64, 0xBE66418F8ED28C10ull, 0},
    // a puff of fire, then the fire's frames
    {GlowKind::Fire, 64, 0xD375E77B5AA6BAC7ull, 0},
    {GlowKind::Fire, 64, 0xC910E992A7A0D59Eull, 0},
    {GlowKind::Fire, 64, 0xB0B749EEE97B66FEull, 0},
    {GlowKind::Fire, 64, 0x2FD717E566476AE4ull, 0},
    {GlowKind::Fire, 64, 0xB6E8760F4E211927ull, 0},
    {GlowKind::Fire, 64, 0xD053293AD54DB91Bull, 0},
    {GlowKind::Fire, 64, 0xFFD353FD649039EEull, 0},
    {GlowKind::Fire, 64, 0xA28F70E232DB66FAull, 0},
    {GlowKind::Fire, 64, 0xA33367CF1BC533BBull, 0},
    {GlowKind::Fire, 64, 0xF764522A2CD4D054ull, 0},
    {GlowKind::Fire, 64, 0x94DE1738B5C9F14Bull, 0},
    {GlowKind::Fire, 64, 0xAD97DE718C7F63A7ull, 0},
    {GlowKind::Fire, 64, 0x694F80C70CB2AEABull, 0},
    {GlowKind::Fire, 64, 0x7F1465358BAB4640ull, 0},
    {GlowKind::Fire, 64, 0xB784E98EFC9034F3ull, 0},
    {GlowKind::Fire, 64, 0x4416C76BA1761937ull, 0},
    {GlowKind::Fire, 64, 0xA5636B84219E32E9ull, 0},
    {GlowKind::Fire, 64, 0xF3772727D3A98EE3ull, 0},
};
// the game draws its glow as bright as it is for its whole life, then not at all: it is drawn up over kGlowRise
// seconds and down to nothing by kGlowLife, about when the game drops it. Each explosion's on its own: its big glow
// stays where it started while it grows, a new one elsewhere is another explosion's. The small puffs drawn with the
// same picture go up and down with the nearest big glow on the screen.
constexpr float kGlowRise = 0.08f, kGlowLife = 0.7f;
constexpr auto kGlowGap = std::chrono::milliseconds(150);
constexpr float kBigGlow = 0.4f;    // across, over its distance (clip w): the big glow some 1.2 to 2, a puff 0.03 to 0.06
constexpr float kSameGlow = 0.2f;  // how far one big glow moves on the screen (NDC) from one draw to the next at most,
                                   // as the camera turns; two explosions nearer than that share a clock
struct Glowing {
    float x, y;  // its middle on the screen, NDC
    std::chrono::steady_clock::time_point start, last;
};
std::vector<Glowing> g_glowing;
float g_glow_now = 1;  // the last GlowDraw's

// the middle of a draw's positions (register 0) and half its widest side; false when they cannot be read
bool Middle(const Assembled& a, float (&at)[3], float& size) {
    constexpr uint32_t kMostVertices = 64;
    if (!(a.regs & 1) || !a.vertex_count || a.vertex_count > kMostVertices) return false;
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    auto take = [&](const float* v, int n) {
        for (int k = 0; k < 3; k++) {
            float x = k < n ? v[k] : 0;
            lo[k] = std::min(lo[k], x), hi[k] = std::max(hi[k], x);
        }
    };
    if (!a.vertices.empty()) {
        size_t step = size_t(std::popcount(a.regs)) * 4;  // register 0 first
        if (a.vertices.size() < step * a.vertex_count) return false;
        for (uint32_t v = 0; v < a.vertex_count; v++) take(&a.vertices[v * step], 3);
    } else {
        const VertexElement& e = a.elements[0];
        int n = e.format == DXGI_FORMAT_R32G32_FLOAT ? 2 : e.format == DXGI_FORMAT_R32G32B32_FLOAT || e.format == DXGI_FORMAT_R32G32B32A32_FLOAT ? 3 : 0;
        const VertexBuffer& vb = a.buffers[e.buffer];
        if (!n || !vb.src || !vb.stride || uint64_t(a.vertex_count) * vb.stride > vb.bytes) return false;
        for (uint32_t v = 0; v < a.vertex_count; v++) {
            float p[3];
            std::memcpy(p, vb.src + size_t(v) * vb.stride + e.offset, size_t(n) * sizeof(float));
            take(p, n);
        }
    }
    size = 0;
    for (int k = 0; k < 3; k++) at[k] = (lo[k] + hi[k]) / 2, size = std::max(size, (hi[k] - lo[k]) / 2);
    return std::isfinite(size);
}

float Brightness(float t) {
    float rise = std::clamp(t / kGlowRise, 0.0f, 1.0f);
    float fall = std::clamp((t - kGlowRise) / (kGlowLife - kGlowRise), 0.0f, 1.0f);
    rise = rise * rise * (3 - 2 * rise);
    return rise * (1 - fall * fall * (3 - 2 * fall));
}

}  // namespace

void NoteGlow(const TextureDesc& d, const uint8_t* guest) {
    bool square = d.width == d.height && !d.cube && guest;
    uint64_t hash = 0;
    for (Sprite& sprite : g_sprites) {
        if (square && d.width == sprite.side) {
            if (!hash) hash = Hash(guest, LevelSize(d, 0));
            if (hash == sprite.hash) {
                sprite.at = d.data;
                continue;
            }
        }
        if (d.data == sprite.at) sprite.at = 0;
    }
}

GlowKind GlowDraw(const State& s, const Assembled& a) {
    if (!s.textures[0] || !SimpleState(s, kMBlendEnable) || SimpleState(s, kMDestBlend) != kBlendOne) return GlowKind::None;
    TextureDesc d;
    if (!Describe(s.textures[0], d)) return GlowKind::None;
    auto it = std::ranges::find(g_sprites, d.data, &Sprite::at);
    if (it == std::end(g_sprites)) return GlowKind::None;
    // the fire is left as it is unless the backend can give it the depth (soft)
    bool open = !s.textures[kSoftStage] && s.rs[kRsZEnable] && !SimpleState(s, kMZWriteEnable);
    if (it->kind == GlowKind::Fire && !open) return GlowKind::None;
    if (it->kind == GlowKind::Glow) {
        auto now = std::chrono::steady_clock::now();
        std::erase_if(g_glowing, [&](const Glowing& g) { return now - g.last > kGlowGap; });
        // the game's quads are made round 0 and put in place by its program's c0 to c3 (s.vsc from 96), the model to
        // clip space. Unread, all are one big glow at the middle, as when one clock served them all.
        float at[3] = {}, size = 0, x = 0, y = 0;
        bool big = true;
        if (Middle(a, at, size) && (s.vs_handle & 1) && s.vs && !s.vs->program.empty()) {
            auto clip = [&](int r) {
                const auto& c = s.vsc[96 + size_t(r)];
                return c[0] * at[0] + c[1] * at[1] + c[2] * at[2] + c[3];
            };
            float w = clip(3);
            if (w > 1e-6f) {
                x = clip(0) / w, y = clip(1) / w;
                big = size * std::hypot(s.vsc[96][0], s.vsc[96][1], s.vsc[96][2]) / w > kBigGlow;
            }
        }
        Glowing* closest = nullptr;
        float best = 0;
        for (Glowing& g : g_glowing) {
            float d = std::hypot(x - g.x, y - g.y);
            if (!closest || d < best) closest = &g, best = d;
        }
        if (big) {
            if (!closest || best > kSameGlow) closest = &g_glowing.emplace_back(Glowing{x, y, now, now});
            closest->x = x, closest->y = y, closest->last = now;
        }
        g_glow_now = closest ? Brightness(std::chrono::duration<float>(now - closest->start).count()) : 0;
    }
    return it->kind;
}

float GlowBrightness() { return g_glow_now; }

}  // namespace gpu

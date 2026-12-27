#include "d3d/sky.h"

#include <chrono>
#include <cmath>
#include <cstring>

#include "common/options.h"
#include "core/log.h"
#include "d3d/sky_hlsl.h"
#include "d3d/surfaces.h"
#include "d3d/tv_static.h"

namespace gpu::sky {

namespace {

constexpr uint32_t kBlendOne = 1;

bool Insert(std::string& s, const char* at, const std::string& text, bool after) {
    size_t p = s.find(at);
    if (p == std::string::npos) return false;
    s.insert(after ? p + std::strlen(at) : p, text);
    return true;
}

constexpr const char* kOuts = "    float fogamt : TEXCOORD4;\n";

}  // namespace

bool Sunset(uint32_t part) {
    return part == uint32_t(surfaces::Kind::SunsetLeft) || part == uint32_t(surfaces::Kind::SunsetRight);
}

uint32_t Part(const State& s, const Assembled& a, uint32_t surface) {
    if (tv::Static(s, a)) return kTvStatic;
    const bool sunset = Sunset(surface);
    if (!sunset && (surface < uint32_t(surfaces::Kind::SkyStars) || surface > uint32_t(surfaces::Kind::SkyEarth))) return 0;
    if (!sunset && !game::Opt().space_sky) return 0;
    bool program = (s.vs_handle & 1) && s.vs && !s.vs->program.empty();
    if (!program || s.ps || !(a.regs & 1)) return 0;
    // a sun added to the stars, which have it already, adds nothing: PixelHlsl's black
    bool added = SimpleState(s, kMBlendEnable) && SimpleState(s, kMDestBlend) == kBlendOne;
    return added && surface == uint32_t(surfaces::Kind::SkySun) ? surface | kAdded : surface;
}

float Seconds() {
    constexpr float kClock = 3600;
    using Clock = std::chrono::steady_clock;
    static const Clock::time_point start = Clock::now();
    return std::fmod(std::chrono::duration<float>(Clock::now() - start).count(), kClock);
}

std::string VertexHlsl(std::string s, uint32_t part) {
    // a program's, or the fixed function's (only the static's screens)
    const char* place = Sunset(part) ? kSunsetVertexHlsl : kSkyVertexHlsl;
    bool placed = Insert(s, "    o.pos = q;\n", place, true) || Insert(s, "    o.pos = cp;\n", place, true);
    if (!Insert(s, kOuts, Sunset(part) ? kSunsetOutHlsl : kSkyOutHlsl, true) || !placed) {
        LOGE("renderer: a vertex shader no longer fits sky::VertexHlsl");
    }
    return s;
}

std::string PixelHlsl(std::string s, uint32_t part) {
    if (part == kTvStatic) return tv::PixelHlsl(std::move(s));
    if (Sunset(part)) {
        const size_t fetched = s.find("float4 t0 = "), end = fetched == std::string::npos ? fetched : s.find('\n', fetched);
        if (end == std::string::npos) {
            LOGE("renderer: a pixel shader no longer fits sky::PixelHlsl");
            return s;
        }
        const bool left = part == uint32_t(surfaces::Kind::SunsetLeft);
        s.insert(end + 1, std::string("t0.rgb = Sunset(t0.rgb, tc0.xy / tc0.w, ") + (left ? "1" : "-1") + ", i.sky_at, i.sky_sun);\n");
        Insert(s, "float4 main(VOut i, bool front", kSunsetHlsl, false);
        Insert(s, kOuts, kSunsetOutHlsl, true);
        return s;
    }
    const char* look = "outc = float4(SkyAt(sky_d, sky_px), 1);\n";
    if (part & kAdded) look = "outc = float4(0, 0, 0, 1);\n";
    bool earth = part == uint32_t(surfaces::Kind::SkyEarth);
    if (earth) look = "outc = SkyEarth(sky_d, outc, sky_px, surf.w);\n";
    size_t end = s.rfind("outc.rgb = saturate(outc.rgb);\n");
    if (end == std::string::npos) {
        LOGE("renderer: a pixel shader no longer fits sky::PixelHlsl");
        return s;
    }
    s.insert(end, std::string("float3 sky_d = normalize(i.sky_at);\n"
                              "float sky_px = max(length(ddx(sky_d)), length(ddy(sky_d)));\n") + look);
    // the outermost texels of a texture pack's quarters of the Earth are dark: a line where they meet
    if (earth) {
        constexpr const char* kCoordinates = "    float4 tc0 = i.tc0, tc1 = i.tc1, tc2 = i.tc2, tc3 = i.tc3;\n";
        Insert(s, kCoordinates, "    tc0.xy = clamp(tc0.xy / tc0.w, 0.005, 0.995) * tc0.w;\n", true);
    }
    if (!Insert(s, kOuts, kSkyOutHlsl, true) || !Insert(s, "float4 main(VOut i, bool front", kSkyHlsl, false)) {
        LOGE("renderer: a pixel shader no longer fits sky::PixelHlsl");
    }
    return s;
}

}  // namespace gpu::sky

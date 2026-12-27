#include "d3d/sky.h"

#include <atomic>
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

using Clock = std::chrono::steady_clock;
std::atomic<int64_t> g_island{0};  // when its sky was last drawn, in milliseconds

int64_t Now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

// Where the sun stands, 1500 m away at the level's Light1AngleY and Sunheight, and its colour in the haze.
struct IslandSun {
    const char* way;
    const char* haze;
};
constexpr IslandSun kIslandSuns[] = {
    {"float3(-1426.6, 500, -463.5)", "float3(1, 0.92, 0.80)"},   // the drive: 252 degrees
    {"float3(-803.7, 340, -1266.5)", "float3(1, 0.52, 0.16)"},   // the flight: 212.4
    {"float3(-722.6, 500, -1314.5)", "float3(1, 0.52, 0.16)"},   // the last part: 208.8
};

}  // namespace

bool Sunset(uint32_t part) {
    return part == uint32_t(surfaces::Kind::SunsetLeft) || part == uint32_t(surfaces::Kind::SunsetRight);
}

bool Island(uint32_t part) {
    part &= ~kClouds;
    return part >= uint32_t(surfaces::Kind::IslandSkyA) && part <= uint32_t(surfaces::Kind::IslandSkyC);
}

bool IslandLately() { return Now() - g_island.load(std::memory_order_relaxed) < 500; }

uint32_t Part(const State& s, const Assembled& a, uint32_t surface) {
    if (tv::Static(s, a)) return kTvStatic;
    if (Island(surface)) {
        if (!(s.vs_handle & 1) || !s.vs || s.vs->program.empty() || !(a.regs & 1)) return 0;
        // a flat picture drawn with the clouds' still set on a stage it doesn't use; the sky leaves no depth
        if (SimpleState(s, kMZWriteEnable)) return 0;
        const bool clouds = SimpleState(s, kMBlendEnable);
        if (clouds && SimpleState(s, kMDestBlend) == kBlendOne) return 0;  // over a sky that has the sun
        g_island.store(Now(), std::memory_order_relaxed);
        return clouds ? surface | kClouds : surface;
    }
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
    static const Clock::time_point start = Clock::now();
    return std::fmod(std::chrono::duration<float>(Clock::now() - start).count(), kClock);
}

std::string VertexHlsl(std::string s, uint32_t part) {
    if (Island(part)) {
        // the driving game's programs: the model's rows to the world and to the view, then the projection's, whose last
        // tells where they start
        const bool later = s.find("clip_wr = ((c[15])") != std::string::npos;
        const bool sky = later || s.find("clip_wr = ((c[11])") != std::string::npos;
        // a flat picture's program, drawn with the sky's texture still set: no way to look, and IslandSun leaves it
        const std::string way = sky ? std::string("    {\n        const int first = ") + (later ? "4" : "0") + ";\n" + kIslandVertexHlsl
                                    : "    o.sky_at = 0;\n";
        const bool placed = Insert(s, "    o.pos = q;\n", way, true);
        if (!Insert(s, kOuts, kSkyOutHlsl, true) || !placed) {
            LOGE("renderer: a vertex shader no longer fits sky::VertexHlsl");
        }
        return s;
    }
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
    if (Island(part)) {
        const IslandSun& sun = kIslandSuns[(part & ~kClouds) - uint32_t(surfaces::Kind::IslandSkyA)];
        const std::string call = std::string("outc.rgb = IslandSun(outc.rgb, i.pos.xy, i.sky_at, ") + sun.way + ", " +
                                 sun.haze + ", " + (part & kClouds ? "true" : "false") + ");\n";
        const size_t end = s.rfind("outc.rgb = saturate(outc.rgb);\n");
        if (end != std::string::npos) s.insert(end, call);
        if (end == std::string::npos || !Insert(s, kOuts, kSkyOutHlsl, true) ||
            !Insert(s, "float4 main(VOut i, bool front", kIslandHlsl, false)) {
            LOGE("renderer: a pixel shader no longer fits sky::PixelHlsl");
        }
        return s;
    }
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

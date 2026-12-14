#include "d3d/dynamic_lights.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string_view>
#include <unordered_map>

#include "common/options.h"
#include "core/log.h"
#include "d3d/dynamic_lights_hlsl.h"

namespace gpu::lights {

namespace {

constexpr float kFade = 2.0f / 256;  // the programs' own: a light's fourth number times this, times the distance squared

struct View {
    float glow[3];
    std::array<Beam, kBeams> beams;
    int count;
};

// the renderer is a few frames behind the game: its constants tell which of these they are from
std::mutex g_lock;
std::array<View, 16> g_views{};
size_t g_next = 0;
std::atomic<bool> g_vehicle{false};

bool InsertAfter(std::string& s, std::string_view at, const std::string& text) {
    size_t p = s.find(at);
    if (p == std::string::npos) return false;
    s.insert(p + at.size(), text);
    return true;
}

std::string Constant(uint32_t i) { return "(c[" + std::to_string(i) + "]).xyzw"; }

// The four lights' x, y and z less the corner's place, which is the model's matrix by rows times the position:
// A's x row and B's first row, or nothing
uint32_t FindLights(const std::string& s) {
    constexpr std::string_view kLess = ").xyzw) + (-(R";
    for (size_t at = s.find(kLess); at != std::string::npos; at = s.find(kLess, at + 1)) {
        size_t name = at + kLess.size(), close = s.find(").", name);
        if (close == std::string::npos || s.compare(close, 8, ").xxxx))") != 0) continue;
        size_t open = s.rfind("c[", at);
        if (open == std::string::npos || at - open > 6) continue;
        uint32_t first = uint32_t(std::atoi(s.c_str() + open + 2));
        auto less = [&](uint32_t i, const char* part) {
            size_t p = s.find("(" + Constant(i) + ") + (-(R");
            return p != std::string::npos && s.compare(s.find(").", p + 18) + 1, 5, part) == 0;
        };
        bool four = less(first + 1, ".yyyy") && less(first + 2, ".zzzz") &&
                    s.find("(-" + Constant(first + 3) + ")") != std::string::npos;
        for (uint32_t k = 0; k < kMost; k++) four = four && s.find("((" + Constant(first + 4 + k) + "), ((R") != std::string::npos;
        if (!four) continue;
        // the register's last write before: "dot(((R3).xyzw), ((c[B]).xyzw)).xxxx;", then "R4.x = mr.x"
        size_t set = s.rfind("R" + s.substr(name, close - name) + ".x = mr.x;", at);
        if (set == std::string::npos) continue;
        size_t row = s.rfind("((c[", set), line = s.rfind("precise float4 mr = ", set);
        if (row == std::string::npos || line == std::string::npos || row < line || s.compare(line + 20, 4, "dot(") != 0) continue;
        return first | uint32_t(std::atoi(s.c_str() + row + 4)) << 8 | 1u << 16;
    }
    return 0;
}

uint32_t First(uint32_t lit) { return lit & 0xFF; }
uint32_t Model(uint32_t lit) { return lit >> 8 & 0xFF; }

}  // namespace

void Headlights(const float glow[3], const Beam* beams, int count) {
    std::lock_guard hold(g_lock);
    View& v = g_views[g_next++ % g_views.size()];
    std::memcpy(v.glow, glow, sizeof(v.glow));
    v.count = std::min(count, kBeams);
    std::copy_n(beams, v.count, v.beams.begin());
}

void InVehicle() { g_vehicle = true; }

uint32_t Lit(const State& s, const Assembled& a, bool scene) {
    if (!scene || !g_vehicle || !game::Opt().dynamic_lighting || !s.ps) return 0;
    if (!(s.vs_handle & 1) || !s.vs || s.vs->program.empty()) return 0;
    static std::unordered_map<uint64_t, uint32_t> found;  // by the program's hash, on the renderer's thread
    auto it = found.find(s.vs->hash);
    if (it == found.end()) {
        it = found.emplace(s.vs->hash, FindLights(VertexProgramHlsl(s.vs->program, a.regs, a.decode))).first;
    }
    uint32_t lit = it->second;
    if (!lit) return 0;
    for (uint32_t k = 0; k < kMost; k++) {
        const float* colour = s.vsc[First(lit) + 4 + k].data();
        if (s.vsc[First(lit) + 3][k] > 0 && (colour[0] > 0 || colour[1] > 0 || colour[2] > 0)) return lit;
    }
    return 0;
}

void FillConstants(const State& s, uint32_t lit, float (*out)[4]) {
    const auto* c = &s.vsc[First(lit)];
    std::memset(out, 0, sizeof(float) * 4 * kConstants);
    std::lock_guard hold(g_lock);
    for (int k = 0; k < kMost; k++) {
        const float at[3] = {c[0][k], c[1][k], c[2][k]};
        out[k][0] = at[0], out[k][1] = at[1], out[k][2] = at[2];
        out[k][3] = c[3][k] * kFade;
        std::memcpy(out[kMost + k], c[4 + k].data(), sizeof(float) * 3);
        for (const View& v : g_views) {
            constexpr float kSame = 1e-3f;
            bool same = v.count > 0 && std::fabs(v.glow[0] - at[0]) + std::fabs(v.glow[1] - at[1]) + std::fabs(v.glow[2] - at[2]) < kSame;
            if (!same) continue;
            for (int i = 0; i < 3; i++) out[kMost + k][i] = 0;
            static_assert(sizeof(Beam) == sizeof(float) * 8);
            std::memcpy(out[kMost * 2], v.beams.data(), sizeof(Beam) * size_t(v.count));
            break;
        }
    }
}

std::string VertexHlsl(std::string s, uint32_t lit) {
    // the game's own four add nothing
    for (uint32_t k = 0; k < kMost; k++) {
        std::string from = "((" + Constant(First(lit) + 4 + k) + "), ((R";
        size_t p = s.find(from);
        if (p != std::string::npos) s.replace(p, from.size(), "(((float4(0, 0, 0, 0)).xyzw), ((R");
    }
    std::string m[3];
    for (uint32_t i = 0; i < 3; i++) m[i] = "dot(i.v0, c[" + std::to_string(Model(lit) + i) + "])";
    bool fits = InsertAfter(s, "    float fogamt : TEXCOORD4;\n", kOutHlsl);
    fits = fits && InsertAfter(s, "    o.pos = q;\n", "    o.lit_at = float3(" + m[0] + ", " + m[1] + ", " + m[2] + ");\n");
    if (!fits) LOGE("renderer: a vertex shader no longer fits lights::VertexHlsl");
    return s;
}

std::string PixelHlsl(std::string s) {
    constexpr std::string_view kMain = "float4 main(VOut i, bool front";
    size_t entry = s.find(kMain);
    bool fits = entry != std::string::npos;
    if (fits) s.insert(entry, kLightsHlsl);
    fits = fits && InsertAfter(s, "    float4 v0 = i.d0, v1 = i.d1;\n",
                               "    v0.rgb = saturate(v0.rgb + LightsAt(i.lit_at, tc0.xy / tc0.w + texsize[0].zw));\n");
    fits = fits && InsertAfter(s, "    float fogamt : TEXCOORD4;\n", kOutHlsl);
    if (!fits) LOGE("renderer: a pixel shader no longer fits lights::PixelHlsl");
    return s;
}

}  // namespace gpu::lights

#include "d3d/gold.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include "common/options.h"
#include "core/log.h"
#include "d3d/gold_hlsl.h"

namespace gpu::gold {

namespace {

// the vertex programs' registers: every one has the normal in v1, as it is in the model, and puts the model into
// clip space with the rows c96 to c99; with bone numbers in v4 the model is skinned first
constexpr uint32_t kPositionAndNormal = 1 << 0 | 1 << 1;
constexpr uint32_t kBones = 1 << 4;
constexpr uint32_t kBlendOne = 1;
constexpr uint64_t kRoomDraws = 60;  // drawn since the copy of the scene, when another is worth it

bool InsertAfter(std::string& s, const char* at, const char* text) {
    size_t p = s.find(at);
    if (p == std::string::npos) return false;
    s.insert(p + std::strlen(at), text);
    return true;
}

bool InsertBefore(std::string& s, const char* at, const char* text) {
    size_t p = s.find(at);
    if (p == std::string::npos) return false;
    s.insert(p, text);
    return true;
}

// a draw's mesh: the passes over it share its vertices and its size, not the order of its indices
uint64_t MeshKey(const State& s, uint32_t count) {
    uint64_t parts[2] = {uint64_t(s.streams[0].vb) << 32 | count, s.base_vertex};
    return Hash(parts, sizeof(parts));
}

}  // namespace

std::string VertexHlsl(std::string s) {
    if (!InsertAfter(s, "    float fogamt : TEXCOORD4;\n", kGoldOutHlsl) ||
        !InsertAfter(s, "    o.pos = q;\n", kGoldVertexHlsl)) {
        LOGE("renderer: a vertex shader no longer fits gold::VertexHlsl");
    }
    return s;
}

std::string PixelHlsl(std::string s) {
    if (!InsertAfter(s, "    float fogamt : TEXCOORD4;\n", kGoldOutHlsl) ||
        !InsertBefore(s, "float4 main(VOut i, bool front", kGoldPixelHlsl) ||
        !InsertBefore(s, "float4 outc = ", "cur.rgb = Gold(i, t0.rgb, v0.rgb);\n")) {
        LOGE("renderer: a pixel shader no longer fits gold::PixelHlsl");
    }
    return s;
}

bool Guns::Metal(const State& s, const Assembled& a, uint32_t surface, uint32_t count, uint64_t present) {
    if (surface != uint32_t(surfaces::Kind::Gold) || !game::Opt().gold_shine) return false;
    bool program = (s.vs_handle & 1) && s.vs && !s.vs->program.empty();
    // a pixel shader of the game's own, or a picture in the stage the scene's copy needs: drawn as it is
    if (!program || s.ps || s.textures[kRoomStage] || (a.regs & kPositionAndNormal) != kPositionAndNormal ||
        (a.regs & kBones)) {
        return false;
    }
    if (std::exchange(drawn_present_, present) != present) drawn_.clear();
    uint64_t mesh = MeshKey(s, count);
    if (std::ranges::find(drawn_, mesh) == drawn_.end()) drawn_.push_back(mesh);
    return true;
}

bool Guns::OwnShine(const State& s, uint32_t count, uint64_t present) const {
    if (drawn_.empty() || drawn_present_ != present || !game::Opt().gold_shine) return false;
    if (!SimpleState(s, kMBlendEnable) || SimpleState(s, kMDestBlend) != kBlendOne) return false;
    if (SimpleState(s, kMZWriteEnable)) return false;
    return std::ranges::find(drawn_, MeshKey(s, count)) != drawn_.end();
}

bool Guns::NeedsRoom(const State& s, uint64_t present) {
    Room now{present, g_perf.draws, s.rt.data, uint32_t(s.viewport.x), uint32_t(s.viewport.y)};
    bool same = now.present == room_.present && now.target == room_.target && now.x == room_.x && now.y == room_.y;
    // g_perf counts from 0 again every second
    if (same && now.draws >= room_.draws && now.draws - room_.draws < kRoomDraws) return false;
    room_ = now;
    return true;
}

}  // namespace gpu::gold

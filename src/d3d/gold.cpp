#include "d3d/gold.h"

#include <algorithm>
#include <cstring>
#include <string_view>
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
constexpr uint32_t kSourceAlpha = 0x302;
constexpr uint32_t kInverseSourceAlpha = 0x303;
// drawn since the copy of the scene, when another is worth it: steel is too faint to show what is missing
constexpr uint64_t kRoomDraws = 60;
constexpr uint64_t kSteelRoomDraws = 400;
constexpr uint64_t kPaneRoomDraws = 200;

// where a whole gun's texture has plastic, rubber or paint: left, top, right, bottom
std::string_view Plastic(uint32_t metal) {
    switch (surfaces::Kind(metal)) {
        case surfaces::Kind::SteelPpk: return "float4(0.13, 0.38, 0.37, 1)";
        case surfaces::Kind::SteelP99: return "float4(0, 0.17, 0.36, 0.29), float4(0.5, 0.17, 1, 1)";
        case surfaces::Kind::SteelGlock: return "float4(0.33, 0.17, 1, 0.58), float4(0, 0.56, 0.4, 1)";
        case surfaces::Kind::SteelMac: return "float4(0.1, 0.21, 1, 0.52)";
        case surfaces::Kind::SteelMp5: return "float4(0.34, 0.75, 1, 1), float4(0.62, 0.25, 1, 0.49)";
        case surfaces::Kind::SteelFamas: return "float4(0, 0, 1, 0.73)";
        case surfaces::Kind::SteelHeldFamas:
            return "float4(0, 0.28, 0.88, 0.385), float4(0.25, 0.6, 0.75, 0.74), float4(0.83, 0.385, 1, 0.75)";
        case surfaces::Kind::SteelSpas: return "float4(0, 0.68, 0.92, 1)";
        case surfaces::Kind::SteelEagle: return "float4(0.7, 0.5, 1, 0.93), float4(0, 0.68, 0.62, 1)";
        case surfaces::Kind::SteelMgl: return "float4(0.42, 0.3, 1, 1)";
        case surfaces::Kind::SteelSniper: return "float4(0, 0, 1, 0.48), float4(0.66, 0.48, 1, 0.85)";
        case surfaces::Kind::SteelPc: return "float4(0, 0.565, 1, 1)";
        case surfaces::Kind::SteelPcP99:
            return "float4(0, 0.395, 1, 0.5), float4(0.25, 0.49, 1, 0.68), float4(0.63, 0.67, 1, 1)";
        case surfaces::Kind::SteelSg: return "float4(0, 0, 1, 0.42)";  // tools/gadgets/make_weapons.py's pictures
        case surfaces::Kind::SteelRwEagle: return "float4(0, 0.66, 0.29, 1), float4(0.72, 0.79, 0.87, 0.97)";
        default: return {};
    }
}

constexpr uint32_t kShareShift = 8, kDetailShift = 16, kKindMask = 0xFF;

bool IsSteel(uint32_t surface) {
    return (surface >= uint32_t(surfaces::Kind::Steel) && surface <= uint32_t(surfaces::Kind::SteelPcP99)) ||
           surface == uint32_t(surfaces::Kind::SteelRwEagle) || surface == uint32_t(surfaces::Kind::SteelSg) ||
           surface == uint32_t(surfaces::Kind::SteelOwn);
}

// a gun with the glass of its scope on its texture is steel round the glass
uint32_t AsMetal(uint32_t surface) {
    switch (surfaces::Kind(surface)) {
        case surfaces::Kind::LensSniper: return uint32_t(surfaces::Kind::SteelSniper);
        case surfaces::Kind::LensGrenade: return uint32_t(surfaces::Kind::SteelMgl);
        case surfaces::Kind::LensMinigun: return uint32_t(surfaces::Kind::Steel);
        case surfaces::Kind::LensSg: return uint32_t(surfaces::Kind::SteelSg);
        case surfaces::Kind::LensRifle:
        case surfaces::Kind::LensRocket: return uint32_t(surfaces::Kind::Steel);
        default: return surface;
    }
}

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

std::string PixelHlsl(std::string s, uint32_t metal) {
    std::string code = kGoldPixelHlsl;
    uint32_t share = metal >> kShareShift & kKindMask, detail = metal >> kDetailShift;
    metal &= kKindMask;
    if (IsSteel(metal)) {
        std::string_view plastic = Plastic(metal);
        code += "static const float4 kPlastic[] = {" + std::string(plastic.empty() ? "float4(0, 0, 0, 0)" : plastic) +
                "};\nstatic const int kPlastics = " +
                std::to_string(std::ranges::count(plastic, '(')) + ";\nstatic const float kShare = " +
                std::to_string(share) + " / 100.0;\n" + kSteelPixelHlsl;
        if (detail) code += "static const int kDetail = " + std::to_string(detail) + ";\n" + kDetailPixelHlsl;
    }
    bool pane = metal == uint32_t(surfaces::Kind::Pane);
    if (pane) code += kPaneHlsl;
    std::string call = pane             ? "cur = Pane(i, cur);\n"
                       : !IsSteel(metal) ? "cur.rgb = Gold(i, t0.rgb, v0.rgb);\n"
                       : share           ? "cur.rgb = Steel(i, cur.rgb, t0.rgb, v0.rgb);\n"
                                         : "";
    if (detail) call += "cur.rgb = Detail(i, cur.rgb, v0.rgb);\n";
    if (!InsertAfter(s, "    float fogamt : TEXCOORD4;\n", kGoldOutHlsl) ||
        !InsertBefore(s, "float4 main(VOut i, bool front", code.c_str()) || !InsertBefore(s, "float4 outc = ", call.c_str())) {
        LOGE("renderer: a pixel shader no longer fits gold::PixelHlsl");
    }
    return s;
}

bool Fits(const State& s, const Assembled& a) {
    bool program = (s.vs_handle & 1) && s.vs && !s.vs->program.empty();
    // a pixel shader of the game's own, or a picture in the stage the scene's copy needs: drawn as it is
    return program && !s.ps && !s.textures[kRoomStage] && (a.regs & kPositionAndNormal) == kPositionAndNormal &&
           !(a.regs & kBones);
}

uint32_t Guns::Metal(const State& s, const Assembled& a, uint32_t surface, uint32_t count, uint64_t present) {
    room_draws_ = kRoomDraws;
    surface = AsMetal(surface);
    if (surface == uint32_t(surfaces::Kind::Pane)) {
        bool clear = SimpleState(s, kMBlendEnable) && SimpleState(s, kMSrcBlend) == kSourceAlpha &&
                     SimpleState(s, kMDestBlend) == kInverseSourceAlpha;
        if (!game::Opt().glass_shine || !clear || !Fits(s, a)) return 0;
        room_draws_ = kPaneRoomDraws;
        return surface;
    }
    bool steel = IsSteel(surface);
    uint32_t share = surface == uint32_t(surfaces::Kind::SteelBomb) ? 100 : steel_share_;
    if (surface == uint32_t(surfaces::Kind::SteelRwEagle)) share = std::min(steel_share_ * 3, 100u);  // polished, more than the rest (his ask)
    uint32_t detail = detail_;  // no matter of the settings, and round parts of any texture
    if (detail && !steel) surface = uint32_t(surfaces::Kind::Steel), steel = true, share = 0;
    if (detail && !game::Opt().steel_shine) share = 0;
    if (!detail && !(steel && game::Opt().steel_shine && share) && !(surface == uint32_t(surfaces::Kind::Gold) && game::Opt().gold_shine)) {
        return 0;
    }
    if (!Fits(s, a)) return 0;
    if (steel) {  // the game's own shine stays over it
        room_draws_ = kSteelRoomDraws;
        return surface | share << kShareShift | detail << kDetailShift;
    }
    if (std::exchange(drawn_present_, present) != present) drawn_.clear();
    uint64_t mesh = MeshKey(s, count);
    if (std::ranges::find(drawn_, mesh) == drawn_.end()) drawn_.push_back(mesh);
    return surface;
}

bool Guns::OwnShine(const State& s, uint32_t count, uint64_t present) const {
    if (drawn_.empty() || drawn_present_ != present) return false;
    if (!SimpleState(s, kMBlendEnable) || SimpleState(s, kMDestBlend) != kBlendOne) return false;
    if (SimpleState(s, kMZWriteEnable)) return false;
    return std::ranges::find(drawn_, MeshKey(s, count)) != drawn_.end();
}

Guns::Room Guns::Now(const State& s, uint64_t present) {
    return {present, g_perf.draws, s.rt.data, uint32_t(s.viewport.x), uint32_t(s.viewport.y)};
}

bool Guns::StartsGun(const State& s, uint64_t present) const {
    const auto& o = game::Opt();
    return own_gun_ && (o.scope_glass || o.steel_shine || o.gold_shine) && !Now(s, present).SameView(gun_room_);
}

bool Guns::NeedsRoom(const State& s, uint64_t present) {
    Room now = Now(s, present);
    bool same = now.SameView(room_);
    if (own_gun_) {  // a later copy would have the gun in it
        if (now.SameView(gun_room_)) return false;
        gun_room_ = room_ = now;
        return true;
    }
    // g_perf counts from 0 again every second
    if (same && now.draws >= room_.draws && now.draws - room_.draws < room_draws_) return false;
    room_ = now;
    return true;
}

}  // namespace gpu::gold

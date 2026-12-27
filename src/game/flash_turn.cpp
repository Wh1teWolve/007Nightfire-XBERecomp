#include "game/flash_turn.h"

#include <cmath>
#include <numbers>

#include "game/bones.h"
#include "game/gadget_body.h"
#include "game/scene_pass.h"
#include "kernel/memory.h"

namespace {

using bones::V;
using kernel::G;

constexpr uint32_t kVertices = 8, kFlashVertices = 48;
struct Flash {
    const char* mesh;
    int across, up;  // its planes stand on these two of its axes
};
constexpr Flash kFlashes[] = {{"Ruger_Muz", 0, 1}, {"Laser_Muz_3rd", 0, 1}, {"Pistol_Muz", 1, 2}};
constexpr float kQuarter = std::numbers::pi_v<float> / 2;
constexpr float kLeast = 0.28f;  // of a quarter turn, from the eyes to either flame

V Eyes() {
    V eyes{};
    for (uint32_t row = 0; row < 3; row++) {
        auto at = [&](uint32_t i) { return G<float>(game::kCamera + (row * 4 + i) * 4); };
        eyes = eyes - V{at(0), at(1), at(2)} * at(3);
    }
    return eyes;
}

}  // namespace

uint32_t game::FlashMatrix(uint32_t mesh, uint32_t matrix) {
    const uint32_t record = MeshRecord(mesh);
    if (!record || kernel::R32(record + kVertices) != kFlashVertices) return matrix;
    for (const Flash& flash : kFlashes) {
        if (!MeshNamed(record, flash.mesh)) continue;
        bones::M m = bones::Load(matrix);
        const V x = m.r[flash.across], y = m.r[flash.up], away = Eyes() - m.t;
        const float quarters = std::atan2(bones::Dot(y, away), bones::Dot(x, away)) / kQuarter, part = quarters - std::floor(quarters);
        const float turn = (part - (kLeast + part * (1 - 2 * kLeast))) * kQuarter;
        m.r[flash.across] = x * std::cos(turn) + y * std::sin(turn);
        m.r[flash.up] = y * std::cos(turn) - x * std::sin(turn);
        static const uint32_t turned = mem::AllocSystem(bones::kMatrixSize + 4);
        bones::Store(turned, m);
        return turned;
    }
    return matrix;
}

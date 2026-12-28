#include "game/keypad_model.h"

#include <array>

#include "common/options.h"
#include "game/bones.h"
#include "game/fpsfixes/animated_textures.h"
#include "game/fpsfixes/step.h"
#include "game/gadget_body.h"
#include "game/weapon_models.h"
#include "kernel/memory.h"

namespace {

using kernel::R32;

enum class Look : size_t { Silver, Grey, Red };
enum class State : size_t { Dark, Locked, Open };  // dark: locked, between two blinks
constexpr size_t kLooks = 3, kStates = 3, kLayers = 2;  // a layer: the case, or what shines on it
constexpr size_t Part(Look look, State state, size_t layer) { return (size_t(look) * kStates + size_t(state)) * kLayers + layer; }

constexpr auto kParts = [] {
    std::array<game::GadgetBody::Part, kLooks * kStates * kLayers> parts{};
    for (size_t i = 0; i < parts.size(); i++) parts[i] = {"keypad", false, i % kLayers == 1};
    return parts;
}();
game::GadgetBody g_keypads("keypads", L"keypads.pcg", 0x3150594B /* "KYP1" */, nullptr, kParts);

Look LookHere() {
    constexpr uint32_t kLevel = 0x1F658C, kNightShift = 0x07000009, kNightShiftEnd = 0x0700000B;
    constexpr uint32_t kPhoenixFire = 0x07000011, kPhoenixFireEnd = 0x07000012, kCountdown = 0x07000014, kCountdownEnd = 0x07000016;
    const uint32_t level = R32(kLevel);
    if (level >= kCountdown && level <= kCountdownEnd) return Look::Red;
    const bool phoenix = (level >= kNightShift && level <= kNightShiftEnd) || (level >= kPhoenixFire && level <= kPhoenixFireEnd);
    return phoenix ? Look::Silver : Look::Grey;
}

// the game's red light is two pictures, lit and dark
bool Lit() {
    constexpr uint32_t kFramesEach = 20;
    game::TextureClock clock;
    return R32(game::kFrameCount) / kFramesEach % 2 == 0;
}

}  // namespace

uint32_t game::KeypadModel(X86Context& ctx, uint32_t record, uint32_t matrix, WeaponDraw* draws) {
    constexpr uint32_t kId = 0x04, kVertexCount = 0x08, kVertices = 58;
    constexpr uint32_t kLockedMesh = 0x2000377, kOpenMesh = 0x2000378;
    const uint32_t id = R32(record + kId);
    if ((id != kLockedMesh && id != kOpenMesh) || R32(record + kVertexCount) != kVertices) return 0;
    if (!Opt().modern_terminals || !g_keypads.Here()) return 0;
    const State state = id == kOpenMesh ? State::Open : Lit() ? State::Locked : State::Dark;
    const bones::M at = bones::Load(matrix);
    for (size_t layer = 0; layer < kLayers; layer++) {
        const uint32_t ours = g_keypads.Made(ctx, Part(LookHere(), state, layer), record);
        if (!ours) return 0;
        draws[layer] = {ours, at};
    }
    return kLayers;
}

void game::FreeKeypadModels(X86Context& ctx) { g_keypads.Free(ctx); }
void game::ForgetKeypadBuffers() { g_keypads.ForgetBuffers(); }

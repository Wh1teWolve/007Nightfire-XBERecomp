// The phone's own body: see phone_model.h. The way it opens is the game's; the antenna is on the half with the screen, and
// the game's own part for it draws nothing. The screen wears the game's texture of it, which gadget_screens.cpp draws on.
#include "game/phone_model.h"

namespace {

constexpr char kAntenna[] = "Grapple";  // as the game calls it

enum : size_t { kBase, kScreen, kKeys, kShining };  // in the file's order
constexpr game::GadgetBody::Part kParts[] = {
    {"CellPhoneBase"}, {"CellPhoneBase_GLOW", true}, {"CellphoneFlip"}, {"CellphoneFlip_GLOW", false, true}};
game::GadgetBody g_body("phone", L"phone.pcg", 0x314E4850 /* "PHN1" */, "GLASS_CellPhoneScreenA_REV1", kParts);

}  // namespace

game::GadgetPart game::PhoneBody(X86Context& ctx, uint32_t mesh) {
    const uint32_t record = MeshRecord(mesh);
    if (!record || !g_body.Here()) return {};
    if (MeshNamed(record, kAntenna)) return {.changes = g_body.MadeAlready(kBase) != 0};
    for (size_t i = 0; i < std::size(kParts); i++) {
        if (!MeshNamed(record, kParts[i].mesh)) continue;
        const uint32_t ours = g_body.Made(ctx, i, record);
        return {.changes = ours != 0, .mesh = ours};
    }
    return {};
}

game::PhoneScreen game::PhoneGlass() {
    if (g_body.MadeAlready(kScreen)) return {0.098f, 0.104f, 0.010f};  // as SCREEN in make_phone.py
    return {0.0817f, 0.0777f, 0};
}

void game::FreePhoneBody(X86Context& ctx) { g_body.Free(ctx); }
void game::ForgetPhoneBuffers() { g_body.ForgetBuffers(); }

// A computer player holding the knife runs at its enemy instead of keeping its distance, until game::KnifeBot's lunge
// (weapon_fixes.cpp) can reach. A bot's fight goes by three distances of its own, drawn when it comes in: inside the
// first it backs away (state 0xD7), inside the second it stops to shoot (0xCF to 0xD2) instead of coming on (0xD0),
// and inside the third it stays where it stands. The game itself makes them short for one going after a flag (0x1C690)
// and puts its own back now and then (0x1C6C0); for one with the knife they are made short here and kept so, and it
// sprints where it would walk or run (lan_match.cpp's 0x341C0).
#include "game/knife_rush.h"

#include <algorithm>
#include <array>

#include "common/guest_call.h"
#include "game/knife.h"
#include "game/lan_match.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kHand = 0xB8, kInHand = 0x52, kOwn = 0xBC, kType = 0xDB;
constexpr uint8_t kComputer = 2;
constexpr uint32_t kBackAway = 0xD0, kStopAt = 0xD4, kStayAt = 0xE0;  // floats, metres, in its own
constexpr uint32_t kBrain = 0x974, kWeaponInUse = 0x75C;              // byte, in its brain
constexpr uint32_t kOwnDistances = 0x1C6C0;                           // cdecl (its own): its own distances again
constexpr float kNever = 0.0f, kClose = 1.0f, kStay = 1.5f;

std::array<uint32_t, 16> g_rushing{};  // own data of those made to run at it

// record 0x46 is the knife only in a match that has it: the missions lend it to a PC gun (the silenced MP9 or MAC-10),
// whose guards must neither rush nor have their distances put back from a brain a dead one no longer has
bool KnifeInHand(uint32_t object) {
    if (!game::KnifeInPlay()) return false;
    uint32_t hand = R32(object + kHand);
    return hand && G<uint8_t>(hand + kInHand) == game::kKnifeRecord;
}

void Rush(uint32_t own) {
    G<float>(own + kBackAway) = kNever;
    G<float>(own + kStopAt) = kClose;
    G<float>(own + kStayAt) = kStay;
}

}  // namespace

void game::KnifeRush(X86Context& ctx, uint32_t object) {
    if (!game::KnifeInPlay()) return g_rushing.fill(0);  // none left from a match for a later level's addresses
    if (!object || G<uint8_t>(object + kType) != kComputer || LanPuppet(object)) return;
    uint32_t own = R32(object + kOwn);
    if (!own) return;
    auto marked = std::find(g_rushing.begin(), g_rushing.end(), own);
    if (KnifeInHand(object)) {
        Rush(own);
        if (marked == g_rushing.end())
            if (auto free = std::find(g_rushing.begin(), g_rushing.end(), 0u); free != g_rushing.end()) *free = own;
        return;
    }
    if (marked == g_rushing.end()) return;
    *marked = 0;
    if (!R32(own + kBrain)) return;  // a dead one's brain is gone: 0x1C6C0 would read through nothing
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kOwnDistances, {own});
    ctx = before;
}

uint32_t game::KnifeRushPosture(uint32_t object, uint32_t posture) {
    constexpr uint32_t kWalk = 0x08, kRun = 0x1E, kSprint = 0x1F;
    if ((posture != kWalk && posture != kRun) || !object || G<uint8_t>(object + kType) != kComputer) return posture;
    return KnifeInHand(object) && !LanPuppet(object) ? kSprint : posture;
}

// a computer player's own distances put back, cdecl (its own): not while it holds the knife
X86_EXTERN_FUNC(__imp__sub_0001C6C0);
X86_FUNC(sub_0001C6C0) {
    uint32_t own = R32(ctx.esp + 4);
    uint32_t brain = own ? R32(own + kBrain) : 0;
    if (brain && game::KnifeInPlay() && G<uint8_t>(brain + kWeaponInUse) == game::kKnifeRecord) {
        Rush(own);
        return kernel::Return(ctx, 0, 0);
    }
    __imp__sub_0001C6C0(ctx, base);
}

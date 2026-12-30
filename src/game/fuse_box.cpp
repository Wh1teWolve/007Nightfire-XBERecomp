// A box whose circuit the laser watch cuts, as The Exchange's fuse box. One small part must be struck, next to the box's own
// open door, which stops the beam: held a little to the side it burnt until its charge was gone and nothing told why. Here a
// beam that ends close by counts, where the player sees the part.
#include <cmath>

#include "core/log.h"
#include "game/gadget_beam.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr float kNear = 0.35f;                        // metres
constexpr uint32_t kPlayers = 0x1F6654, kRoom = 0x20;  // the four players' objects
constexpr uint32_t kData = 0xBC, kType = 0xDB, kMiddle = 0x60;  // of an object
constexpr uint32_t kParts = 0x04, kMostParts = 10;    // of a box: those to cut, then as many that must not be

// whether nothing but a breakable pane, which the beam goes through, is between a player's eyes and the part
bool Sees(X86Context& ctx, uint32_t player, uint32_t part) {
    constexpr uint32_t kEyePosition = 0xA89A0;  // cdecl (out, player, 0)
    constexpr uint32_t kRay = 0x2C4E0, kFreeContacts = 0x294D0, kMeets = 0x208, kContactPosition = 0x38, kContactObject = 0x4C;
    constexpr uint32_t kTo = 12, kOut = 24;
    constexpr uint8_t kPane = 0x21;
    static const uint32_t at = mem::AllocSystem(28);
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kEyePosition, {at, player, 0});
    float way[3], length = 0;
    for (uint32_t i = 0; i < 3; i++) way[i] = G<float>(part + kMiddle + i * 4) - G<float>(at + i * 4), length += way[i] * way[i];
    length = std::sqrt(length);
    bool sees = false;
    for (int tries = 0; tries < 3 && length > 0.01f; tries++) {
        for (uint32_t i = 0; i < 3; i++) G<float>(at + kTo + i * 4) = G<float>(part + kMiddle + i * 4) + way[i] / length * 0.2f;
        W32(at + kOut, 0);
        kernel::CallGuest(ctx, kRay, {at, at + kTo, R32(player + kRoom), player, 0, at + kOut, 0, kMeets, 0});
        const uint32_t contact = R32(at + kOut), object = contact ? R32(contact + kContactObject) : 0;
        const bool pane = object && object != part && G<uint8_t>(object + kType) == kPane;
        sees = object == part;
        if (pane)
            for (uint32_t i = 0; i < 3; i++) G<float>(at + i * 4) = G<float>(contact + kContactPosition + i * 4) + way[i] / length * 0.005f;
        if (contact) kernel::CallGuest(ctx, kFreeContacts, {at + kOut});
        if (!pane) break;
    }
    ctx = before;
    return sees;
}

bool Burnt(X86Context& ctx, uint32_t part) {
    for (uint32_t i = 0; i < 4; i++) {
        float end[3], away = 0;
        const uint32_t player = R32(kPlayers + i * 4);
        if (!player || !game::LaserBurns(i, end)) continue;
        for (uint32_t k = 0; k < 3; k++) away += (end[k] - G<float>(part + kMiddle + k * 4)) * (end[k] - G<float>(part + kMiddle + k * 4));
        if (away < kNear * kNear && Sees(ctx, player, part)) return true;
    }
    return false;
}

}  // namespace

// such a box's update, cdecl (object): it finds what cut its parts, and that none is left
X86_EXTERN_FUNC(__imp__sub_000D0060);
X86_FUNC(sub_000D0060) {
    constexpr uint32_t kCut = 0x2DA50, kFreeMarks = 0x6FBA0;  // cdecl (part): its cut mesh; the marks on it
    const uint32_t object = R32(ctx.esp + 4), data = object ? R32(object + kData) : 0;
    bool wrong = false;  // with parts that must not be cut one has to aim
    for (uint32_t i = 0; data && i < kMostParts; i++) wrong |= R32(data + kParts + (kMostParts + i) * 4) != 0;
    for (uint32_t i = 0; data && !wrong && i < kMostParts; i++) {
        const uint32_t slot = data + kParts + i * 4, part = R32(slot);
        if (!part || !Burnt(ctx, part)) continue;
        const X86Context before = ctx;
        kernel::CallGuest(ctx, kCut, {part});
        kernel::CallGuest(ctx, kFreeMarks, {part});
        ctx = before;
        W32(slot, 0);
        LOGR("fuse box: a part cut by a laser close to it");
    }
    __imp__sub_000D0060(ctx, base);
}

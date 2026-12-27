#include "game/shaver.h"

#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kFirst = 0x59, kLast = 0x5C;  // records: two of it, each followed by the one in flight
constexpr uint32_t kController = 0xBC, kCharacter = 0xB8;
constexpr uint32_t kInHand = 0x52, kWanted = 0x53;  // of the character, signed bytes
constexpr uint32_t kSlots = 0x15C, kSlotSize = 12, kSlotHas = 2;  // in the controller, by weapon
constexpr uint32_t kUnarmed = 1;

bool Shaver(uint32_t weapon) { return weapon >= kFirst && weapon <= kLast; }

}  // namespace

bool game::NoShaver(uint32_t weapon) {
    return !R32(kMultiplayer) && Shaver(weapon);
}

void game::DropShaver(uint32_t player) {
    if (!player || R32(kMultiplayer)) return;
    const uint32_t controller = R32(player + kController), character = R32(player + kCharacter);
    if (!controller || !character) return;
    for (uint32_t w = kFirst; w <= kLast; w++) G<uint8_t>(controller + kSlots + w * kSlotSize + kSlotHas) = 0;
    if (Shaver(G<uint8_t>(character + kInHand)) || Shaver(G<uint8_t>(character + kWanted)))
        G<uint8_t>(character + kWanted) = kUnarmed;
}

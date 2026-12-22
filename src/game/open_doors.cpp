#include "game/open_doors.h"

#include "xdk/hle.h"

// A door left open counts its frames (0x2FA25) and shuts itself after six seconds with nobody near it (0x2F850). In Night
// Shift, whose offices are easy to lose one's way in, one the player opened by hand stays open until it is shut by hand.
// Doors that others open, or that open by themselves once unlocked, still shut, and so do those a script moves or locks:
// they have the number of a flag of the level's.
namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kLevel = 0x1F658C, kPlayer = 0x1F6654;
constexpr uint32_t kFirst = 0x7000009, kLast = 0x700000B;  // Night Shift's three parts
constexpr uint32_t kOwn = 0xBC, kState = 0xD0;             // of the door
constexpr uint16_t kShut = 2, kOpen = 4, kOpening = 8;
// of its own data
constexpr uint32_t kDoors = 0x1DF98C, kNext = 4;  // all of them
constexpr uint32_t kMovedBy = 0x62, kLockedBy = 0x64;  // the numbers of flags
constexpr uint32_t kGroup = 0x66;                      // the two leaves of a double door
constexpr uint32_t kFlags = 0x6C, kOpenFor = 0x6E;
constexpr uint16_t kStays = 0x8000;  // ours, unused by the game; there it is part of a quick save

bool NightShift() { return R32(kLevel) >= kFirst && R32(kLevel) <= kLast; }

bool Stays(uint32_t own) {
    if (G<uint16_t>(own + kFlags) & kStays) return true;
    uint16_t group = G<uint16_t>(own + kGroup);
    if (!group) return false;
    for (uint32_t d = R32(kDoors); d; d = R32(d + kNext))
        if (G<uint16_t>(d + kGroup) == group && (G<uint16_t>(d + kFlags) & kStays)) return true;
    return false;
}

}  // namespace

void game::DoorUsed(uint32_t door, uint32_t who) {
    uint32_t own = R32(door + kOwn);
    if (!NightShift() || who != R32(kPlayer) || !(G<uint16_t>(door + kState) & kOpening)) return;
    if (G<uint16_t>(own + kMovedBy) || G<uint16_t>(own + kLockedBy)) return;
    G<uint16_t>(own + kFlags) |= kStays;
}

void game::HoldDoor(uint32_t door) {
    if (!NightShift()) return;
    uint32_t own = R32(door + kOwn);
    uint16_t state = G<uint16_t>(door + kState);
    if (state & kShut) G<uint16_t>(own + kFlags) &= ~kStays;
    if ((state & kOpen) && Stays(own)) G<uint16_t>(own + kOpenFor) = 0;
}

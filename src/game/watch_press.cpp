#include "game/watch_press.h"

#include <array>

#include "common/guest_call.h"
#include "kernel/memory.h"

// The laser watch comes up to fire and takes half a second to go down once fire is let go. The game spends a press made
// in that time (0xBC01C hands out its shots, which run out before the watch is down) and holding fire does not ask for
// more, so the watch stayed idle however long fire was held, as at the fuse box in The Exchange. A press while the
// watch is drawn, or the gun before it put away, was lost the same way. One still held when the watch is ready fires as
// if made then. A watch that ran out of charge still needs a new press.
namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kObjectData = 0xBC, kObjectWeapons = 0xB8;
constexpr uint32_t kRecordInHand = 0x52, kRecordChosen = 0x53;  // signed bytes, in the weapons; differ in a switch
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C;
constexpr uint32_t kBase = 0x02;           // word: the weapon the record is a mode of
constexpr uint32_t kShotsOfPress = 0x28;   // words, by mode
constexpr uint16_t kWatch = 0x4E, kStrongWatch = 0x4F;
// the player's data
constexpr uint32_t kPad = 0x8DE;           // signed byte
constexpr uint32_t kHands = 0x778;
constexpr uint32_t kModes = 0x15F, kModesSize = 12;  // bytes, by record
constexpr uint32_t kShotsLeft = 0x8C6;     // word
constexpr uint32_t kNextShot = 0x8BC;      // 60 fps frames until a shot; above 0 only while one is due
constexpr uint32_t kState = 0xD0;          // word, the hands'
constexpr uint16_t kIdle = 0, kPutsAway = 1, kDrawn = 4, kLowers = 8;  // 1 to 4: a switch

constexpr uint32_t kReadAction = 0x6C9A0;  // cdecl (pad, action, state bits)
constexpr uint32_t kFire = 9, kIsHeld = 1, kIsPressed = 4;
constexpr uint32_t kPads = 4;

std::array<bool, kPads> g_waits;  // by pad

}  // namespace

void game::WatchPress(X86Context& ctx, uint32_t player) {
    const uint32_t data = R32(player + kObjectData), weapons = R32(player + kObjectWeapons);
    const uint32_t hands = data ? R32(data + kHands) : 0;
    if (!hands || !weapons) return;
    const uint32_t pad = uint32_t(G<int8_t>(data + kPad));
    if (pad >= kPads) return;
    bool& waits = g_waits[pad];
    const int32_t chosen = G<int8_t>(weapons + kRecordChosen);
    const uint32_t record = kRecords + uint32_t(chosen) * kRecordSize;
    const uint16_t weapon = chosen > 0 ? G<uint16_t>(record + kBase) : 0;
    auto fire = [&](uint32_t bits) { return uint16_t(kernel::CallGuest(ctx, kReadAction, {pad, kFire, bits})) != 0; };
    if ((weapon != kWatch && weapon != kStrongWatch) || !fire(kIsHeld)) {
        waits = false;
        return;
    }
    const uint16_t state = G<uint16_t>(hands + kState);
    const bool switches = state >= kPutsAway && state <= kDrawn;
    if ((state == kLowers || switches) && fire(kIsPressed)) waits = true;
    if (state != kIdle || !waits || G<int8_t>(weapons + kRecordInHand) != chosen) return;
    waits = false;
    const uint32_t mode = G<uint8_t>(data + kModes + uint32_t(chosen) * kModesSize);
    G<uint16_t>(data + kShotsLeft) = G<uint16_t>(record + kShotsOfPress + mode * 2);
    G<float>(data + kNextShot) = 1.0f;
}

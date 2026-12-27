// The Phoenix Samurai's overcharged shot bursts in blue light where it hits (its record's flag 0x100000: a burst,
// 0x690A0, of kind 0x60007C4), and the game has a flag for the same burst without the overcharge (0x200000) that no
// record sets. A plain shot showed only the blood. Here a plain shot's hit has that burst too, small and harmless: the
// record's own radius and damage for it are 0, and with a radius the burst would hurt as much as the shot does again.
// Its flare is drawn about its place, half of it inside a wall or the floor where it hit: it is set off a little out
// from the surface, along the surface's facing, so that it lies in front of it.
// The laser guns on a mount in the missions burst so too, but on people alone (their ask): their beam goes on and on, a
// round of it each 60th of a second, and has a glow of its own on what else it meets.
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "common/guest_call.h"
#include "common/save_keep.h"
#include "kernel/memory.h"
#include "game/fpsfixes/step.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;
using game::Bits;

constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C;
constexpr uint32_t kSamurai = 0x33;  // the plain shot's record; the overcharged one is 0x32
constexpr uint32_t kMountedLasers[] = {0x67, 0x70};
constexpr uint32_t kBurst = 0x690A0;  // cdecl (what, place, facing, scale, radius, kind, damage, red, green, blue, by, surface)
constexpr uint32_t kBurstKind = 0x60007C4;
constexpr float kRadius = 0.4f;  // the overcharge's is 8
constexpr float kScale = 0.08f;   // of its flare, a little larger than a bullet's spark: the overcharge's is 1
constexpr float kLift = 0.3f;    // meters out from the surface: about the flare's half width

// of a shot's data, and of what it touched
constexpr uint32_t kShotBy = 0x24, kShotRecord = 0x38;
constexpr uint32_t kContactPlace = 0x38, kContactFacing = 0x10, kContactSurface = 0x44;
constexpr uint32_t kContactObject = 0x4C;
constexpr uint32_t kPassesThrough = 0x4C;  // off esp: a byte, the hit goes on through and nothing bursts

// a mounted laser's round has met a person, and the last burst is a moment ago
bool BeamBursts(uint32_t record, uint32_t contact) {
    constexpr uint32_t kMultiplayer = 0x260018, kType = 0xDB;
    constexpr uint8_t kNpc = 2, kPlayer = 3;
    constexpr float kApart = 0.12f;  // seconds
    if (R32(kMultiplayer) || std::ranges::none_of(kMountedLasers, [&](uint32_t laser) { return record == kRecords + laser * kRecordSize; })) return false;
    const uint32_t met = R32(contact + kContactObject), type = met ? G<uint8_t>(met + kType) : 0;
    if (type != kNpc && type != kPlayer) return false;
    static uint32_t last = 0;
    const uint32_t now = R32(game::kFrameCount);
    if (now >= last && float(now - last) < kApart * G<float>(game::kRate)) return false;
    last = now;
    return true;
}

}  // namespace

// at 0x21C2A in a shot's contact (0x21A00), after the overcharge's burst and before the unused flag's (shot object in
// ebp, its data in esi, the contact in edi)
void LaserRifleHit(X86Context& ctx, uint8_t*) {
    if (G<uint8_t>(ctx.esp + kPassesThrough)) return;
    const uint32_t record = R32(ctx.esi + kShotRecord);
    if (record != kRecords + kSamurai * kRecordSize && !BeamBursts(record, ctx.edi)) return;
    uint32_t contact = ctx.edi;
    static const uint32_t place = mem::AllocSystem(12);
    float facing[3], length = 0;
    for (uint32_t i = 0; i < 3; i++) {
        facing[i] = G<float>(contact + kContactFacing + i * 4);
        length += facing[i] * facing[i];
    }
    length = std::sqrt(length);
    float lift = length > 0.5f && length < 2 ? kLift / length : 0;  // a facing of no length or a wild one: none
    for (uint32_t i = 0; i < 3; i++) G<float>(place + i * 4) = G<float>(contact + kContactPlace + i * 4) + facing[i] * lift;
    X86Context saved = ctx;
    kernel::CallGuest(ctx, kBurst,
                      {ctx.ebp, place, contact + kContactFacing, Bits(kScale), Bits(kRadius), kBurstKind,
                       Bits(0.0f), 0xFF, 0xFF, 0x64, R32(ctx.esi + kShotBy), uint32_t(G<uint8_t>(contact + kContactSurface) & 0x3F)});
    ctx = saved;
}

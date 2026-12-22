// Bodies in multiplayer. Everyone in the match has a number (players 0 to 3, bots from 4) and a record of their own by
// it, with their object. A bot who comes back is a new object, and the old one stays as any body does (bodies.cpp). A
// player keeps one object, which 0x9F0B0 stands up again at a spawn point, so a copy of it is left where it lay: the
// object, its model's instance and its bones as they were, in memory of ours. The copy is in none of the game's lists,
// so nothing but the draw ever meets it: it is put among its room's objects while those are gathered (0xDA490).
//
// A body and its blood stay until the same one dies again, and then fade.
#include "common/match_slots.h"
#include "common/save_keep.h"
#include "game/explosive_rounds.h"
#include "game/mp_bodies.h"

#include <algorithm>
#include <cstring>

#include "core/log.h"
#include "game/blood.h"
#include "game/character_hit.h"
#include "game/fpsfixes/step.h"
#include "game/level_start.h"
#include "game/pc_fighters.h"
#include "game/round_modes.h"
#include "game/room_lists.h"
#include "game/stains.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kRecords = match_slots::kObjects;  // in each one's record, 0x30 apart: their object
constexpr uint32_t kRecordSize = match_slots::kSize;
constexpr int kMost = match_slots::kAll;
constexpr int kMostPlayers = 4;

constexpr uint32_t kNextInRoom = 0x08;  // in the object, and in the room its first
constexpr uint32_t kPreviousInRoom = 0x0C;
constexpr uint32_t kRoom = 0x20;
constexpr uint32_t kHolder = 0xB8;
constexpr uint32_t kFlags = 0xCC;
constexpr uint32_t kHiddenFlag = 0x10;
constexpr uint32_t kObjectType = 0xDB;
constexpr uint8_t kDeadPlayer = 0x12;
constexpr uint32_t kAlpha = 0xE2;
constexpr uint32_t kObjectSize = 0xE4;

// the model's instance, in its holder
constexpr uint32_t kInstance = 0x58;
constexpr uint32_t kHolderSize = 0xF0;
constexpr uint32_t kModel = 0x1C;
constexpr uint32_t kExtras = 0x2C;       // a mesh for each thing the model may hold
constexpr uint32_t kTurns = 0x34;        // the bones' places and turns, of the size at +0x88
constexpr uint32_t kWeights = 0x38;
constexpr uint32_t kExtrasShown = 0x3C;  // a byte each: for how many more draws, 0xFF for good
constexpr uint32_t kWorld = 0x40;
constexpr uint32_t kSkin = 0x44;
constexpr uint32_t kAttached = 0x48;
constexpr uint32_t kDrawnFrame = 0x4C;   // not drawn unless it is this frame's or the last's
constexpr uint32_t kState = 0x50;
constexpr uint32_t kHasWeapon = 0x02;
constexpr uint32_t kTurnsSize = 0x88;
constexpr uint32_t kFrame = 0x1F65BC;
constexpr uint32_t kSkeletons = 0x1D7578;
constexpr uint32_t kMatrixSize = 0x3C;
constexpr uint32_t kMostCopied = 0x8000;

constexpr float kLeaves = 80.0f;  // sixtieths an old body takes to go, as its blood does

struct Copy {
    uint32_t object = 0;  // its memory, kept for the next
    uint32_t of = 0;      // the player, 0 when there is no body
};

struct One {
    uint32_t object = 0;
    bool dead = false;
    uint32_t body = 0;     // from the life before
    uint32_t leaving = 0;  // from the one before that
    float left = 0.0f;
    Copy copy;
};
One g_all[kMost];
uint32_t g_level = 0;  // the level start these belong to
save::Keep g_keep{g_all, g_level};

One* OfCopy(uint32_t object) {
    for (One& one : g_all) {
        if (one.copy.of && one.copy.object == object) return &one;
    }
    return nullptr;
}

void Drop(uint32_t body) {
    if (One* one = OfCopy(body)) {
        game::ForgetStains(body);
        one->copy.of = 0;
    } else {
        game::ReleaseBody(body);
    }
}

// the player as they lie now; false if their model isn't as expected
bool Take(uint32_t player, Copy& copy) {
    uint32_t holder = R32(player + kHolder);
    uint32_t model = holder ? R32(holder + kInstance + kModel) : 0;
    uint32_t skeleton = model ? R32(kSkeletons + G<uint8_t>(model + 0x2C) * 4u) : 0;
    if (!skeleton || !R32(player + kRoom)) return false;
    if (!copy.object) copy.object = mem::AllocSystem(kMostCopied);
    if (!copy.object) return false;
    uint32_t end = copy.object;
    bool fits = true;
    auto put = [&](uint32_t from, uint32_t size) -> uint32_t {
        if (!from || !size) return 0;
        uint32_t at = end;
        uint32_t next = (end + size + 15) & ~15u;
        if (next > copy.object + kMostCopied) {
            fits = false;
            return 0;
        }
        std::memcpy(&G<uint8_t>(at), &G<uint8_t>(from), size);
        end = next;
        return at;
    };
    put(player, kObjectSize);
    uint32_t to = put(holder, kHolderSize);
    uint32_t bones = G<uint8_t>(skeleton + 2) * kMatrixSize, extras = G<uint8_t>(model + 0x2B);
    uint32_t instance = to + kInstance;
    auto part = [&](uint32_t field, uint32_t size) { W32(instance + field, put(R32(instance + field), size)); };
    part(kTurns, G<uint16_t>(instance + kTurnsSize));
    part(kWeights, G<uint8_t>(model + 0x2A) * 4u);
    part(kExtras, extras * 4u);
    part(kExtrasShown, extras);
    part(kWorld, bones);
    part(kSkin, bones);
    if (!fits || !R32(instance + kWorld) || !R32(instance + kSkin)) return false;
    W32(instance + kAttached, 0);
    // the weapon was dropped
    W32(instance + kState, R32(instance + kState) & ~kHasWeapon);
    if (uint32_t shown = R32(instance + kExtrasShown)) {
        for (uint32_t i = 0; i < extras; i++) {
            if (G<uint8_t>(shown + i) != 0xFF) G<uint8_t>(shown + i) = 0;
        }
    }
    W32(copy.object + kHolder, to);
    W32(copy.object + kFlags, R32(copy.object + kFlags) & ~kHiddenFlag);
    W32(copy.object + kNextInRoom, 0);
    W32(copy.object + kPreviousInRoom, 0);
    return true;
}

void ForgetAll() {
    for (One& one : g_all) {
        if (one.copy.of) game::ForgetStains(one.copy.object);
        one = {.copy = {.object = one.copy.object}};
    }
}

void DiedAgain(One& one) {
    if (one.leaving) Drop(one.leaving);
    one.leaving = one.body;
    one.left = kLeaves;
    one.body = 0;
    if (one.leaving) game::ClearBlood(one.leaving);
}

}  // namespace

void game::UpdateMatchBodies(X86Context& ctx) {
    game::BurnFuses(ctx);
    bool fresh = LevelStarts() != g_level;
    g_level = LevelStarts();
    if (fresh || !R32(kMultiplayer)) {
        ForgetAll();
        return;
    }
    for (int i = 0; i < kMost; i++) {
        One& one = g_all[i];
        uint32_t object = R32(kRecords + uint32_t(i) * kRecordSize);
        if (object != one.object) {
            if (one.object && one.dead) one.body = one.object;  // a bot is back
            one.object = object;
            one.dead = false;
        }
        bool dead = object && IsDeadCharacter(object);
        if (dead && !one.dead) DiedAgain(one);
        one.dead = dead;
        if (!one.leaving) continue;
        one.left -= G<float>(kStepScale);
        if (one.left <= 0.0f) {
            Drop(one.leaving);
            one.leaving = 0;
        } else {
            G<uint8_t>(one.leaving + kAlpha) = uint8_t(255.0f * one.left / kLeaves);
        }
    }
}

void game::ForgetMatchBody(uint32_t object) {
    for (One& one : g_all) {
        if (one.object == object) one.object = 0, one.dead = false;
        if (one.body == object) {
            ClearBlood(object);
            one.body = 0;
        }
        if (one.leaving == object) one.leaving = 0;
        if (one.copy.of == object) {  // the match is over
            ForgetStains(one.copy.object);
            one.copy.of = one.body = one.leaving = 0;
        }
    }
}

void game::EachPlayerBody(const std::function<void(uint32_t object)>& each) {
    for (const One& one : g_all) {
        if (one.copy.of && one.body == one.copy.object) each(one.copy.object);
    }
}

namespace {

// A player of this copy comes back by itself (0xAC690) five seconds after a death (its frame at +0xC8, the frames a
// second at 0x17C0F4): in a mode with objectives, twice that.
bool WaitsLonger(uint32_t object) {
    constexpr uint32_t kMode = 0x26003C, kFrame = 0x1F65B4, kRate = 0x17C0F4, kDiedOn = 0xC8;
    constexpr uint32_t kObjectives[] = {0x20000004, 0x20000040, 0x20000080, 0x20000100, 0x20000200,
                                        0x60000008, 0x40000800, 0x60001000};  // the flag, targets, blueprints, ...
    constexpr uint32_t kSeconds = 10;
    if (!std::ranges::count(kObjectives, R32(kMode))) return false;
    return R32(kFrame) - R32(object + kDiedOn) < kSeconds * R32(kRate);
}

}  // namespace

// puts someone back in the match, cdecl (object, number), false if they are out of it
X86_EXTERN_FUNC(__imp__sub_0009F0B0);
X86_FUNC(sub_0009F0B0) {
    uint32_t object = R32(ctx.esp + 4), number = G<uint16_t>(ctx.esp + 8);
    constexpr uint32_t kOwnPlayerBack = 0xAC7D4;  // its caller asks again each frame
    if (R32(kMultiplayer) && object && R32(ctx.esp) == kOwnPlayerBack &&
        (WaitsLonger(object) || game::RoundModeHoldsBack(number))) {  // or waits for the next round
        ctx.eax &= ~0xFFu;
        ctx.esp += 4;  // ret
        return;
    }
    bool body = R32(kMultiplayer) && number < kMostPlayers && object && G<uint8_t>(object + kObjectType) == kDeadPlayer;
    if (body) {
        One& one = g_all[number];
        if (one.leaving) Drop(one.leaving);
        one.leaving = 0;
        one.copy.of = 0;
        body = Take(object, one.copy);
    }
    __imp__sub_0009F0B0(ctx, base);
    if (!body || G<uint8_t>(object + kObjectType) == kDeadPlayer) return;
    One& one = g_all[number];
    one.copy.of = object;
    one.body = one.copy.object;
    one.dead = false;
    game::CopyPcFighter(object, one.body);
    game::MoveStains(object, one.body);
    game::MoveBlood(object, one.body);
    static int logged = 0;
    if (logged++ < 8) LOGR("bodies: player %u is back, their body stays", number + 1);
}

// gathers a room's objects to draw, eax the room (view, 0)
X86_EXTERN_FUNC(__imp__sub_000DA490);
X86_FUNC(sub_000DA490) {
    uint32_t room = ctx.eax;
    game::CheckRoomList(room);  // before the bodies go in: they don't link back
    uint32_t first = R32(room + kNextInRoom);
    for (const One& one : g_all) {
        if (!one.copy.of || R32(one.copy.object + kRoom) != room) continue;
        uint32_t instance = R32(one.copy.object + kHolder) + kInstance;
        W32(instance + kDrawnFrame, R32(kFrame));
        W32(one.copy.object + kNextInRoom, R32(room + kNextInRoom));
        W32(room + kNextInRoom, one.copy.object);
    }
    __imp__sub_000DA490(ctx, base);
    W32(room + kNextInRoom, first);
}

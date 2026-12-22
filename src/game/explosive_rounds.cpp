// The AW50F's rounds: they hit as any bullet does, and what is in them goes off on a short fuse, little more than a flash.
// The game bursts a round in the frame it hits (0x690A0, from its contact 0x21A00): that burst is put off here, and set
// off from copies of what it is asked with, for the round itself is gone by then.
#include "game/explosions.h"
#include "game/explosive_rounds.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>

#include "common/guest_call.h"
#include "common/save_keep.h"
#include "game/fpsfixes/step.h"
#include "game/level_start.h"
#include "game/pc_guns.h"
#include "kernel/memory.h"

namespace {

using game::Bits;
using kernel::G;
using kernel::R32;
using kernel::W32;

// cdecl (what, place, facing, scale, radius, kind, damage, red, green, blue, by, surface)
constexpr uint32_t kBurst = 0x690A0;
constexpr uint32_t kArguments = 12;
enum : uint32_t { kWhat, kPlace, kFacing, kScale, kRadius, kKind, kDamage };

constexpr float kFuse = 8;         // 60ths of a second
constexpr float kFireball = 0.345f;  // a flash where it hits, no blast: a share of the game's own, whose rockets have 8 and grenades 6
constexpr float kMostDamage = 20;  // beside the hit; the hit itself kills
// The explosion's sound, a rocket's, which its fire asks for in the frame after: the round's own takes its place, or
// without one it is so soft that the bullet's hit covers it
constexpr uint32_t kBoom = 0x3E, kOfFire = 0xC289F;  // the call it is asked with
constexpr float kPopLevel = 0.08f;
constexpr float kBeside = 1.5f;  // metres
constexpr std::chrono::milliseconds kSoon{300};

constexpr uint32_t kData = 0xBC, kRoundRecord = 0x38;
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C, kRecordCount = 0x54;
constexpr uint32_t kObjectSize = 0x120, kDataSize = 0x100, kVector = 12;
constexpr uint32_t kCopySize = kObjectSize + kDataSize + 2 * kVector;

struct Fuse {
    float left = 0;  // 0 for none
    uint32_t level = 0;
    uint32_t copy = 0;  // the round, its data, the place and the facing, in the guest's memory
    std::array<uint32_t, kArguments> arguments{};
};
std::array<Fuse, 16> g_fuses;
size_t g_next = 0;
bool g_popping = false;
struct Pop {
    float at[3] = {};
    std::chrono::steady_clock::time_point when{};
};
std::array<Pop, 8> g_pops;
size_t g_next_pop = 0;
save::Keep g_keep{g_fuses, g_next};

bool OfExplosiveRound(uint32_t what) {
    uint32_t data = what ? R32(what + kData) : 0;
    uint32_t past = data ? R32(data + kRoundRecord) - kRecords : ~0u;
    return past % kRecordSize == 0 && past / kRecordSize < kRecordCount && game::BurstsWhereItHits(past / kRecordSize);
}

void Copy(uint32_t to, uint32_t from, uint32_t size) {
    for (uint32_t i = 0; i < size; i += 4) W32(to + i, R32(from + i));
}

}  // namespace

bool game::PutOffBurst(uint32_t arguments) {
    if (g_popping || !PcGunsInPlay() || !OfExplosiveRound(R32(arguments))) return false;
    Fuse& fuse = g_fuses[g_next++ % g_fuses.size()];
    if (!fuse.copy) fuse.copy = mem::AllocSystem(kCopySize);
    for (uint32_t i = 0; i < kArguments; i++) fuse.arguments[i] = R32(arguments + i * 4);
    const uint32_t data = fuse.copy + kObjectSize, place = data + kDataSize, facing = place + kVector;
    Copy(fuse.copy, fuse.arguments[kWhat], kObjectSize);
    Copy(data, R32(fuse.arguments[kWhat] + kData), kDataSize);
    Copy(place, fuse.arguments[kPlace], kVector);
    Copy(facing, fuse.arguments[kFacing], kVector);
    W32(fuse.copy + kData, data);
    fuse.arguments[kWhat] = fuse.copy, fuse.arguments[kPlace] = place, fuse.arguments[kFacing] = facing;
    fuse.arguments[kScale] = Bits(kFireball);
    fuse.arguments[kDamage] = Bits(kMostDamage);
    fuse.left = kFuse;
    fuse.level = LevelStarts();
    return true;
}

void game::BurnFuses(X86Context& ctx) {
    for (Fuse& fuse : g_fuses) {
        if (fuse.left <= 0) continue;
        fuse.left -= G<float>(kStepScale);
        if (fuse.level != LevelStarts()) fuse.left = 0;
        else if (fuse.left <= 0) {
            const auto& a = fuse.arguments;
            X86Context saved = ctx;
            Pop& pop = g_pops[g_next_pop++ % g_pops.size()];
            for (uint32_t i = 0; i < 3; i++) pop.at[i] = G<float>(a[kPlace] + i * 4);
            pop.when = std::chrono::steady_clock::now();
            g_popping = true;
            kernel::CallGuest(ctx, kBurst, {a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10], a[11]});
            g_popping = false;
            ctx = saved;
        }
    }
}

// A round's flight, a step of it (its object in ecx, its data in eax), which moves it after this: the RPG-7's rocket
// leaves smoke behind it. The game has none for any in a match (0x21680).
X86_EXTERN_FUNC(__imp__sub_00022210);
X86_FUNC(sub_00022210) {
    constexpr uint32_t kPosition = 0x24, kRoom = 0x20;
    constexpr float kLeast = 0.2f, kMost = 8;  // metres a step
    struct Rocket {
        uint32_t round = 0;
        float at[3] = {};
    };
    static std::array<Rocket, 16> rockets;
    static size_t next = 0;
    const uint32_t round = ctx.ecx, data = ctx.eax, past = round && data ? R32(data + kRoundRecord) - kRecords : ~0u;
    if (past % kRecordSize == 0 && past / kRecordSize < kRecordCount && game::FliesAsRocket(past / kRecordSize)) {
        float at[3];
        for (uint32_t i = 0; i < 3; i++) at[i] = G<float>(round + kPosition + i * 4);
        Rocket* rocket = nullptr;
        for (Rocket& r : rockets)
            if (r.round == round) rocket = &r;
        const uint32_t room = R32(round + kRoom);
        const float gone = rocket ? std::hypot(at[0] - rocket->at[0], at[1] - rocket->at[1], at[2] - rocket->at[2]) : 0;
        if (!rocket) rocket = &rockets[next++ % rockets.size()], *rocket = {round, {at[0], at[1], at[2]}};
        if (gone > kLeast) {
            if (room && gone < kMost) {
                const X86Context before = ctx;
                game::RocketSmoke(ctx, room, rocket->at, at);
                ctx = before;
            }
            for (int i = 0; i < 3; i++) rocket->at[i] = at[i];
        }
    }
    __imp__sub_00022210(ctx, base);
}

bool game::Popping() { return g_popping; }

bool game::QuietPop(uint32_t from, uint32_t arguments, bool own) {
    const uint32_t place = R32(arguments + 4);
    if (from != kOfFire || R32(arguments) != kBoom || place < 0x10000) return false;
    for (const Pop& pop : g_pops) {
        if (std::chrono::steady_clock::now() - pop.when > kSoon) continue;
        float apart = std::hypot(G<float>(place) - pop.at[0], G<float>(place + 4) - pop.at[1], G<float>(place + 8) - pop.at[2]);
        if (apart > kBeside) continue;
        if (!own) G<float>(arguments + 8) *= kPopLevel;
        return true;
    }
    return false;
}

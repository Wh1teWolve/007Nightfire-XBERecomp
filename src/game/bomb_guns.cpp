// The guns lying about in Bomb Defusal: see bomb_guns.h. Each is a pickup of the game's own, laid on its side on the floor.
#include "game/bomb_guns.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "core/log.h"
#include "game/bomb_mode.h"
#include "game/bomb_shop.h"
#include "game/bones.h"
#include "game/lan_match.h"
#include "game/match_arms.h"
#include "game/round_modes.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using bones::V;

constexpr uint32_t kBorn = 0xC8, kFlagsOut = 0xDA, kData = 0xBC;
constexpr uint32_t kTurns = 0x30, kLife = 0x26;  // of the pickup's data: whether it turns about, and its frames, 0 for ever
constexpr uint8_t kPickup = 0x2F;

struct Lies {
    game::BombGun gun;
    uint32_t object = 0, born = 0;
};
std::vector<Lies> g_lie;
bool g_laying = false;
uint16_t g_next = 0;
struct Took {
    uint16_t id;
    uint32_t slot;
};
std::vector<Took> g_took;      // those taken by this copy's own
std::vector<uint16_t> g_gone;  // the round's taken ones: word of one laid may come after that of its taking

bool Here(const Lies& l) { return l.object && G<uint8_t>(l.object + bones::kObjectType) == kPickup && R32(l.object + kBorn) == l.born; }

// flat on the floor under where it is, with its weapon's mesh for others' hands
void Lay(X86Context& ctx, game::BombGun gun) {
    constexpr uint32_t kLay = 0xA7380, kMeshOf = 0x6B610, kRecordMesh = 0x80, kMeshBox = 0x1C, kSound = 0xF5;
    constexpr float kDeep = 6, kOver = 0.012f;
    const uint32_t record = game::BombWareRecord(gun.ware);
    if (!record || !R32(game::arms::Record(record) + kRecordMesh)) return;
    const X86Context before = ctx;
    const uint32_t mesh = kernel::CallGuest(ctx, kMeshOf, {R32(game::arms::Record(record) + kRecordMesh)});
    if (mesh) {
        const V from{gun.at[0], gun.at[1], gun.at[2]};
        const uint32_t room = bones::RoomAt(ctx, from + bones::kUp * 0.1f);
        const bones::Hit floor = room ? bones::RayFrom(ctx, room, from + bones::kUp * 0.1f, from - bones::kUp * kDeep, bones::kFloorPasses) : bones::Hit{};
        const V up = floor.met && floor.normal.y > 0.3f ? floor.normal : bones::kUp;
        const V ahead = bones::Unit(bones::Cross(bones::Cross(up, V{std::sin(gun.turn), 0, std::cos(gun.turn)}), up));
        bones::M m;
        m.r[0] = up, m.r[2] = ahead, m.r[1] = bones::Cross(ahead, up);
        m.t = floor.met ? floor.at : from;
        m.t = m.t + up * (kOver - bones::Lowest(G<bones::Box>(mesh + kMeshBox), m) / (std::max)(up.y, 0.3f));
        static const uint32_t at = mem::AllocSystem(0x40);
        std::memset(&G<uint8_t>(at), 0, 0x40);
        bones::Store(at, m);
        g_laying = true;
        const uint32_t object = kernel::CallGuest(ctx, kLay, {0, 0, at, mesh, 0, record, 1, 0, kSound, floor.met ? 1u : 0u, 0, 0, 0});  // on a floor it lies as it is, else it falls
        g_laying = false;
        if (object) {
            G<uint16_t>(R32(object + kData) + kTurns) = 0;
            G<uint16_t>(R32(object + kData) + kLife) = 0;
            gun.at = {m.t.x, m.t.y, m.t.z};
            g_lie.push_back({gun, object, R32(object + kBorn)});
            LOGR("bomb guns: ware %u (weapon %X) lies at %.1f %.1f %.1f with %u and %u", gun.ware, record, m.t.x, m.t.y, m.t.z, gun.rounds, gun.spare);
        }
    }
    ctx = before;
}

void Remove(X86Context& ctx, const Lies& l) {
    constexpr uint32_t kLeaves = 0x9DE20;  // as the game does when one's time is up
    if (!Here(l)) return;
    const X86Context before = ctx;
    G<uint8_t>(l.object + kFlagsOut) |= 1;
    kernel::CallGuest(ctx, kLeaves, {l.object});
    ctx = before;
}

struct Told {
    uint32_t match;
    uint8_t round, taken;
    uint16_t id;
    uint8_t ware, pad;
    uint16_t rounds, spare, pad2;
    float at[3], turn;
};
static_assert(sizeof(Told) <= sizeof(lan::Event::data));
void Tell(const game::BombGun& gun, bool taken) {
    if (!game::LanPlaying()) return;
    lan::Event event{};
    event.kind = lan::Kind::Gun;
    event.by_peer = lan::Me();
    event.victim_peer = event.victim_local = lan::kNobody;
    Told told{lan::LastMatch().number, uint8_t(game::BombRoundNow()), taken, gun.id, gun.ware, 0, gun.rounds, gun.spare, 0, {gun.at[0], gun.at[1], gun.at[2]}, gun.turn};
    std::memcpy(event.data, &told, sizeof told);
    lan::Send(event);
}

}  // namespace

bool game::LayingBombGun() { return g_laying; }
bool game::IsBombGun(uint32_t object) {
    return std::ranges::any_of(g_lie, [&](const Lies& l) { return l.object == object && Here(l); });
}

void game::LayBombGun(X86Context& ctx, const BombGun& gun) {
    BombGun ours = gun;
    ours.id = uint16_t(uint32_t(LanPlaying() ? lan::Me() : 0) << 10 | (g_next++ & 0x3FF));
    Tell(ours, false);
    Lay(ctx, ours);
}

std::optional<game::BombGun> game::BombGunNear(const float (&from)[3], float yaw, float reach) {
    constexpr float kBehind = 0.5f;  // metres one behind counts as further away
    std::optional<BombGun> best;
    float least = 1e9f;
    for (const Lies& l : g_lie) {
        const float x = l.gun.at[0] - from[0], y = from[1] - l.gun.at[1], z = l.gun.at[2] - from[2], away = std::hypot(x, z);
        if (away > reach || y < -0.6f || y > 1.7f || !Here(l)) continue;
        const float ahead = away > 0.05f ? (x * std::sin(yaw) + z * std::cos(yaw)) / away : 1;
        const float worth = away + kBehind * (1 - ahead);
        if (worth < least) least = worth, best = l.gun;
    }
    return best;
}

bool game::TakeBombGun(X86Context& ctx, uint16_t id, uint32_t slot) {
    const auto it = std::ranges::find(g_lie, id, [](const Lies& l) { return l.gun.id; });
    if (it == g_lie.end() || !Here(*it)) return false;
    const Lies l = *it;
    g_lie.erase(it);
    g_gone.push_back(id);
    g_took.push_back({id, slot});
    Remove(ctx, l);
    Tell(l.gun, true);
    return true;
}

void game::ClearBombGuns(X86Context& ctx) {
    for (const Lies& l : g_lie) Remove(ctx, l);
    g_lie.clear();
    g_gone.clear();
    g_took.clear();
}

void game::TakeBombGunEvent(X86Context& ctx, const lan::Event& event) {
    Told told;
    std::memcpy(&told, event.data, sizeof told);
    if (!BombDefusal() || told.match != lan::LastMatch().number || told.round != uint8_t(BombRoundNow())) return;
    const auto it = std::ranges::find(g_lie, told.id, [](const Lies& l) { return l.gun.id; });
    constexpr size_t kMost = 80, kMostGone = 1000;
    if (told.taken) {
        if (g_gone.size() < kMostGone) g_gone.push_back(told.id);
        // two took it before either heard of the other: it is the lower copy's
        const auto ours = std::ranges::find(g_took, told.id, &Took::id);
        if (ours != g_took.end() && event.by_peer < lan::Me()) {
            BombShopLoses(ctx, ours->slot, told.ware);
            g_took.erase(ours);
        }
        if (it == g_lie.end()) return;
        const Lies l = *it;
        g_lie.erase(it);
        return Remove(ctx, l);
    }
    if (std::ranges::find(g_gone, told.id) != g_gone.end()) return;
    if (it != g_lie.end() || g_lie.size() >= kMost || !std::ranges::all_of(told.at, [](float v) { return std::isfinite(v) && std::fabs(v) < 1e5f; }) || !std::isfinite(told.turn)) return;
    Lay(ctx, {told.id, told.ware, told.rounds, told.spare, {told.at[0], told.at[1], told.at[2]}, told.turn});
}

// a pickup has come to lie and is put among what computer players go for, cdecl (pickup): its place there, -1 for none.
// These they take only where they pass (bomb_shop.cpp): they would stand on one for ever.
X86_EXTERN_FUNC(__imp__sub_000A1310);
X86_FUNC(sub_000A1310) {
    if (g_laying || game::IsBombGun(R32(ctx.esp + 4))) return kernel::Return(ctx, ~0u, 0);
    __imp__sub_000A1310(ctx, base);
}

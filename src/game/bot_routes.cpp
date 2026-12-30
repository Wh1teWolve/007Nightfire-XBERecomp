#include "game/bot_routes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "common/match_slots.h"
#include "core/log.h"
#include "game/bomb_mode.h"
#include "game/pc_maps.h"
#include "game/ravine.h"
#include "game/round_modes.h"
#include "game/spawn_weapons.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMatch = 0x260018;
constexpr uint32_t kGameState = 0x1F662C, kPaused = 0x29;  // byte, in the game state: the pause menu is open
constexpr uint32_t kBots = match_slots::kComputerObjects, kBotSize = match_slots::kSize, kBotCount = match_slots::kComputerCount;
constexpr uint32_t kPlace = 0x24, kOwn = 0xBC, kRemoved = 0xCC, kHealth = 0x90, kEnemy = 0x148;
constexpr uint32_t kRate = 0x17C0F4;  // frames a second
// a player's way: the point it heads to, its number and how many there are, and whose it is
constexpr uint32_t kHeading = 0x34, kAt = 0x44, kCount = 0x46, kUnderWay = 0x58, kWhose = 0x98;
constexpr uint32_t kNextPoint = 0x4AE90;

// what a computer player thinks: two goals, one of them the one it is after, each with the thing it wants
constexpr uint32_t kBrain = 0x974, kCurrentGoal = 0x759, kGoals = 2, kGoalSize = 0x3C, kGoalThing = 0x2C, kGoalKind = 0x35;
constexpr uint32_t kAsked = 0x720, kStates = 0xEC, kThingOwn = 0xBC, kThingState = 0x18;
constexpr uint8_t kAThing = 1;
constexpr uint16_t kTaken = 2;
constexpr uint32_t kForgetGoal = 0x1BB50, kAskState = 0x4E320, kChooseGoal = 0xF9;

// the nets of points: how many there are, then each net's kind, points, and a point's own data with its place
constexpr uint32_t kNetCount = 0x274CC8, kNets = 0x274CCC, kNetSize = 0x48, kNetKind = 0x08, kNetPoints = 0x2C, kNetFirst = 0x34;
constexpr uint32_t kPointSize = 0x30, kPointData = 0x04, kPointPlace = 0x10;
constexpr uint8_t kNotForWalking = 0x0D;

constexpr float kStill = 0.25f;     // metres: no further than that from where it came to rest
constexpr uint32_t kPatience = 1;   // seconds
constexpr float kThere = 0.5f;      // the point counts as reached
constexpr float kPace = 2.5f;       // metres a second
constexpr float kFar = 8.0f;
constexpr uint32_t kFighting = 3;   // seconds, instead of kPatience, for one that knows of an enemy
constexpr uint32_t kPushes = 2;     // seconds of pushing against what is in its way, before it is taken over it
constexpr uint32_t kIdle = 4;       // seconds at rest with no way to walk
constexpr float kMiddle = 1.1f;     // a player's middle above the floor

struct Way {
    uint32_t who = 0, path = 0, frames = 0;
    uint32_t walks = 0;  // frames since it last followed its path
    float x = 0, z = 0;
    uint32_t choices = 0;  // how often it chose again without leaving this place
    bool carried = false;
    float at[3] = {}, to[3] = {};  // while it is: where, and where to
};
std::array<Way, match_slots::kComputers> g_ways;

Way* WayOf(uint32_t who) {
    for (uint32_t i = 0; who && i < (std::min)(R32(kBotCount), uint32_t(g_ways.size())); i++)
        if (R32(kBots + i * kBotSize) == who) return &g_ways[i];
    return nullptr;
}

// it looks for something else to do
void ChooseAgain(X86Context& ctx, uint32_t own, uint32_t brain) {
    const X86Context before = ctx;
    if (uint8_t goal = G<uint8_t>(brain + kCurrentGoal); goal < kGoals) kernel::CallGuest(ctx, kForgetGoal, {brain, goal});
    kernel::CallGuest(ctx, kAskState, {own + kStates, kChooseGoal, 0});
    kernel::W32(brain + kAsked, kChooseGoal);
    ctx = before;
}

// the thing it is after is gone: the game's own would wait beside it until it is back
bool WaitsForNothing(uint32_t brain) {
    uint32_t goal = G<uint8_t>(brain + kCurrentGoal);
    if (goal >= kGoals || G<uint8_t>(brain + goal * kGoalSize + kGoalKind) != kAThing) return false;
    uint32_t thing = R32(brain + goal * kGoalSize + kGoalThing);
    if (thing < match_slots::kThings || thing >= match_slots::kThings + match_slots::kThingCount * match_slots::kThingSize) return false;
    uint32_t object = R32(thing), own = object ? R32(object + kThingOwn) : 0;
    return own && G<uint16_t>(own + kThingState) == kTaken;
}

void Carry(Way& w, uint32_t t, const float (&to)[3]) {
    w.carried = true;
    for (uint32_t k = 0; k < 3; k++) {
        w.at[k] = G<float>(t + kPlace + k * 4);
        w.to[k] = to[k] + (k == 1 ? kMiddle : 0);
    }
}

// To the nearest point of the routes: beside a crate it may be where none can be walked to, and then it has no way to anything.
bool CarryToRoutes(X86Context& ctx, Way& w, uint32_t t) {
    const float* p = &G<float>(t + kPlace);
    float best = kFar / 2, to[3] = {};
    for (uint32_t n = 0; n < (std::min)(R32(kNetCount), 8u); n++) {
        uint32_t net = kNets + n * kNetSize;
        if (G<uint8_t>(net + kNetKind) & kNotForWalking) continue;
        for (uint32_t i = 0; i < R32(net + kNetPoints); i++) {
            const float* q = &G<float>(R32(R32(net + kNetFirst) + i * kPointSize + kPointData) + kPointPlace);
            float far = std::hypot(q[0] - p[0], q[2] - p[2]);
            if (far < kThere || far > best || std::abs(q[1] + kMiddle - p[1]) > kMiddle) continue;
            if (!game::BombWayFrom(ctx, net, i)) continue;  // a patch cut off from the rest
            best = far;
            std::copy(q, q + 3, to);
        }
    }
    if (best < kFar / 2) Carry(w, t, to);
    return w.carried;
}

bool SeesEnemy(uint32_t own, uint32_t brain) {
    uint32_t enemy = R32(own + kEnemy);
    for (uint32_t i = 0; enemy && i < match_slots::kAll; i++)
        if (R32(match_slots::kObjects + i * match_slots::kSize) == enemy) return G<uint8_t>(brain + match_slots::kSights + i * 16 + 12) & 2;
    return false;
}

bool Ours() { return R32(kMatch) && (game::PcMapNumber() || game::OnRavine()); }

// the nearest of the others he can fight, by their slot, and how far; the one he is after unless that one is much
// farther; -1 for none
int NearestEnemy(X86Context& ctx, uint32_t who, int after, float& far) {
    constexpr float kMuchFarther = 10;  // metres: he is asked again on his way, and would turn round between two
    constexpr uint32_t kIsOut = 0x9E6A0, kSameSide = 0x9DF20;  // (object), (object, object)
    const X86Context before = ctx;
    int nearest = -1;
    float after_far = -1;
    for (uint32_t i = 0; i < match_slots::kAll; i++) {
        uint32_t other = R32(match_slots::kObjects + i * match_slots::kSize);
        if (!other || other == who) continue;
        if (kernel::CallGuest(ctx, kIsOut, {other}) & 0xFF || kernel::CallGuest(ctx, kSameSide, {who, other}) & 0xFF) continue;
        const float *a = &G<float>(who + kPlace), *b = &G<float>(other + kPlace);
        float to = std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
        if (int(i) == after) after_far = to;
        if (nearest >= 0 && to >= far) continue;
        nearest = int(i);
        far = to;
    }
    ctx = before;
    return after_far >= 0 && after_far < far + kMuchFarther ? after : nearest;
}

// paused, everyone stands still: none of it is being stuck
bool Paused() {
    uint32_t state = R32(kGameState);
    return state && G<uint8_t>(state + kPaused);
}

}  // namespace

void game::BotChooseAgain(X86Context& ctx, uint32_t object) {
    const uint32_t own = object ? R32(object + kOwn) : 0, brain = own ? R32(own + kBrain) : 0;
    if (brain) ChooseAgain(ctx, own, brain);
}

bool game::BotSeesEnemy(uint32_t object) {
    const uint32_t own = object ? R32(object + kOwn) : 0, brain = own ? R32(own + kBrain) : 0;
    return brain && SeesEnemy(own, brain);
}

void game::BotRoutesFrame(X86Context& ctx) {
    if (!Ours() || Paused()) return;
    for (uint32_t i = 0; i < (std::min)(R32(kBotCount), uint32_t(g_ways.size())); i++) {
        uint32_t t = R32(kBots + i * kBotSize);
        Way& w = g_ways[i];
        if (!t || t != w.who || game::BombBotGuards(match_slots::kPeople + i)) {
            w = {t};
            continue;
        }
        uint32_t own = R32(t + kOwn), rate = (std::max)(R32(kRate), 1u);
        w.walks++;
        float x = G<float>(t + kPlace), z = G<float>(t + kPlace + 8);
        if ((R32(t + kRemoved) & 0x10) || !(G<float>(own + kHealth) > 0)) {
            w = {t};
            continue;
        }
        uint32_t brain = R32(own + kBrain);
        if (!brain) continue;  // a person on another PC
        if (w.carried) {
            float far = std::hypot(w.to[0] - w.at[0], w.to[2] - w.at[2]), part = (std::min)(kPace / float(rate) / (std::max)(far, 0.001f), 1.0f);
            for (uint32_t k = 0; k < 3; k++) G<float>(t + kPlace + k * 4) = w.at[k] += (w.to[k] - w.at[k]) * part;
            if (part == 1) w = {t, w.path};
            continue;
        }
        if (!(std::hypot(x - w.x, z - w.z) < kStill)) {
            w.x = x;
            w.z = z;
            w.frames = w.choices = 0;
            continue;
        }
        uint32_t patience = R32(own + kEnemy) ? kFighting : kPatience;
        if (++w.frames < patience * rate) continue;

        static int logged = 0;
        auto choose = [&](const char* why) {
            w.frames = 0;
            bool carried = w.choices++ && CarryToRoutes(ctx, w, t);
            if (logged++ < 60) LOGR("bot routes: %u %s at %.2f %.2f: %s", i, carried ? "is carried to the routes" : "chooses again", x, z, why);
            ChooseAgain(ctx, own, brain);
        };
        bool gone = WaitsForNothing(brain), idle = w.frames >= (w.choices ? kPatience : kIdle) * rate;
        if (!w.path || w.walks > rate / 4 + 2 || R32(w.path + kWhose) != t || !G<uint8_t>(w.path + kUnderWay)) {
            if (SeesEnemy(own, brain)) w.frames = 0;  // it stands to shoot
            else if (gone || idle) choose(gone ? "what it waits for is gone" : "no way to walk");
            continue;
        }
        uint16_t at = G<uint16_t>(w.path + kAt), count = G<uint16_t>(w.path + kCount);
        const float(&heading)[3] = G<float[3]>(w.path + kHeading);
        float dx = heading[0] - x, dz = heading[2] - z, far = std::hypot(dx, dz);
        if (at > count || far > kFar || (far < kThere && at == count)) {  // the last is where it wanted to be
            if (gone || idle) choose(gone ? "what it waits for is gone" : "nothing to do");
            continue;
        }
        if (far < kThere) {
            if (logged++ < 60) LOGR("bot routes: %u goes on from point %u of %u at %.2f %.2f", i, at, count, x, z);
            w.frames = 0;
            const X86Context before = ctx;
            ctx.eax = w.path;
            kernel::CallGuest(ctx, kNextPoint, {1, 0});
            ctx = before;
            continue;
        }
        if (w.frames > (patience + kPushes) * rate) {
            if (logged++ < 60) LOGR("bot routes: %u is carried %.2f m to point %u of %u at %.2f %.2f", i, far, at, count, x, z);
            Carry(w, t, heading);
            continue;
        }
        // it is still at rest for this until it walks by itself
        float step = (std::min)(kPace / float(rate), far);
        G<float>(t + kPlace) = w.x = x + dx / far * step;
        G<float>(t + kPlace + 8) = w.z = z + dz / far * step;
    }
}

// the next point of a way, cdecl (which way round, 0), the way in eax
X86_EXTERN_FUNC(__imp__sub_0004AE90);
X86_FUNC(sub_0004AE90) {
    if (Way* w = Ours() ? WayOf(R32(ctx.eax + kWhose)) : nullptr) w->path = ctx.eax;
    __imp__sub_0004AE90(ctx, base);
}

// a player on its way, cdecl (the way)
X86_EXTERN_FUNC(__imp__sub_0004B010);
X86_FUNC(sub_0004B010) {
    uint32_t path = R32(ctx.esp + 4);
    if (Way* w = Ours() ? WayOf(R32(path + kWhose)) : nullptr) {
        w->path = path;
        w->walks = 0;
    }
    __imp__sub_0004B010(ctx, base);
}

// Whom a computer player goes after, cdecl (its own data): a slot, -1 for nobody. By their character some never hunt and
// others only at times; they live off the weapons lying about. In a mode that leaves none (Gun Game, Infection, One in the
// Chamber) those had nothing to do and stood where they came in, on any map: they go for the nearest instead.
X86_EXTERN_FUNC(__imp__sub_0001DA80);
X86_FUNC(sub_0001DA80) {
    constexpr uint32_t kOwner = 0x0C, kCharacter = 0x83, kAfter = 0x75F;
    constexpr uint8_t kCoward = 2;  // who runs from one this near, as the game has just told him to
    constexpr float kTooNear = 4.5f;
    uint32_t own = R32(ctx.esp + 4), who = R32(own + kOwner), brain = R32(own + kBrain);
    __imp__sub_0001DA80(ctx, base);
    if (who && brain && game::BombDefusal()) {  // one with something to do for its side goes after nobody it does not see
        const Way* w = WayOf(who);
        if (w && game::BombBotBusy(match_slots::kPeople + uint32_t(w - g_ways.data())) && !SeesEnemy(own, brain)) {
            ctx.eax |= 0xFF;
            return;
        }
    }
    if (int8_t(ctx.eax) >= 0 || !who || !brain || !R32(kMatch) || !game::ModeSpawnWeapons()) return;
    float far = 0;
    int enemy = NearestEnemy(ctx, who, G<int8_t>(brain + kAfter), far);
    if (enemy < 0 || (G<uint8_t>(brain + kCharacter) == kCoward && far < kTooNear)) return;
    ctx.eax = (ctx.eax & ~0xFFu) | uint32_t(enemy);
}

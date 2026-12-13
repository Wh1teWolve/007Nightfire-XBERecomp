#include "game/bot_routes.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "common/match_slots.h"
#include "core/log.h"
#include "game/pc_maps.h"
#include "game/ravine.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMatch = 0x260018, kPaused = 0x1F65A8;
constexpr uint32_t kBots = match_slots::kComputerObjects, kBotSize = match_slots::kSize, kBotCount = match_slots::kComputerCount;
constexpr uint32_t kPlace = 0x24, kOwn = 0xBC, kRemoved = 0xCC, kHealth = 0x90, kEnemy = 0x148;
constexpr uint32_t kRate = 0x17C0F4;  // frames a second
// a player's way: the point it heads to, its number and how many there are, and whose it is
constexpr uint32_t kHeading = 0x34, kAt = 0x44, kCount = 0x46, kUnderWay = 0x58, kWhose = 0x98;
constexpr uint32_t kNextPoint = 0x4AE90;

constexpr float kStill = 0.25f;     // metres: no further than that from where it came to rest
constexpr uint32_t kPatience = 1;   // seconds
constexpr float kThere = 0.5f;      // the point counts as reached
constexpr float kPace = 2.5f;       // metres a second
constexpr float kFar = 8.0f;

struct Way {
    uint32_t who = 0, path = 0, frames = 0;
    float x = 0, z = 0;
};
std::array<Way, match_slots::kComputers> g_ways;

Way* WayOf(uint32_t who) {
    for (uint32_t i = 0; who && i < (std::min)(R32(kBotCount), uint32_t(g_ways.size())); i++)
        if (R32(kBots + i * kBotSize) == who) return &g_ways[i];
    return nullptr;
}

bool Ours() { return R32(kMatch) && (game::PcMapNumber() || game::OnRavine()); }

}  // namespace

void game::BotRoutesFrame(X86Context& ctx) {
    if (!Ours()) return;
    for (uint32_t i = 0; i < (std::min)(R32(kBotCount), uint32_t(g_ways.size())); i++) {
        uint32_t t = R32(kBots + i * kBotSize);
        Way& w = g_ways[i];
        if (!t || t != w.who) {
            w = {t};
            continue;
        }
        uint32_t own = R32(t + kOwn);
        float x = G<float>(t + kPlace), z = G<float>(t + kPlace + 8);
        bool rests = std::hypot(x - w.x, z - w.z) < kStill;
        if (!rests || (R32(t + kRemoved) & 0x10) || !(G<float>(own + kHealth) > 0) || R32(own + kEnemy)) {
            w.x = x;
            w.z = z;
            w.frames = 0;
            continue;
        }
        if (++w.frames < kPatience * R32(kRate)) continue;
        if (!w.path || R32(w.path + kWhose) != t || !G<uint8_t>(w.path + kUnderWay)) continue;
        uint16_t at = G<uint16_t>(w.path + kAt), count = G<uint16_t>(w.path + kCount);
        float dx = G<float>(w.path + kHeading) - x, dz = G<float>(w.path + kHeading + 8) - z, far = std::hypot(dx, dz);
        if (at > count || far > kFar) continue;
        static int logged = 0;
        if (far < kThere) {
            if (at == count) continue;  // where it wanted to be
            if (logged++ < 40) LOGR("bot routes: %u goes on from point %u of %u at %.2f %.2f", i, at, count, x, z);
            const X86Context before = ctx;
            ctx.eax = w.path;
            kernel::CallGuest(ctx, kNextPoint, {1, 0});
            ctx = before;
            continue;
        }
        if (w.frames == kPatience * R32(kRate) && logged++ < 40)
            LOGR("bot routes: %u is helped %.2f m to point %u of %u at %.2f %.2f", i, far, at, count, x, z);
        // it is still at rest for this until it walks by itself
        float step = (std::min)(kPace / float((std::max)(R32(kRate), 1u)), far);
        x += dx / far * step;
        z += dz / far * step;
        G<float>(t + kPlace) = w.x = x;
        G<float>(t + kPlace + 8) = w.z = z;
    }
}

// the next point of a way, cdecl (which way round, 0), the way in eax
X86_EXTERN_FUNC(__imp__sub_0004AE90);
X86_FUNC(sub_0004AE90) {
    if (Way* w = Ours() ? WayOf(R32(ctx.eax + kWhose)) : nullptr) w->path = ctx.eax;
    __imp__sub_0004AE90(ctx, base);
}

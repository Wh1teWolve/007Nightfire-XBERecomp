#include "game/lan_breaks.h"

#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

#include "core/log.h"
#include "game/lan_match.h"
#include "game/level_start.h"
#include "game/pc_props.h"
#include "game/screen_breaks.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kFirstThing = 0x1DF34C, kNextThing = 0x14, kKind = 0xDB, kMiddle = 0x60, kTurn = 0x3C;
constexpr uint8_t kGlass = 0x20, kExplodes = 0x21;
constexpr int64_t kReplayed = 250;  // ms: the shot that broke it is fired again here first, and that looks better

struct Told {
    int64_t due;
    uint32_t match;
    uint16_t index;
    uint8_t peer, local;
    uint32_t prop = 0;
    bones::V at{};
};

// a screen's and a PC map's prop's: older copies have no such things in their lists, and leave them
constexpr uint16_t kScreen = 0xFFFF, kProp = 0xFFFE;
struct ScreenTold {
    bones::V middle;
    float u, v;
    uint32_t hits;
};
constexpr size_t kScreenAt = 8;  // in an event's data; for a thing its middle, as its number is another where the map was made otherwise

// By their place in the game's list as the level begins, which every copy fills in the same order from the map; 0 once
// broken: the game takes them out.
std::vector<uint32_t> g_things;
std::vector<bones::V> g_middles;  // of those
uint32_t g_level = 0, g_match = 0;
std::vector<Told> g_told;
struct DueScreen {
    int64_t due;
    uint32_t match;
    ScreenTold screen;
};
std::vector<DueScreen> g_screens;
uint32_t g_session = 0;  // that these two are of: the next one's matches have the same numbers
bool g_telling = true;

bool Fresh() { return g_level == game::LevelStarts() && g_match == lan::LastMatch().number; }

void Collect() {
    if (Fresh()) return;
    g_level = game::LevelStarts();
    g_match = lan::LastMatch().number;
    g_things.clear();
    g_middles.clear();
    for (uint32_t t = R32(kFirstThing); t && g_things.size() < kProp; t = R32(t + kNextThing))
        if (const uint8_t kind = G<uint8_t>(t + kKind); (kind == kGlass || kind == kExplodes) && !game::IsPcProp(t)) {
            g_things.push_back(t);
            g_middles.push_back(G<bones::V>(t + kMiddle));
        }
}

void ThisSession() {
    const uint32_t now = lan::SessionCount();
    if (std::exchange(g_session, now) == now) return;
    g_told.clear();
    g_screens.clear();
}

// what another copy means: the thing with that number if it is there, or the one that is; g_things.size() for none
size_t Meant(const Told& t) {
    constexpr float kSame = 0.25f;
    const auto there = [&](size_t i) { return bones::Length(g_middles[i] - t.at) < kSame; };
    if (!(bones::Length(t.at) > 0) || (t.index < g_things.size() && there(t.index))) return t.index;
    size_t i = 0;
    while (i < g_things.size() && !there(i)) i++;
    return i;
}

void Break(X86Context& ctx, uint32_t thing, uint32_t by) {
    const X86Context before = ctx;
    if (G<uint8_t>(thing + kKind) == kExplodes) {
        kernel::CallGuest(ctx, 0x20150, {thing, by, 0});
    } else {
        // a hit in its middle, straight on, as 0x20550 has it
        constexpr uint32_t kMatrixOf = 0xD6560, kAheadOf = 0xD5030, kNormal = 0x10, kPush = 0x34, kAt = 0x38;
        static const uint32_t hit = mem::AllocSystem(0x100), matrix = hit + 0xA0;
        std::memset(&G<uint8_t>(hit), 0, 0x100);
        kernel::CallGuest(ctx, kMatrixOf, {matrix, thing + kTurn});
        kernel::CallGuest(ctx, kAheadOf, {hit + kNormal, matrix});
        G<float>(hit + kPush) = -0.5f;
        std::memcpy(&G<uint8_t>(hit + kAt), &G<uint8_t>(thing + kMiddle), 12);
        ctx.esi = thing;
        ctx.edi = hit;
        kernel::CallGuest(ctx, 0x1FEE0, {});
    }
    ctx = before;
}

}  // namespace

void game::ThingBreaks(X86Context&, uint32_t object, uint32_t by) {
    if (!LanPlaying() || !Fresh()) return;
    const auto found = std::ranges::find(g_things, object);
    if (!object || found == g_things.end()) return;
    *found = 0;
    if (!g_telling) return;
    lan::Event event{};
    event.kind = lan::Kind::Break;
    event.by_peer = lan::Me();
    if (!by || !LanWho(by, event.victim_peer, event.victim_local)) event.victim_peer = event.victim_local = lan::kNobody;
    const uint16_t index = uint16_t(found - g_things.begin());
    std::memcpy(event.data, &g_match, sizeof g_match);
    std::memcpy(event.data + 4, &index, sizeof index);
    std::memcpy(event.data + kScreenAt, &g_middles[index], sizeof g_middles[index]);
    lan::Send(event);
}

void game::ScreenBreaks(bones::V middle, int hits, float u, float v) {
    if (!LanPlaying() || !Fresh() || !g_telling) return;
    lan::Event event{};
    event.kind = lan::Kind::Break;
    event.by_peer = lan::Me();
    event.victim_peer = event.victim_local = lan::kNobody;
    const ScreenTold told{middle, u, v, uint32_t(hits)};
    static_assert(kScreenAt + sizeof told <= sizeof event.data);
    std::memcpy(event.data, &g_match, sizeof g_match);
    std::memcpy(event.data + 4, &kScreen, sizeof kScreen);
    std::memcpy(event.data + kScreenAt, &told, sizeof told);
    lan::Send(event);
}

void game::PropBreaks(uint32_t number) {
    if (!LanPlaying() || !Fresh() || !g_telling) return;
    lan::Event event{};
    event.kind = lan::Kind::Break;
    event.by_peer = lan::Me();
    event.victim_peer = event.victim_local = lan::kNobody;
    std::memcpy(event.data, &g_match, sizeof g_match);
    std::memcpy(event.data + 4, &kProp, sizeof kProp);
    std::memcpy(event.data + kScreenAt, &number, sizeof number);
    lan::Send(event);
}

void game::TakeBreak(const lan::Event& event) {
    constexpr size_t kMost = 1024;
    ThisSession();
    Told told{lan::Clock() + kReplayed, 0, 0, event.victim_peer, event.victim_local};
    std::memcpy(&told.match, event.data, sizeof told.match);
    std::memcpy(&told.index, event.data + 4, sizeof told.index);
    if (told.index == kScreen) {
        DueScreen screen{told.due, told.match, {}};
        std::memcpy(&screen.screen, event.data + kScreenAt, sizeof screen.screen);
        if (g_screens.size() < kMost) g_screens.push_back(screen);
        return;
    }
    if (told.index == kProp) std::memcpy(&told.prop, event.data + kScreenAt, sizeof told.prop);
    else std::memcpy(&told.at, event.data + kScreenAt, sizeof told.at);
    if (g_told.size() < kMost) g_told.push_back(told);
}

void game::ShareBreaks(X86Context& ctx) {
    Collect();
    ThisSession();
    std::erase_if(g_told, [&](const Told& t) { return t.match < g_match; });
    std::erase_if(g_screens, [&](const DueScreen& s) {
        if (s.match > g_match || (s.match == g_match && lan::Clock() < s.due)) return false;
        if (s.match < g_match) return true;
        const X86Context before = ctx;
        g_telling = false;
        ScreenBrokenElsewhere(ctx, s.screen.middle, int(std::min(s.screen.hits, 3u)), s.screen.u, s.screen.v);
        g_telling = true;
        ctx = before;
        return true;
    });
    for (size_t i = 0; i < g_told.size();) {
        const Told t = g_told[i];
        if (t.match != g_match || lan::Clock() < t.due) {
            i++;
            continue;
        }
        g_told.erase(g_told.begin() + ptrdiff_t(i));
        if (t.index == kProp) {
            g_telling = false;
            PcPropBrokenElsewhere(ctx, t.prop);
            g_telling = true;
            continue;
        }
        const size_t thing = Meant(t);
        if (thing >= g_things.size() || !g_things[thing]) continue;
        LOGR("lan: thing %u broken elsewhere breaks here", unsigned(thing));
        g_telling = false;
        Break(ctx, g_things[thing], LanPlayer(t.peer, t.local));
        g_telling = true;
        g_things[thing] = 0;
    }
}

// what explodes does, cdecl (object, by whom, by what)
X86_EXTERN_FUNC(__imp__sub_00020150);
X86_FUNC(sub_00020150) {
    constexpr uint32_t kOwn = 0xBC, kBroken = 0x17;
    const uint32_t object = R32(ctx.esp + 4);
    if (!G<uint8_t>(R32(object + kOwn) + kBroken)) game::ThingBreaks(ctx, object, R32(ctx.esp + 8));
    __imp__sub_00020150(ctx, base);
}

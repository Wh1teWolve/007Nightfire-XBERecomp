// The kill feed's lines and where they go. A line for the mode comes from what changes between frames: a player who
// takes up the flag, a blueprint, a key or a crystal, then scores as it leaves them; a flag that goes home by itself;
// an uplink that changes hands; a target destroyed.
#include "game/kill_feed.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "common/kill_feed.h"
#include "common/match_slots.h"
#include "common/translations.h"
#include "common/ui_atlas.h"
#include "game/hud_corner.h"
#include "core/log.h"
#include "game/round_modes.h"
#include "game/scoreboard.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
namespace slots = match_slots;

constexpr uint32_t kMultiplayer = 0x260018, kLevel = 0x1F658C, kMenusLevel = 0x07000048;
constexpr uint32_t kTeamPlay = 0x260024, kMode = 0x26003C, kHumans = 0x260044, kMatchStep = 0x262920;
constexpr uint32_t kAssassination = 0x400;  // has sides without team play
constexpr uint32_t kScore = slots::kScores + 0x18, kDoes = slots::kScores + 0x26;
constexpr uint32_t kText = 0x6D460;  // cdecl (id, 0)
constexpr uint32_t kTeamNames[] = {0x1C7, 0x1C8};
// the modes' things, their object first, and its state
constexpr uint32_t kFlags = 0x263740, kDishes = 0x2633D8, kThingSize = 0x44, kDishCount = 8, kThingState = 0xD0;
constexpr uint32_t kTargets[] = {0x261AF8, 0x261B40};  // Phoenix's and MI6's, their health from 2000
constexpr uint32_t kFlagMode = 0x20000004, kUplink = 0x60000008, kDemolition = 0x20000040, kProtection = 0x20000080;

// views: one per player, their rectangle on the 640 by 480 frame
constexpr uint32_t kViews = 0x1F661C, kViewLeft = 0xDC, kViewRight = 0xE0, kViewTop = 0xE4, kViewBottom = 0xE8;
constexpr float kFrameWidth = 640, kFrameHeight = 480;

// the game's colours: red, green, blue, alpha from the top; the teams' as the scoreboard has them
constexpr uint32_t kTeamColours[] = {0xE23E48FF, 0x4A80ECFF};  // Phoenix, MI6
constexpr uint32_t kOwnColour = 0xF4C670FF, kOthersColour = 0xF0EADEFF;

// what a player carries for the mode, bits of its u16 at kDoes
struct Carried {
    uint16_t bit;
    const char* took;
    const char* scored;
};
constexpr Carried kCarried[] = {{1, "took the flag", "captured the flag"},
                                {2, "took the blueprint", "delivered the blueprint"},
                                {4, "took the key", "used the key"},
                                {8, "took the crystal", "delivered the crystal"}};

struct Seen {
    bool on = false;
    std::array<uint16_t, slots::kAll> does{};
    std::array<float, slots::kAll> score{};
    std::array<int, 2> flags{}, targets{};
    std::array<int, kDishCount> dishes{};
};
Seen g_seen;

bool Sides() { return R32(kTeamPlay) || R32(kMode) == kAssassination; }

uint32_t TeamOf(uint32_t slot) { return R32(slots::kTeams + slot * slots::kSize); }

uint32_t ColourOf(uint32_t slot) {
    const int before = game::TeamAtDeath(slot);  // Infection turns the one killed at once
    uint32_t team = before >= 0 ? uint32_t(before) : TeamOf(slot);
    if (Sides() && team < 2) return kTeamColours[team];
    return slot < slots::kPeople ? kOwnColour : kOthersColour;
}

std::string TeamName(X86Context& ctx, uint32_t team) {
    const X86Context before = ctx;
    uint32_t text = kernel::CallGuest(ctx, kText, {kTeamNames[team & 1], 0});
    ctx = before;
    constexpr size_t kMost = 40;
    return text ? ui::Utf8({&G<char>(text), strnlen(&G<char>(text), kMost)}) : std::string();
}

void Say(X86Context& ctx, uint32_t slot, const char* what) {
    killfeed::Line line;
    line.by = game::MatchName(ctx, slot);
    line.by_colour = ColourOf(slot);
    line.text = game::PanelText(what);
    killfeed::Add(std::move(line));
}

void SayTeam(X86Context& ctx, uint32_t team, const char* what) {
    killfeed::Line line;
    line.by = TeamName(ctx, team);
    line.by_colour = kTeamColours[team & 1];
    line.text = game::PanelText(what);
    killfeed::Add(std::move(line));
}

int StateOf(uint32_t record) { return R32(record) ? G<int16_t>(R32(record) + kThingState) : -1; }

template <class F>
void Each(F f) {
    for (uint32_t s = 0; s < slots::kAll; s++)
        if (R32(slots::kObjects + s * slots::kSize)) f(s);
}

void Look(Seen& now) {
    Each([&](uint32_t s) {
        now.does[s] = G<uint16_t>(kDoes + s * slots::kSize);
        now.score[s] = G<float>(kScore + s * slots::kSize);
    });
    for (uint32_t t = 0; t < 2; t++) {
        now.flags[t] = StateOf(kFlags + t * kThingSize);
        now.targets[t] = StateOf(kTargets[t]);
    }
    for (uint32_t i = 0; i < kDishCount; i++) now.dishes[i] = StateOf(kDishes + i * kThingSize);
}

void Changes(X86Context& ctx, const Seen& was, const Seen& now) {
    uint32_t mode = R32(kMode);
    std::array<bool, 2> captured{};
    Each([&](uint32_t s) {
        for (const Carried& c : kCarried) {
            bool had = was.does[s] & c.bit, has = now.does[s] & c.bit;
            if (!had && has) Say(ctx, s, c.took);
            // a carrier who scores as it lets go has brought it in; one who dies drops it
            if (had && !has && now.score[s] > was.score[s]) {
                Say(ctx, s, c.scored);
                if (c.bit == 1 && TeamOf(s) < 2) captured[1 - TeamOf(s)] = true;
            }
        }
    });
    if (mode == kFlagMode)
        for (uint32_t t = 0; t < 2; t++)
            if (was.flags[t] == 2 && now.flags[t] == 0 && !captured[t]) SayTeam(ctx, t, "flag returned");
    if (mode == kUplink)
        for (uint32_t i = 0; i < kDishCount; i++)
            if (now.dishes[i] != was.dishes[i] && (now.dishes[i] == 0 || now.dishes[i] == 1))
                SayTeam(ctx, uint32_t(now.dishes[i]), "took an uplink");
    if (mode == kDemolition || mode == kProtection)
        for (uint32_t t = 0; t < 2; t++)
            if (was.targets[t] > 0 && now.targets[t] == 0) SayTeam(ctx, t, "target destroyed");
}

}  // namespace

void game::StartKillFeed() {
    killfeed::Clear();
    g_seen = {};
}

void game::FeedDeath(X86Context& ctx, int by, uint32_t victim, const wheel::Item& weapon, bool head) {
    if (!R32(kMultiplayer) || R32(kLevel) == kMenusLevel || victim >= slots::kAll) return;
    killfeed::Line line;
    if (by < 0 || uint32_t(by) >= slots::kAll) {
        line.by = MatchName(ctx, victim);
        line.by_colour = ColourOf(victim);
        line.text = PanelText("died");
    } else {
        line.by = MatchName(ctx, uint32_t(by));
        line.by_colour = ColourOf(uint32_t(by));
        line.weapon = weapon;
        line.headshot = head;
        line.victim = MatchName(ctx, victim);
        line.victim_colour = ColourOf(victim);
        if (game::TeamAtDeath(victim) >= 0) LOGR("killfeed: slot %u shown in the colour of the side it died on", victim);
        if (weapon.name.empty()) line.text = PanelText("killed") + " " + line.victim;
    }
    killfeed::Add(std::move(line));
}

void game::KillFeedFrame(X86Context& ctx) {
    bool match = R32(kMultiplayer) && R32(kLevel) != kMenusLevel && R32(slots::kObjects);
    if (!match) {
        g_seen.on = false;
        return killfeed::SetViews({});
    }
    Seen now;
    now.on = true;
    Look(now);
    if (g_seen.on && !R32(kMatchStep)) Changes(ctx, g_seen, now);
    g_seen = now;

    std::vector<std::string> names;
    Each([&](uint32_t s) {
        const char* record = &G<char>(slots::kRecords + s * slots::kSize);
        names.emplace_back(record, strnlen(record, 16));
        names.push_back(MatchName(ctx, s));
    });
    std::vector<killfeed::View> views;
    for (uint32_t p = 0; p < std::min(R32(kHumans), slots::kPeople); p++) {
        uint32_t view = R32(kViews + p * 4);
        if (!view) continue;
        game::QuietKillNotices(p, names);
        killfeed::View v;
        v.left = G<float>(view + kViewLeft) / kFrameWidth;
        v.right = G<float>(view + kViewRight) / kFrameWidth;
        v.top = G<float>(view + kViewTop) / kFrameHeight;
        v.bottom = G<float>(view + kViewBottom) / kFrameHeight;
        if (!(v.right > v.left && v.bottom > v.top)) continue;
        game::Corner corner = game::ScoreCorner(p);
        v.right_side = corner.right;
        v.x = corner.found ? corner.x : corner.right ? v.right - 0.03f * (v.right - v.left) : v.left + 0.03f * (v.right - v.left);
        v.y = corner.found ? corner.y : v.top + 0.12f * (v.bottom - v.top);
        views.push_back(v);
    }
    killfeed::SetViews(std::move(views));
}

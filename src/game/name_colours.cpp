// The names panel (0xB54D0) gives each name its team's colour, the same for every player who sees it: red for team 0,
// blue for team 1, and teal for all without teams. Here a name is blue for the players on its team and red for the
// rest, so without teams all are red, and in team play the others on the radar are too. The two colours are those the
// radar has for the teams, lighter than the names' own. A name's item points at the text in its player's record, which says whose it is.
#include "game/name_colours.h"

#include "common/match_slots.h"
#include "common/options.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

// the match's players, bots after the four players
constexpr uint32_t kRecords = match_slots::kRecords;  // starts with the name
constexpr uint32_t kRecordSize = match_slots::kSize;
constexpr uint32_t kRecordCount = match_slots::kAll;
constexpr uint32_t kRecordTeam = 0x20;
constexpr uint32_t kNoTeam = 2;
// two players are on one side as 0x9DF20 has it
constexpr uint32_t kTeamPlay = 0x260024;
constexpr uint32_t kMode = 0x26003C;
constexpr uint32_t kAssassination = 0x400;  // has sides without team play

// 2D item
constexpr uint32_t kItemColour = 0x10;  // red, green, blue, alpha from the top
constexpr uint32_t kItemText = 0x18;
// the game's own for Phoenix, team 0, and MI6, team 1, on the radar and by the score
constexpr uint32_t kRed = 0xD22D35FF;
constexpr uint32_t kBlue = 0x2D61D2FF;
constexpr uint32_t kWhite = 0x7F7F7FFF;  // on the radar without teams

uint32_t TeamOf(uint32_t player) { return R32(kRecords + player * kRecordSize + kRecordTeam); }

bool HasSides() { return R32(kTeamPlay) || R32(kMode) == kAssassination; }

bool Friends(uint32_t a, uint32_t b) {
    if (!HasSides()) return false;
    return TeamOf(a) != kNoTeam && TeamOf(a) == TeamOf(b);
}

}  // namespace

void game::ColourNames(uint32_t player, uint32_t items, uint32_t count) {
    if (!Opt().name_colours || !items || player >= kRecordCount) return;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t item = R32(items + i * 4);
        uint32_t record = item ? R32(item + kItemText) - kRecords : UINT32_MAX;
        if (record >= kRecordCount * kRecordSize || record % kRecordSize) continue;
        G<uint32_t>(item + kItemColour) = Friends(player, record / kRecordSize) ? kBlue : kRed;
    }
}

bool game::RadarEnemy(uint32_t player, uint32_t other) { return !Friends(player, other); }

uint32_t game::TeamColour(uint32_t player) {
    constexpr uint32_t kMultiplayer = 0x260018;
    if (!R32(kMultiplayer) || !HasSides() || player >= kRecordCount) return 0;
    uint32_t team = TeamOf(player);
    return team == 0 ? kRed : team == 1 ? kBlue : 0;
}

// the game has just given it its team's colour, or white without teams
void game::ColourBlip(uint32_t player, uint32_t item) {
    uint32_t& colour = G<uint32_t>(item + kItemColour);
    if (!R32(kTeamPlay)) {
        if (Opt().radar_dots && colour == kWhite) colour = kRed;
        return;
    }
    if (!Opt().name_colours || player >= kRecordCount || TeamOf(player) != 0) return;
    if (colour == kRed) {
        colour = kBlue;
    } else if (colour == kBlue) {
        colour = kRed;
    }
}

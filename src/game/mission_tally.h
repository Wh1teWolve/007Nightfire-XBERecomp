#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "xdk/hle.h"

// A mission's tally on top of the game's: the 007 Bonus pays for each token found, player 1's headshots are counted
// and shown on Mission Stats (mission_tally.cpp)
namespace game {

void HeadContact(uint32_t round, uint32_t character, uint32_t contact);  // one of player 1's touched a living character
void HeadshotsFrame();                                                   // each frame of the game's
// a message to a page's widget (pc_fighters.cpp's hook of 0x72820): Mission Stats' rows are kept
void NoteStatsMessage(X86Context& ctx);

// a row of Mission Stats as the game made it: its label's text id (0 for those of a label alone, kHeadshotsRow for
// ours), then label, Current, Target, TOTAL
constexpr uint32_t kHeadshotsRow = 1, kBondMovesRow = 0x165, kHealthRow = 0x15F, kBonusRow = 0x161;
struct StatsRow {
    uint32_t label = 0;
    std::string cells[4];
};
const std::vector<StatsRow>& MissionStatsRows();  // since the page was last filled

}  // namespace game

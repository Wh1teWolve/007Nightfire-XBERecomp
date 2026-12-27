#pragma once
#include <cstdint>

struct X86Context;

// The missions on foot: their objectives' box and the band they end with (common/mission_notice.h).
namespace game {

void MissionNoticeFrame(bool menu, bool photo);  // each frame; whether a menu or photo mode is up
// a message the game sends: true for a mission's end, which is told here and goes no further
bool TakeMissionEnd(X86Context& ctx, uint32_t kind, uint32_t text);
// the game's heap starts over, for another level or the same one again: its panels are gone
void ForgetMissionNotices();

}  // namespace game

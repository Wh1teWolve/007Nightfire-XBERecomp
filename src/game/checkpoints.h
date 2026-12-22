#pragma once
#include <cstdint>
#include <vector>

#include "common/recomp_pages.h"
#include "xdk/hle.h"

// the pause menu's CHECKPOINTS page, from checkpoints.cpp; options_menu.cpp shows it among OPTIONS' categories
namespace game {

// LAST CHECKPOINT, then the mission's parts when it has more than one; none outside a single player mission
std::vector<app::RecompPages::Line> CheckpointLines(X86Context& ctx);
uint32_t MissionPlayed();  // its first level, 0 outside a single player mission
bool MissionToSave();  // a single player mission is up and Bond lives
void LoadCheckpoint(X86Context& ctx, uint32_t player, int line);  // a line CheckpointLines gave

}  // namespace game

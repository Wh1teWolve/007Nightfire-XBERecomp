#pragma once
#include <cstdint>
#include <string>

#include "xdk/hle.h"

namespace game {

void LoadFaces(X86Context& ctx);  // a match is made: the characters' faces, for the scoreboard
void ScoreboardFrame(X86Context& ctx, bool menu);  // each frame, once the input is read; a menu is up
std::string MatchName(X86Context& ctx, uint32_t slot);  // a player's in the match, UTF-8

}  // namespace game

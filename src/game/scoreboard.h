#pragma once
#include "xdk/hle.h"

namespace game {

void LoadFaces(X86Context& ctx);  // a match is made: the characters' faces, for the scoreboard
void ScoreboardFrame(X86Context& ctx, bool menu);  // each frame, once the input is read; a menu is up

}  // namespace game

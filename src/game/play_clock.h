#pragma once

#include <chrono>

namespace game {

bool Paused();  // the pause menu is up, and the world stands still: not in an online match

// the time as steady_clock has it, but it stands still while Paused: for what moves on a clock of ours in the world or in
// a player's hands
std::chrono::steady_clock::time_point PlayNow();

}  // namespace game

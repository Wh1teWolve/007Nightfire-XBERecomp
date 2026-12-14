#pragma once

namespace game {

// a finished multiplayer match is waiting for a player before its scoreboard
bool MatchEndWaits();
// the cameras show the players from outside: from that wait until the scoreboard's level
bool MatchEndCamera();

}  // namespace game

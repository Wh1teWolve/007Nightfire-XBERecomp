#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Where the multiplayer score of a player of this screen was drawn last (hud.cpp), for the kill feed under it
namespace game {

struct Corner {
    bool found = false;
    bool right = false;  // the score stands on the right, the radar on the left
    float x = 0, y = 0;  // its outer edge and its foot, as parts of the display
};
Corner ScoreCorner(uint32_t player);
// The game's notice under the score of a kill, a death or a suicide ("Killed %s", "Defeated by %s", "%s defeated",
// "%s eliminated self") is the kill feed's now: one that names a player is hidden. The flag's name a team.
void QuietKillNotices(uint32_t player, const std::vector<std::string>& names);

}  // namespace game

#pragma once
#include <cstdint>
#include <vector>

// the multiplayer loadouts of this run of the game (src/game/loadouts.cpp): two weapons each, by Custom's numbers, the
// second 0 for none; the first loadout's 0, 0 while it is the set's starting weapon alone. One at the least, five at the
// most. Not kept in settings.toml: each run starts with the one, as Loadouts starts off (the user's ask).
namespace game {
std::vector<uint32_t>& SavedLoadouts();
}

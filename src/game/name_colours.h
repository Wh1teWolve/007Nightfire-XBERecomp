#pragma once
#include <cstdint>

// The names over players in multiplayer, red for enemies and blue for friends: game::Options::name_colours.
namespace game {

void ColourNames(uint32_t player, uint32_t items, uint32_t count);  // the player's names panel was placed

}  // namespace game

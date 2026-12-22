#pragma once
#include <cstdint>

// The names over players in multiplayer, Phoenix's red for enemies and MI6's blue for friends: game::Options::name_colours.
namespace game {

void ColourNames(uint32_t player, uint32_t items, uint32_t count);  // the player's names panel was placed

void ColourBlip(uint32_t player, uint32_t item);  // someone on the player's radar, as the names
bool RadarEnemy(uint32_t player, uint32_t other);  // not on the player's side: everyone without sides

// the 2D colour of the player's team, as the game has it on the radar; 0 without teams
uint32_t TeamColour(uint32_t player);

}  // namespace game

#pragma once
#include <cstdint>

// The line of health and armour: the multiplayer's in single player, in place of the wheel, and the modern one in either,
// by game::Options::health_bar and health_bar_multiplayer.
namespace game {

void OfferHealthBar();              // before a player's HUD is made
void PlaceHealthBar(uint32_t hud);  // and after

}  // namespace game

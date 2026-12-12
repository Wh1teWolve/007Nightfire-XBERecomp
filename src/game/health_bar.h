#pragma once
#include <cstdint>

// The multiplayer's line of health and armour in single player, in place of the wheel: game::Options::health_bar.
namespace game {

void OfferHealthBar();              // before a player's HUD is made
void PlaceHealthBar(uint32_t hud);  // and after

}  // namespace game

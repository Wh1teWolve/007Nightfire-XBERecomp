#pragma once
#include <cstdint>
#include <vector>

// The line of health and armour: the multiplayer's in single player, in place of the wheel, and the modern one in either,
// by game::Options::health_bar and health_bar_multiplayer.
namespace game {

void OfferHealthBar();              // before a player's HUD is made
void PlaceHealthBar(uint32_t hud);  // and after

// The wheel's own picture has a soft edge; a thin sharp ring is drawn round each wheel shown (sharp_hud.h DrawWheelRim).
struct WheelRim {
    uint32_t item;   // one of its pieces
    std::vector<uint32_t> pieces;  // all of them, any of which puts it in the 2D layer being drawn
    float x, y;      // its middle on the 640x480 frame, as the game places its items
    float radius;
    uint32_t colour;  // RGBA, 0x80 whole: its outer pieces', the armour's while it shows, else the health's
};
std::vector<WheelRim> WheelRims();

}  // namespace game

#pragma once
#include <cstdint>

struct X86Context;

// The rounds or the beam's bar over the ammo text in multiplayer, by game::Options::ammo_counter_multiplayer. The game
// has the text alone there.
namespace game {

uint32_t MatchAmmoText(uint32_t player);  // the 2D item of the player's number when something goes over it, or 0
// once its layer is drawn; right: the number's right side on the 640x480 frame, after the widescreen's
void DrawMatchAmmo(X86Context& ctx, uint32_t player, float right);

}  // namespace game

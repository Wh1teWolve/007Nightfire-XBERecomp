#pragma once

#include <cstdint>

struct X86Context;

namespace game {

// one who is out until the next round watches the others (spectate.cpp)
void SpectateFrame(X86Context& ctx);   // each frame of a match
void SpectateKeys(const float* actions);  // the players' action values, once the keys are in them
bool Spectating(uint32_t player);
void SpectateBeforeViews(X86Context& ctx);  // the camera behind the one watched while the views draw
void SpectateAfterViews();
// the HUD of one who watches: the health of the one watched, as of the given most and the armour of 50
bool SpectatedHealth(uint32_t player, float most, float& health, float& armour);
// the view's camera is the one behind the one watched (in) and its own again (out), for the radar and the names over heads
bool SpectateCamera(uint32_t player, bool in);
// the slot of the one a player watches, or -1
int SpectatedSlot(uint32_t player);

}  // namespace game

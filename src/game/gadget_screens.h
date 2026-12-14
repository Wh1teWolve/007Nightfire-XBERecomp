#pragma once
#include <cstdint>

namespace game {

// The screens of Bond's phone (the grapple) and of the Decryptor, moving pictures of our own (gadget_art.h) in place of
// the game's still ones; the setting GADGET SCREENS AND TERMINALS. Game thread, once a frame.
void UpdateGadgetScreens();
void SeeGrapplePoint(uint32_t player, bool seen);  // each frame the ammo panel is up: whether it marks a point

}  // namespace game

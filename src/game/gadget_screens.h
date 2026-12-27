#pragma once
#include <cstdint>

namespace game {

// The screens of Bond's phone (phone_gadget.h) and of the Decryptor, moving pictures of our own (gadget_art.h) in place
// of the game's still ones; the setting GADGET SCREENS AND TERMINALS, but for the phone's large one, which is its use. Game thread, once a frame.
void UpdateGadgetScreens();
bool DecryptorInHand(uint32_t player);

}  // namespace game

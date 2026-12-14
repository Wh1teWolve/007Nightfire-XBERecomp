#pragma once
#include "xdk/hle.h"

namespace game {

// The computers, keypads and last terminal of the Phoenix building, and the space station's screens, with moving screens of our own (terminal_art.h) in
// place of the game's still ones, and the Q-Worm's work shown on the computer it is put in; the setting GADGET SCREENS AND TERMINALS.
// Game thread, once a frame.
void UpdateTerminalScreens();

}  // namespace game

#pragma once
#include "xdk/hle.h"

namespace game {

// The page a lock's code is put in on, with the setting GADGET SCREENS AND TERMINALS: a panel, keys and digits of our own over the
// game's, which still take the mouse, the keys and the pad.
void UpdateCodePage(X86Context& ctx, uint32_t record);  // each frame, the menus' page
void PrepareCodePage();                                // in a level with such locks, ahead of time
bool CodePageBox(uint32_t widget);                      // one of its boxes, which ours takes the place of

}  // namespace game

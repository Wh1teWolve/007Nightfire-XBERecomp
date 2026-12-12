#pragma once
#include "xdk/hle.h"

// An achievement just unlocked, shown at the top right over whatever the game shows: its picture, title and what it was
// for, with one of the game's own sounds.
namespace game {

bool UnlockNoticeUp();
void DrawUnlockNotice(X86Context& ctx);  // between frame::Begin and frame::End

}  // namespace game

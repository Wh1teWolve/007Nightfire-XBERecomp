#pragma once

#include "xdk/hle.h"

namespace game {

// Once a frame, on the maps whose routes are ours (Ravine and the PC version's): a computer's player that has come to a
// standstill on its way is sent on.
void BotRoutesFrame(X86Context& ctx);

void BotChooseAgain(X86Context& ctx, uint32_t object);  // a computer's player looks for something else to do
bool BotSeesEnemy(uint32_t object);

}  // namespace game

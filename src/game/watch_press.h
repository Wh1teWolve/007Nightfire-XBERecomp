#pragma once

#include <cstdint>

struct X86Context;

namespace game {

// before a player's weapon input (0xBB300): a press of fire while the laser watch lowers or is drawn counts once it is ready
void WatchPress(X86Context& ctx, uint32_t player);

}  // namespace game

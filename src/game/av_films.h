#pragma once
#include <cstdint>

#include "xdk/hle.h"

// The game's films played again from the main menu's AV Options page (src/game/av_films.cpp).
namespace game {

bool ExplainFilms(X86Context& ctx, uint32_t page);  // its row's line in the description box

}  // namespace game

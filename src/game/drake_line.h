#pragma once
#include <cstdint>

#include "xdk/hle.h"

// Taunts of Drake's that Equinox has loaded and never plays (drake_line.cpp).
namespace game {

void DrakeLineAsked(uint32_t sound);    // the game asks for a sound, one player only
void DrakeLineFrame(X86Context& ctx);  // once a frame

}  // namespace game

#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

struct WeaponDraw;

// The missions' wall keypads in shapes of our own (models\keypads.pcg; tools/gadgets/make_keypads.py) with MODERN TERMINALS
// on: a silver one with black glass in the Phoenix building, the silo's kind in red in Countdown, and that one grey
// elsewhere. The red light blinks as the game's does, and lights the case round it.

// What to draw for a mesh with its matrix, two things; how many, 0 for what is no keypad
uint32_t KeypadModel(X86Context& ctx, uint32_t record, uint32_t matrix, WeaponDraw* draws);
void FreeKeypadModels(X86Context& ctx);  // the level's meshes go
void ForgetKeypadBuffers();              // the game let go of all buffers

}  // namespace game

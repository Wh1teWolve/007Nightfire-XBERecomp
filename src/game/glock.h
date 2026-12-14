#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// The Glock 17 looks more of its own than the game's model: slanted cuts in its slide's sides, three grooves across its
// back, a compensator as wide as the slide round the barrel and a longer magazine, in hand, in others' hands and on the
// ground. They are the game's meshes with blocks added or their lower end moved down.
// tools/dossier/glock.py has the same shape for the dossier's picture.

// the model draws between on and off are of one, held or lying on the ground
enum class Glock { None, Held, Lying };
void DrawsGlock(Glock drawn);

// the record to draw in place of the mesh with this number, 0 for the game's own
uint32_t GlockPart(X86Context& ctx, uint32_t mesh);

void StartGlock(X86Context& ctx);  // a level starts: the last one's meshes go
void ForgetGlockBuffers();        // the game let go of all buffers

}  // namespace game

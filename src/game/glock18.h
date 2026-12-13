#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// The Glock 18 Auto has the Glock 17's model in the game. It gets slanted cuts in its slide's sides and three
// grooves across its back, a compensator as wide as the slide round the barrel and a longer magazine, in hand, in
// others' hands and on the ground: the game's meshes with blocks added or their lower end moved down.
// tools/dossier/glock18.py has the same shape for the dossier's picture.

// the model draws between on and off are of one, held or lying on the ground
enum class Glock18 { None, Held, Lying };
void DrawsGlock18(Glock18 drawn);

// the record to draw in place of the mesh with this number, 0 for the game's own
uint32_t Glock18Part(X86Context& ctx, uint32_t mesh);

void StartGlock18(X86Context& ctx);  // a level starts: its magazine's size, and the last one's meshes go
void ForgetGlock18Buffers();        // the game let go of all buffers

}  // namespace game

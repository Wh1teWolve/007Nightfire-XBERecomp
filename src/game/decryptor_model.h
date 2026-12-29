#pragma once
#include <cstdint>

#include "game/gadget_body.h"

namespace game {

// The Decryptor's body, ours (models\decryptor.pcg, tools/gadgets/make_decryptor.py) in place of the console's in Bond's
// hand: one screen, a dial and sixteen keys where the console's twelve are, so the finger that types lands on them. A copy
// without the file keeps the game's.

bool DecryptorIsOurs();
float DecryptedPart();  // how much of its work on a lock is done, 0 to 1
void DecryptorFrame(uint32_t player);  // each frame of the first-person weapon: drawn and put away without the shake that turns the lid
bool PosesDecryptor(uint32_t object);
void PoseDecryptor(uint32_t instance);
GadgetPart DecryptorBody(X86Context& ctx, uint32_t mesh);  // a mesh (its number) draws, the Decryptor in the player's hand
void FreeDecryptorBody(X86Context& ctx);                   // the level's meshes go
void ForgetDecryptorBuffers();                             // the game let go of all buffers

}  // namespace game

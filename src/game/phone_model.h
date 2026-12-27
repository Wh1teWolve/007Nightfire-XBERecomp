#pragma once
#include <cstdint>

#include "game/gadget_body.h"

namespace game {

// The phone gadget's body, ours (models\phone.pcg, tools/gadgets/make_phone.py) in place of the console's in Bond's hand:
// a larger screen in a frame, the call keys and a wheel above the digits, a third of the antenna. Cutscenes keep the
// game's, and so does a copy without the file.

GadgetPart PhoneBody(X86Context& ctx, uint32_t mesh);  // a mesh (its number) draws, the phone in the player's hand

// its screen, metres: how wide and tall, and how far below the console's screen its middle is
struct PhoneScreen {
    float wide, tall, below;
};
PhoneScreen PhoneGlass();

void FreePhoneBody(X86Context& ctx);  // the level's meshes go
void ForgetPhoneBuffers();            // the game let go of all buffers

}  // namespace game

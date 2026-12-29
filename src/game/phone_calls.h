#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game::gadget_art {
struct Call;
}

// Calls on Bond's phone (phone_gadget.h): what M, Q and Alura have to say about where he is, on every difficulty.
namespace game {

void PhoneCallsFrame(X86Context& ctx, uint32_t player);  // each frame of play, before the phone's own
bool PhoneLine(uint32_t sound);                          // a voice that none of the game's tables knows for one
void FillCall(gadget_art::Call& call);                   // the one that waits or is heard now, if any

}  // namespace game

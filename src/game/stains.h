#pragma once
#include <cstdint>

#include "game/blood.h"
#include "xdk/hle.h"

namespace game {

// the wound's blood on the character itself, where the bullet went in and out; it stays, on the body too
void StainCharacter(X86Context& ctx, uint32_t character, const Wound& wound);

// once a frame: paints some of the latest wounds, and gets the characters in sight ready to be stained, on a thread,
// before they are shot
void UpdateStains(X86Context& ctx);

// the object is freed: the next at its address is clean
void ForgetStains(uint32_t object);
void ForgetAllStains();

}  // namespace game

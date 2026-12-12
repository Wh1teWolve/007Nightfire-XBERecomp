#pragma once
#include <cstdint>

#include "game/blood.h"
#include "xdk/hle.h"

namespace game {

// Where a bullet (shot object) that hit contact, a living character, really met its model: the game's contact is on a
// rougher shape.
Wound WoundOf(X86Context& ctx, uint32_t shot, uint32_t contact, uint32_t character);

// A bullet that hit contact passed through a body on the way: the wound it left and the body's room. The game itself
// gives bodies no contacts, so this is the way they take hits.
bool ShotThroughBody(X86Context& ctx, uint32_t shot, uint32_t contact, Wound& wound, uint32_t& room);

}  // namespace game

#pragma once
#include <cstdint>

namespace game {

// A bullet (shot object) that hit contact passed through a body on the way: at is where, dir the shot's direction
// (unit). The body is jolted along it. The game itself gives bodies no contacts, so this is the way they take hits.
bool ShotThroughBody(uint32_t shot, uint32_t contact, float at[3], float dir[3]);

}  // namespace game

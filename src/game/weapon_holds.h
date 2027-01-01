#pragma once
#include <cstdint>

#include "game/bones.h"
#include "xdk/hle.h"

namespace game {

// How others hold their weapons. The game has one pose for every rifle and one for every small gun, so a weapon of
// another length or shape missed the hands: here each has its own place in the right hand, and the left hand goes to
// where that weapon is held.

bool HasHold(uint32_t object);  // a character whose weapon is held in a way of its own
void HoldWeapon(uint32_t object, uint32_t instance);  // its bones as just posed (bones.cpp)
void ForgetHold(uint32_t object);  // of one that falls
// the matrix to draw a mesh with (0xDDE50, xray.cpp): a weapon in such a hand is moved in it
uint32_t HeldMatrix(uint32_t item, uint32_t matrix);
// where the same mesh is drawn once more, in the left hand of one with two pistols; 0 for anything else
uint32_t SecondPistol(uint32_t item, uint32_t matrix);
// a point of a character, as the game has it: the muzzle goes where the weapon was moved to; matrix may be 0
void MoveMuzzle(uint32_t object, uint32_t point, uint32_t position, uint32_t matrix);
// a character's left hand moved as moved has it, its arm bent to follow and, by part, turned with it; false if the arm
// does not reach
bool MoveLeftHand(uint32_t instance, const bones::M& moved, float part = 0);

}  // namespace game

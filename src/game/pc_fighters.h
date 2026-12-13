#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// Q and Zoe, the PC version's multiplayer characters the console has not: two more rows after its 29

bool IsPcFighter(uint32_t object);                        // the object wears one's body, drawn in xray.cpp
void CopyPcFighter(uint32_t from, uint32_t to);           // the object's copy wears the same
bool PcFightersHere();                                    // their files are there
uint32_t PcFighterStandIn(uint32_t number);               // the console's in place of one of them, itself for any other
const char* PcFighterFace(uint32_t number);               // the round picture's name in xray\, null for the game's own
uint32_t PcFighterName(uint32_t number);                  // guest text, 0 for the game's own
uint32_t PcFighterText(uint32_t id);                      // the text by one of our ids, 0 for the game's own
void ListPcFighters(X86Context& ctx, uint32_t widget, uint32_t message);  // before a widget takes its message

}  // namespace game

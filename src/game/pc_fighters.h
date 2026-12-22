#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

enum class FighterLook { None, Pc, Sniper, Medic, Engineer, Mission };
FighterLook PcFighterLook(uint32_t object);               // the mesh used to draw an imported character
int PcFighterSkin(uint32_t object);                       // its mission character (mission_bodies.cpp), else -1
void CopyPcFighter(uint32_t from, uint32_t to);           // the object's copy wears the same
bool PcFightersHere();                                    // their files are there
bool RetroFightersHere();  // all of RetroWars's
bool PcFighterOffered(uint32_t number);                   // one of them, and the menus offer it now
uint32_t PcFighterStandIn(uint32_t number);               // the console host when the selected fighter is unavailable
const char* PcFighterFace(uint32_t number);               // the round picture's name in xray\, null for the game's own
uint32_t PcFighterFaceOf(uint32_t number);  // whose of the game's pictures a character without its own shows
uint32_t PcFighterName(uint32_t number);                  // guest text, 0 for the game's own
uint32_t PcFighterText(uint32_t id);                      // the text by one of our ids, 0 for the game's own
void ListPcFighters(X86Context& ctx, uint32_t widget, uint32_t message);  // before a widget takes its message

}  // namespace game

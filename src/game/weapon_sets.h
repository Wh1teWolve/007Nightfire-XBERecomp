#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// Two more weapon sets for matches, PC Weapons and Custom, which the game keeps as Random

// a menu's widget takes a message (0x72820 as tell: page, widget, message, value, value; pc_fighters.cpp): the rows of
// the weapon sets have ours before Random
void TellWeaponSets(X86Context& ctx, uint8_t* base, void (*tell)(X86Context&, uint8_t*));

// the line that explains a menu's chosen value (0x959E0, exit_menu.cpp), from a table that knows the console's sets only
bool ExplainWeaponSet(X86Context& ctx, uint32_t page);

// the set's name where the page before a match asks for Random's, 0 for the game's own
uint32_t WeaponSetText(uint32_t id, uint32_t from);

}  // namespace game

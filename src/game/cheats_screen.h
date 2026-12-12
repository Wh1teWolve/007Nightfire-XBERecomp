#pragma once
#include <cstdint>

#include "xdk/hle.h"

// the list of the game's cheats, from the Codename page's Secret Unlocks
namespace game {

// in place of the keypad, while the keyboard and mouse play; false to show the page asked for
bool ShowCheatsInstead(X86Context& ctx, uint32_t record, uint32_t page_id);
void UpdateCheatsScreen(X86Context& ctx, uint32_t record);  // each frame, the menus that take input
void PickCheat(X86Context& ctx, uint32_t page, uint32_t widget);  // a widget pressed on a page

}  // namespace game

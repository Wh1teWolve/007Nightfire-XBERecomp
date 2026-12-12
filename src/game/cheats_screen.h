#pragma once
#include <cstdint>

#include "xdk/hle.h"

// the list of the game's cheats, from the Codename page's Secret Unlocks
namespace game {

// in place of the keypad, while the keyboard and mouse play; false to show the page asked for
bool ShowCheatsInstead(X86Context& ctx, uint32_t record, uint32_t page_id);
void UpdateCheatsScreen(X86Context& ctx, uint32_t record, bool input);  // each frame, the menus' page and if it takes it
// the mouse at x, y of the page, its button down or just pressed: true while it is on the scrollbar or drags it
bool PointAtCheatsBar(X86Context& ctx, uint32_t page, int x, int y, bool down, bool click);
bool CheatHeading(uint32_t list, int row);  // not to be selected
bool CheatsList(uint32_t widget);
bool CheatWarningUp();
void PickCheat(X86Context& ctx, uint32_t page, uint32_t widget);  // a widget pressed on a page

}  // namespace game

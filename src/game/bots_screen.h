#pragma once
#include <cstdint>

#include "xdk/hle.h"

// the AI Bots page of a match's setup in place of the game's, which set up one bot at a time over three pages: all of
// them on one, and each with everything about it on the same
namespace game {

bool ShowBotsInstead(X86Context& ctx, uint32_t record, uint32_t page_id, uint32_t how);  // false to show the page asked for
bool LeaveBot(X86Context& ctx, uint32_t record);  // back goes from one bot to all of them
void UpdateBotsScreen(X86Context& ctx, uint32_t record, bool input);  // each frame, the menus' page and if it takes it
bool PointAtBotArrows(X86Context& ctx, uint32_t page, int x, int y, bool click);  // the mouse at x, y of the page
void PickBotRow(X86Context& ctx, uint32_t page, uint32_t widget);  // a widget pressed on a page
int BotRowAt(uint32_t list, int y);  // of our list, whose rows differ in height: past the last for none; -1 for another
bool BotRowShut(uint32_t list, int row);  // not to be selected
bool BotRowValued(uint32_t list, int row);  // left and right change it, and Enter goes back from the page
bool BotsList(uint32_t widget);
bool BotsListBar(uint32_t widget);  // its scrollbar, not to be seen: all rows are in view

}  // namespace game

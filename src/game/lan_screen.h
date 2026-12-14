#pragma once
#include <cstdint>

#include "xdk/hle.h"

// the page for playing with other PCs, opened from the multiplayer screen where the local players join: lists the matches
// on the local network and online, to join one of them or by its code, or host one
namespace game {

constexpr uint32_t kLanPage = 0x40000072;  // past the game's own, the achievements' and the cheats'

void UpdateLanScreen(X86Context& ctx, uint32_t record);  // each frame, the menus that take input
void PickLanGame(X86Context& ctx, uint32_t page, uint32_t widget);  // a widget pressed on a page
bool LanJoining();  // an online match is being opened or joined: the page waits for the server and the host
bool PointAtLanOption(X86Context& ctx, uint32_t page, int x, int y, bool down, bool click);  // the mouse there and on the page
bool LanList(uint32_t widget);               // the page's list
bool LanListBar(uint32_t widget);        // its own scrollbar, not to be seen: all rows are in view
bool LanPassed(uint32_t list, int row);  // a row of it that is not to be selected

}  // namespace game

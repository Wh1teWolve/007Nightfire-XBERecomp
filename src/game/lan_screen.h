#pragma once
#include <cstdint>

#include "xdk/hle.h"

// the page for playing with other PCs, opened from the multiplayer screen where the local players join: to host a match
// on the local network or online, or join one found there or by its code
namespace game {

constexpr uint32_t kLanPage = 0x40000072;  // past the game's own, the achievements' and the cheats'

void UpdateLanScreen(X86Context& ctx, uint32_t record);  // each frame, the menus that take input
void PickLanGame(X86Context& ctx, uint32_t page, uint32_t widget);  // a widget pressed on a page
bool LanJoining();  // an online match is being opened or joined: the page waits for the server and the host
bool PointAtLanOption(X86Context& ctx, uint32_t page, int x, int y, bool click);  // the mouse on the multiplayer screen

}  // namespace game

#pragma once
#include <cstdint>

#include "xdk/hle.h"

// the LAN Game page, opened from the multiplayer screen where the local players join: to host a match on the local
// network, or join one found there
namespace game {

constexpr uint32_t kLanPage = 0x40000072;  // past the game's own, the achievements' and the cheats'

void UpdateLanScreen(X86Context& ctx, uint32_t record);  // each frame, the menus that take input
void PickLanGame(X86Context& ctx, uint32_t page, uint32_t widget);  // a widget pressed on a page
bool PointAtLanOption(X86Context& ctx, uint32_t page, int x, int y, bool click);  // the mouse on the multiplayer screen

}  // namespace game

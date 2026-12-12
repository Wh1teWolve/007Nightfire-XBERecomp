#pragma once
#include <cstdint>

#include "xdk/hle.h"

// the achievements' own page, in the style of the menus', from the main menu or the pause menu
namespace game {

void OpenAchievementsScreen(X86Context& ctx, uint32_t player);  // over the page the player's menus show
void UpdateAchievementsScreen(X86Context& ctx, uint32_t page);  // each frame, the page that takes input

}  // namespace game

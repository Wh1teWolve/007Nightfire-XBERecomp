#pragma once
#include <cstdint>

#include "xdk/hle.h"

// the achievements' own page, in the style of the menus', from the main menu or the pause menu
namespace game {

void LoadAchievementImages(X86Context& ctx);  // ahead of need: it reads the menus' file
void OpenAchievementsScreen(X86Context& ctx, uint32_t player);  // over the page the player's menus show
void UpdateAchievementsScreen(X86Context& ctx, uint32_t page);  // each frame, the page that takes input
// the mouse at x, y of the page, its button down or just pressed: true while it is on the scrollbar or drags it
bool PointAtAchievementsBar(X86Context& ctx, uint32_t page, int x, int y, bool down, bool click);
bool AchievementsList(uint32_t widget);

}  // namespace game

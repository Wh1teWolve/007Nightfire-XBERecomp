#pragma once
#include <cstdint>

#include "game/menu_images.h"
#include "xdk/hle.h"

// the achievements' own page, in the style of the menus', from the main menu or the pause menu
namespace game {

void LoadAchievementImages(X86Context& ctx);  // ahead of need: it reads the menus' file
// an achievement's icon as the page, the grid and the unlock notice show it, round in the items' ring; none while the
// menus' pictures for it are not loaded
const KeyPicture* AchievementImage(uint32_t hash, bool dark = false);
void KeepAchievementPictures(X86Context& ctx);  // in a file for Driving.xbe's notice, which has no menus' file to read
void OpenAchievementsScreen(X86Context& ctx, uint32_t player);  // over the page the player's menus show
void UpdateAchievementsScreen(X86Context& ctx, uint32_t page);  // each frame, the page that takes input
// the mouse at x, y of the page, its button down or just pressed: its scrollbar, the grid's icons, the legend's grid or
// list view and back. True where it took it
bool PointAtAchievements(X86Context& ctx, uint32_t page, int x, int y, bool down, bool click);
bool AchievementsList(uint32_t widget);
// back on the page shown again from the Dossier, which loaded a codename on the way: to the main menu it came from.
// True where it went
bool AchievementsBackToMenu(X86Context& ctx, uint32_t record);

}  // namespace game

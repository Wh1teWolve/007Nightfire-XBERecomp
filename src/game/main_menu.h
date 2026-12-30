#pragma once
#include <cstdint>

// the main menu, from menu_mouse.cpp
namespace game {

bool QuestionAsked();  // exit_menu.cpp: QUIT's question is up, or the cheats' warning
void RestMenuCursor(uint32_t record, uint32_t widget);  // menu_mouse.cpp: the page focuses the widget at its next update
bool PauseMenuUp();  // menu_mouse.cpp: a player's menus show the pause page

}  // namespace game

#pragma once
#include <string_view>

// The missions' own messages, drawn over the game in the menus' letters (src/game/mission_notice.cpp,
// src/driving/mission_notice.cpp): a new objective's box at the top, opened by a line and deciphered, a prompt's,
// smaller and quicker, and the band across the screen that a mission ends with. The game decides when they come and go.
namespace mission_notice {

// game thread; the game's own texts, Latin-1
void Objective(std::string_view header, std::string_view text);  // each has its turn; text may be empty
void ObjectiveGoes();
void Prompt(std::string_view text);  // each frame while it is to stay
void End(bool complete, std::string_view words, std::string_view why = {});  // each frame while it is to stay; why it failed
void Raise(bool raised);                          // the band goes up, over a menu
void Clear();                                     // all of it, at once
void Cover(bool covered);                         // out of sight, and its time stands still

// how far down its boxes reach, of the display's height, 0 for none: what else is up there goes below them
float Reaches();

// in the host's interface frame
void Draw();

}  // namespace mission_notice

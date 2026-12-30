#pragma once
#include <string_view>

struct X86Context;

// What the game tells in passing, drawn over it in the menus' letters: what was picked up, a line each, the
// line of a match's mode higher up, and the subtitles (src/game/captions.cpp, src/driving/captions.cpp). The game decides what shows and for how long.
namespace captions {

// game thread; the game's own text, Latin-1
void Pickup(std::string_view text, float seconds);
void Banner(std::string_view text, float seconds);  // it pops up, in the last one's place
void HideBanner();
void Subtitle(std::string_view text);  // each frame while it shows
void Cover(bool covered);              // a menu is up: they go from sight meanwhile

// the sizes the subtitles can have
constexpr unsigned kSubtitleSizes = 3;
float SubtitleSize();  // for a display 1080 high

// in the host's interface frame, under whatever else is drawn there
void Draw();

}  // namespace captions

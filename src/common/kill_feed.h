#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "common/weapon_wheel.h"

// Multiplayer's kill feed: who killed whom and with what, and what was done for the mode, a line each under the score
// of every view of this screen, gone after a few seconds. The game side (src/game/kill_feed.cpp) says what happened
// and where the views are, this side draws it over the frame.
namespace killfeed {

struct Line {
    std::string by;  // UTF-8; empty for a death of its own doing, which shows the victim only
    uint32_t by_colour = 0;
    wheel::Item weapon;  // nothing drawn without a name
    bool headshot = false;  // a red crosshair after the weapon
    std::string victim;
    uint32_t victim_colour = 0;
    std::string text;  // what was done for the mode, after by in place of the weapon and the victim
};
// a player's view of this screen, as parts of the display, and where its lines start
struct View {
    float left = 0, top = 0, right = 1, bottom = 1;
    float x = 0, y = 0;  // the corner of the lines nearest the score
    bool right_side = false;  // they stand on the right, against x
};

// game thread
void Add(Line line);
void SetViews(std::vector<View> views);  // each frame of a match; none hides the feed
void Clear();  // a match is made

void Draw();  // the host's interface frame (app::DrawUi)

}  // namespace killfeed

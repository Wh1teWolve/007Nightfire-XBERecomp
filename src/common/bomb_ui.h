#pragma once
#include <string>
#include <vector>

// What Bomb Defusal shows over the game (src/game/bomb_mode.cpp): before a round its number, one's side and the seconds
// left to choose, with the sites named on the map below; in it the line for the bomb, and how far planting or defusing is.
namespace bomb_ui {

struct Rect {
    float left = 0, top = 0, right = 0, bottom = 0;  // of the display, 0 to 1
};
struct Label {
    float x = 0, y = 0;  // from the view's middle, right and up, 1 being its top edge
    std::string text;
    bool site = false;
    bool seen = false;
};
struct View {  // a player's
    Rect rect;
    bool choosing = false, shop = false, attacks = false, pad = false, carries = false;  // shop: open over it; the last: the bomb, shown by the score
    std::string title, role, note, news, open_key, open_text;
    // news: of the match, under the line while the shop is open
    float share = 0;  // of the time, still left
    int seconds = 0, wins = 0, losses = 0;
    std::vector<Label> labels;
    std::string key, prompt;  // the key first
    float part = -1;          // of a bar, none below 0
    std::string paid;         // credits just given
    char site = 0;            // the one stood at
};
struct Shown {
    std::vector<View> views;
};

// game thread, each frame it is to be seen
void Show(Shown shown);
void Hide();

void Draw();  // the host's interface frame (app::DrawUi)

}  // namespace bomb_ui

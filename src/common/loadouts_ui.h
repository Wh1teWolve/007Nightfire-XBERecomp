#pragma once
#include <string>
#include <vector>

#include "common/weapon_wheel.h"

// What the Weapons and Loadout page draws over its rows, and the loadouts a match offers: a line that says how to
// change the loadout for a few seconds after a player comes into the match, and the list to pick one from. The game side
// (src/game/loadouts.cpp, src/game/weapon_sets.cpp) says what there is, this side draws it over the frame.
namespace loadouts_ui {

// two weapons, the second without a name for none
struct Loadout {
    wheel::Item first, second;
};

// the page, in the menus' units (640 by 480) from the frame's top left
struct Page {
    float x = 0, y = 0;  // the page's top left
    // the headings over the two parts, a line to the right of each
    float map_heading = 0, loadouts_heading = 0;
    std::string map_title, loadouts_title;
    float left = 54, right = 567;  // of the parts
    // the set's weapons, a card each; the first is the one everyone starts with
    float cards_top = 0, cards_high = 40, card_wide = 82, card_gap = 4;
    std::vector<wheel::Item> cards;
    std::string start_text;
    bool start_locked = false;  // the first is a loadout's (Loadouts on): dimmer, a small lock, not chosen here
    int card_focus = -1;    // -1 while their row is not chosen
    bool card_open = false;  // its weapon changes with left and right
    int card_hovered = -1;   // by the mouse, which shows its arrows
    // the loadouts, a bar each, and a button for one more under them
    float bars_top = 0, bar_pitch = 20, bar_high = 17;
    std::vector<Loadout> loadouts;
    std::string loadout_text;  // "Loadout", before its number
    std::string none_text, from_set_text;
    bool first_from_set = false;  // the first is the set's
    int bar_focus = -1;
    bool add = false, add_focus = false;
    std::string add_text;
    bool dim = false;  // loadouts are off
    float bars_right = 400;  // the bars end here, the selected one's keys after it
    // the keys for what is selected, a key's name and what it does: beside the selected bar, or at the end of the
    // MAP WEAPONS heading for the set and its cards
    std::vector<std::pair<std::string, std::string>> bar_keys, map_keys;
    bool keys_pad = false;  // they are the controller's buttons
    // a mode with its own weapons: the page shows only this, in a box under a heading
    bool locked = false;
    std::string locked_heading, locked_title, locked_text;
    float locked_top = 130, locked_high = 64;
    // a loadout's own page: its two weapons, large
    bool editing = false;
    wheel::Item edit[2];
    int edit_focus = -1;
    float edit_top = 170, edit_high = 110;
};
void ShowPage(Page page);  // game thread, each frame the page is up
void HidePage();

// one player's view in a match, as parts of the display
struct View {
    float left = 0, top = 0, right = 1, bottom = 1;
    float x = 0, y = 0;     // the list's top left
    float prompt = 0;       // of the line's time left, 0 to 1; 0 none
    std::string key;        // the key or button that opens the list
    std::string change_text;
    bool open = false;
    int chosen = 0;
    std::string title;
    // the list's keys under it, as the menus' legends: a key's or button's name ("UP DOWN" the two arrow keys, "A",
    // "B", "D-PAD" the controller's), then what it does
    std::vector<std::pair<std::string, std::string>> keys;
    bool pad = false;  // the keys are the controller's buttons
    std::vector<Loadout> loadouts;
};
void ShowViews(std::vector<View> views);  // game thread, each frame of a match; none hides them
bool ListOpen();  // a list is drawn, over the kill feed's place

void Draw();  // the host's interface frame (app::DrawUi)

}  // namespace loadouts_ui

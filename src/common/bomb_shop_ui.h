#pragma once
#include <string>
#include <utility>
#include <vector>

#include "common/weapon_wheel.h"

// Bomb Defusal's shop: before a round each player here has a panel over their view with what their side may buy, in
// columns, and under it what they have. src/game/bomb_shop.cpp says what there is and what is chosen, this draws it.
namespace bomb_shop_ui {

// everything is in a panel's units: 1920 by 1080, as large as fits in the middle of the view
constexpr float kWide = 1920, kHigh = 1080;

struct Box {
    float x = 0, y = 0, wide = 0, high = 0;
    bool Has(float px, float py) const { return px >= x && px < x + wide && py >= y && py < y + high; }
};

struct Ware {
    wheel::Item item;
    int price = 0;  // 0 for the one that is free
    bool owned = false, can = false;
};
struct Column {
    std::string title;
    std::vector<Ware> wares;
};
constexpr size_t kLargeWares = 5;  // a column with more has a line for each
Box WareBox(size_t columns, size_t column, size_t count, size_t row);
Box EquippedBox(size_t count, size_t i);

struct View {
    float left = 0, top = 0, right = 1, bottom = 1;  // of the display
    std::string title, credits, seconds, owned_text, free_text, equipped_title, note;
    float share = 0;    // of the time, still left
    bool late = false;  // few seconds are left
    std::vector<Column> columns;
    size_t column = 0, row = 0;
    std::vector<wheel::Item> equipped;
    int swap = -1;                  // a third gun is chosen: the place there of the one it may replace, -1 for none
    std::vector<std::string> back;  // what each there brings then, empty for what is not to be replaced
    std::vector<std::pair<std::string, std::string>> keys;  // as overlay_keys::Legend has them
    bool pad = false;
};
// a point of the display, 0 to 1 across and down, as the boxes have it, in the view with these edges
void FromDisplay(const View& v, float x, float y, float& px, float& py);
void Show(std::vector<View> views);  // game thread, each frame; none hides them
bool Open();                         // one is drawn

void Draw();  // the host's interface frame (app::DrawUi)

}  // namespace bomb_shop_ui

#pragma once
#include <string>
#include <utility>
#include <vector>

struct ImDrawList;

// Keys and controller buttons drawn over the game with ImGui exactly as the menus' legends show them: the same
// pictures (d3d/key_art for keys, d3d/button_art for the controller's), put in the interface's atlas on first use.
// For the loadout list and its prompt, the spectate line and any other line of keys drawn over the game.
namespace overlay_keys {

// a key as input::FirstKey names it, "UP DOWN", "LEFT RIGHT" or "ARROWS"; with pad, a controller button as
// input::PadButtonOf names it ("A", "BACK", "D-PAD UP DOWN" ...). Drawn `high` tall, its middle at y, from x; the width
// it takes. Until its picture is in the atlas, a frame or two, it takes its width and draws nothing.
float Width(const std::string& key, bool pad, float high);
float Draw(ImDrawList* list, const std::string& key, bool pad, float x, float y, float high);

// a legend as the menus': each key and then what it does in the menus' body letters, `high` the keys' height and the
// letters in proportion; the width it takes
using Keys = std::vector<std::pair<std::string, std::string>>;
float LegendWidth(const Keys& keys, bool pad, float high);
float Legend(ImDrawList* list, const Keys& keys, bool pad, float x, float y, float high, unsigned colour = 0xFFFFFFFF);

}  // namespace overlay_keys

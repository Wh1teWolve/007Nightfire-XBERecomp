#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct ImDrawList;
struct ImFontAtlas;

// The weapon wheel: while its key is held the mouse points at a weapon on the outer ring or a gadget on the inner
// one, and letting go takes it. The game side (src/game/weapon_wheel.cpp) lists what the player carries and makes the
// switch; this side keeps the pointer and draws the wheel over the frame.
namespace wheel {

// the player's view of this screen, as parts of the display: less than all of it in split screen
struct View {
    float left = 0, top = 0, right = 1, bottom = 1;
};

struct Item {
    std::string name;
    std::string ammo;  // empty for none
    int record = 0;    // the weapon record to switch to
    bool gadget = false;
    bool silenced = false;  // its silencer is on
    bool scoped = false;    // the SG5 with the sight, which shares its name with the one without
    bool pair = false;      // one in each hand, which shares its name with the single one
    int pc_gun = -1;        // one of the PC version's: the P90, the silenced MP9 or the minigun; or of RetroWars's
    bool knife = false;     // the multiplayer knife (game/knife.h)
    bool random = false;    // no weapon but Randomize (game/random_weapons.h): a pair of dice
    bool usable = false;   // has the ammo to be taken out
    bool current = false;  // in hand
    int bomb = -1;         // no weapon but Bomb Defusal's: its bomb, kit or armour (common/bomb_icons.h)
    bool phone = false;    // the gadget with the objectives (src/game/phone_gadget.cpp)
};

// game thread, each frame of play: the key, what the player carries, whether the gadget ring is shown and the mouse's
// counts this frame. The pointer starts in the middle each time the wheel opens.
void Update(bool held, std::vector<Item> items, bool gadgets, float dx, float dy, const View& view = {});
bool IsOpen();
// game thread: the record picked when the key was let go, -1 for none
int TakePick();

// the Phoenix's two Glocks (the weapon record's first)
constexpr int kPairOfGlocks = 0x0D;

// the icons' places in ImGui's font atlas before it is built, and their pixels after (common/ui_atlas.cpp)
void ReserveIcons(ImFontAtlas* atlas);
void FillIcons(ImFontAtlas* atlas);

// a weapon's icon elsewhere in the interface (common/scoreboard.cpp), from its left edge and its middle
float IconWidth(float high);
void DrawItemIcon(ImDrawList* list, float x, float y, float high, const Item& item, uint32_t colour);

// the host's interface frame (app::DrawUi)
void Draw(const std::string& key);

std::string GunIcon(int pc_gun);  // the name of its picture (ui::AddPicture), for those that bring one

}  // namespace wheel

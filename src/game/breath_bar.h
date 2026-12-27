#pragma once
#include <cstdint>

struct X86Context;

// The long bar the game shows at the top of a view, from its picture SP_meter_bar: the air left under water, or the
// grip left while hanging by the hands (0xB3A10). It is always drawn in the goggles battery's look: fine cells between two brackets, cyan for air and
// green for grip, amber as a third is left and red at a sixth, going out from both ends towards the middle. With the
// goggles on it goes below their battery.
namespace game {

struct SharpSprite;

void BreathBarInMatches();                // each frame: the matches' HUD has the panel too, which the game gives the missions' only
void ShowBreathBar(uint32_t controller);  // before a player's panels: also while standing on the bottom
void MarkBreathBar(uint32_t player);  // each frame, for a player's view: its panel's items are drawn as ours
bool DrawBreathBar(X86Context& ctx, SharpSprite& sprite);
bool PlaceBreathHand(SharpSprite& sprite);  // the game's hand beside our bar; false, as the game draws it

}  // namespace game

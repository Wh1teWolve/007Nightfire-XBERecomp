#pragma once
#include <cstdint>

struct X86Context;

// The column of rounds over the ammo in missions, drawn at the screen's own pixels in place of the game's small picture,
// by game::Options::ammo_counter: rounds in a few clean tones, or flat shapes in one pale gold. Spent ones are shadows.
namespace game {

struct SharpSprite;

// on the 640x480 frame: its right side, its foot and the most height it may take
struct ColumnPlace {
    float right, foot, high;
};

void MarkAmmoRounds(uint32_t slot);  // after a frame of the single player's ammo panel
bool DrawAmmoRounds(X86Context& ctx, const SharpSprite& sprite);
int RoundsOf(uint8_t ammo);  // the shape for a weapon record's kind of ammo, -1 for none
// in a player's view; like: an item with the size of the texture last set
bool PaintAmmoRounds(X86Context& ctx, uint32_t like, uint32_t view, const ColumnPlace& place, int shape, int left, int clip,
                     bool flat);

}  // namespace game

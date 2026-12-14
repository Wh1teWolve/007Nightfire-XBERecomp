#pragma once
#include <cstdint>

struct X86Context;

// The upright bar over the ammo of what fires a beam (the Phoenix Samurai's heat, the gadgets' charge): a slimmer one in
// the game's own red or blue with a thin ruler beside it, by game::Options::ammo_counter.
namespace game {

struct SharpSprite;
struct ColumnPlace;

void MarkEnergyBar(uint32_t slot);  // after a frame of the single player's ammo panel
bool DrawEnergyBar(X86Context& ctx, const SharpSprite& sprite);
// in a player's view; like: an item with the size of the texture last set, level: of 1
bool PaintEnergyBar(X86Context& ctx, uint32_t like, uint32_t view, const ColumnPlace& place, float level, bool blue);

}  // namespace game

#pragma once
#include <cstdint>

struct X86Context;

namespace game {

// an object about to be drawn: the watch's or the stunner's beam starts from the hand as it is now (gadget_beam.cpp)
void PlaceGadgetBeam(X86Context& ctx, uint32_t object);


// the game has put them (fpsfixes/beams.cpp): the watch's, which ends at the place at that address, and the stunner's
void LaserPut(X86Context& ctx, uint32_t controller, uint32_t end);
void LightningPut(uint32_t controller);
// the laser sight of a gun of ours: where it ends, and how far from the eyes if that is at the crosshair, else 0
void SightPut(uint32_t controller, const float (&end)[3], float reach);
// round the draw of a view's list: a gun's laser is taken out of it, and drawn after the last one, which has the gun
void HoldSight(uint32_t view, uint32_t list);
void DrawHeldSight(X86Context& ctx, uint32_t view, uint32_t index);
// where that player's (0 to 3) laser watch burns now, if it does
bool LaserBurns(uint32_t index, float (&end)[3]);

}  // namespace game

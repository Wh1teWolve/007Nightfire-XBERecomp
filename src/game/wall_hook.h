#pragma once
#include <cstdint>
#include <vector>

struct X86Context;

namespace game {

// A grapple point in The Exchange's hall, asked for by players who would rather go over the fight there than through it:
// a brass ring on the dark strip of the wall over the end of the long beam, which crosses the hall from one balcony to
// the other. The game's own grapple points are plain steel; this one looks like the house's fittings. The grapple sets
// Bond down on the beam, a third of a metre wide, where the game's pull would let go of him below it.
constexpr uint32_t kWallHookLevel = 0x07000007;
constexpr char kWallHookAfter[] = "OBJECT_statue1";  // the level's model ours is loaded after

std::vector<uint8_t> WallHookModel();                 // its chunks, as a level's file has them (level_chunks.h)
std::vector<uint8_t> WallHookRecord(uint32_t level);  // the thing in the level's list, empty in the others

// The game leaves the grapple at home in this part, so he gets it once the party is over and his gun is out: before that a
// drawn weapon holds him still. Its shot comes with phone_hands.bin (tools/famas/make_hands.py), without which he does not
// get it.
void GiveGrapple(X86Context& ctx, uint32_t player);
bool NearWallHook(uint32_t player);  // once the party is over, where the grapple takes hold of it, as in the zones the levels mark for theirs
bool OnWallHook(uint32_t grapple);
// a frame of its pull, true where the grapple holds on to it and Bond is close: he goes up and over onto the beam
bool PullOntoBeam(uint32_t player, uint32_t grapple);

}  // namespace game

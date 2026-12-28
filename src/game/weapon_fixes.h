#pragma once
#include <cstdint>

struct X86Context;

namespace game {

// a level starts: the weapon records as the fork has them (the MP5K's first mode fires while held)
void TuneWeapons();

// a round is about to be made (0x211F0's arguments on the stack): a player's punch goes for the one in reach nearest
// the aim. The knife's strike at someone a few steps ahead waits (true: no round now) for the player's lunge there,
// and a computer player's reaches as far.
bool AimMelee(X86Context& ctx);
// a player has moved: a lunge carries it on, and ends in the strike
void KnifeLunged(X86Context& ctx, uint32_t object);
void KnifeBot(X86Context& ctx, uint32_t object);  // a computer player with the knife strikes
bool KnifeLunge(uint32_t object);  // lunging now
float KnifeStruckAt(uint32_t object);
void RestKnife(uint32_t object, float seconds);  // no strike or lunge for this long, as when it is taken out  // on game::KnifeClock, its last strike the knife let it make: -1 for none

// the players' actions made for this frame (floats, a block each): a frag grenade's throw is quicker, and waits with
// the arm back while fire is held
void PrimeFrags(float* actions, uint32_t block_bytes);

// a mesh is drawn: the matrix to draw it with, smaller for the frag grenade's world model
uint32_t FragMatrix(X86Context& ctx, uint32_t item, uint32_t matrix);
bool LyingFrag(uint32_t mesh);  // the one that lies in a mission, a mesh of the level's own
void ForgetFragMesh();  // the mesh table is emptied for a level
void ForgetKnifeFights();  // and the lunges and rests: their objects are gone with the level

}  // namespace game

#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// What sets single guns apart in the game's draws.
// How strong the reflective steel is on each: some look closest to the original with little of it or none.
// A player's own gun does not mirror itself: the scene it mirrors is the one before it.
// The AT-600 Scorpion has the AT-420 Sentinel's model: a yellow band tells it apart, in hand, in others' hands and on the
// ground. The Glock 18 Auto has a shape of its own (glock18.h).
// The AIMS-20's four red lights are flat pictures that stand half inside the slanted panel they light (health, armour,
// grenades and rounds; 0xBB7E9 puts them there and takes out those that are not lit): they are drawn a little nearer to
// the eye, at the same place on the screen.

// while an object draws (object, view; fov.cpp): a first-person model, a part it carries, a character or another
class GunLook {
public:
    GunLook(X86Context& ctx, uint32_t object, uint32_t view);
    ~GunLook();
    GunLook(const GunLook&) = delete;

private:
    bool ours_ = false;
    bool own_ = false;  // a player's own, in their view
};

// whether the object is this first-person model or a part carried with it, as the gun in the hand is
bool PartOf(uint32_t model, uint32_t object);

// the matrix to draw a mesh with (0xDDE50, xray.cpp): the one given but for such a light
uint32_t GunLightMatrix(uint32_t item, uint32_t matrix);

}  // namespace game

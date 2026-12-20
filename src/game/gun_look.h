#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// What sets single guns apart in the game's draws.
// How strong the reflective steel is on each: some look closest to the original with little of it or none.
// A player's own gun does not mirror itself: the scene it mirrors is the one before it.
// The AT-600 Scorpion has the AT-420 Sentinel's model: a yellow band tells it apart, in hand, in others' hands and on the
// ground. The Glock 17 has a shape of its own (glock.h).
// The AIMS-20's four red lights are flat pictures that stand half inside the slanted panel they light: they are drawn a
// little nearer to the eye, at the same place on the screen. The game has them for health, armour, grenades and rounds
// (0xBB7E9); here each is one of the last four grenades left in the gun.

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

// whether what is being drawn now is a player's own first-person model, the weapon in their view
bool DrawingOwnGun();

// the matrix to draw a mesh with (0xDDE50, xray.cpp): the one given but for such a light
uint32_t GunLightMatrix(uint32_t item, uint32_t matrix);

}  // namespace game

#pragma once
#include <cstdint>
#include <functional>
#include <vector>

#include "game/blood_pictures.h"
#include "xdk/hle.h"

namespace game {

// where a bullet went into a character, and out
struct Wound {
    float at[3];
    float normal[3];  // the surface's there (unit)
    float shot[3];    // the bullet's way
    bool through;     // exit is known
    float exit[3];
    bool body;        // dead on the ground: it bleeds from this side alone, the other being against the floor
};

// a wound's blood: a spray, loose drops, and splats on the floor and walls it reaches
void SprayBlood(X86Context& ctx, uint32_t room, const Wound& wound);

// once a frame, after the objects: the new splats find their places
void UpdateBlood(X86Context& ctx);

// draws the object if it is blood; from the draw of every object (0xDA750, fov.cpp)
bool DrawBloodParticle(X86Context& ctx, uint32_t object, uint32_t view);

// a dried splat, one of kSplats
const Picture& SplatPicture(int which);

// draw draws a mesh (0xDD4C0) once more: here as its stains alone, a texture for each of its groups or 0
void DrawStains(X86Context& ctx, const std::vector<uint32_t>& groups, const std::function<void()>& draw);

}  // namespace game

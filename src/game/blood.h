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

// a wound's blood: a spray, loose drops, and splats on the floor and walls it reaches; of is whose it is
void SprayBlood(X86Context& ctx, uint32_t room, const Wound& wound, uint32_t of);

// a knife's cut at at, on skin facing normal: blood sprays and is flung from along the cut, from its start to its end
// as the edge passes, the way sweep, the blade's, went; the drops fall and land as splats
void SlashBlood(X86Context& ctx, uint32_t room, const float at[3], const float normal[3], const float sweep[3], uint32_t of);
// a person's own knife strike, as they see it: a large, longer burst and thick drops on the skin where their view's
// middle meets it, a little before it towards their eye
void StrikeBlood(X86Context& ctx, uint32_t room, const float at[3], const float eye[3], const float sweep[3], uint32_t of);

// someone's splats: they go, or are another's from now on
void ClearBlood(uint32_t of);
void ClearAllBlood();  // every splat on the ground fades, as a new round starts
void MoveBlood(uint32_t from, uint32_t to);

// once a frame, after the objects: the new splats find their places
void UpdateBlood(X86Context& ctx);

// draws the object if it is blood; from the draw of every object (0xDA750, fov.cpp)
bool DrawBloodParticle(X86Context& ctx, uint32_t object, uint32_t view);

// the blood's pictures, begun on a thread as a level loads; till they are made no blood is drawn or splashed
void PrepareBlood();
bool BloodReady();
// a dried splat, one of kSplats; only once BloodReady
const Picture& SplatPicture(int which);
const Picture& StainPicture(int which);  // what soaks into a body

// some of a mesh's triangles with a texture of blood over them
struct StainDraw {
    uint32_t texture;
    uint32_t indices;  // a strip, its address
    uint32_t count;
};

// draw draws a mesh (0xDD4C0) once more: here as its stains alone, those of each of its groups
void DrawStains(X86Context& ctx, const std::vector<std::vector<StainDraw>>& groups, const std::function<void()>& draw);

}  // namespace game

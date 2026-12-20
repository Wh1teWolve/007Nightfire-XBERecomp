#pragma once
#include <cstdint>
#include <functional>

#include "game/blood.h"
#include "xdk/hle.h"

namespace game {

// someone who bleeds: an NPC, a bot, or in multiplayer a player
bool IsCharacter(uint32_t object);
bool IsDeadCharacter(uint32_t object);

// Where a bullet (shot object) that hit contact, a living character, really met its model: the game's contact is on a
// rougher shape.
Wound WoundOf(X86Context& ctx, uint32_t shot, uint32_t contact, uint32_t character);

// A bullet that hit contact passed through a body on the way: the wound it left and the body. The game itself
// gives bodies no contacts, so this is the way they take hits.
bool ShotThroughBody(X86Context& ctx, uint32_t shot, uint32_t contact, Wound& wound, uint32_t& body);

// the line of the bullet (shot object) that hit contact: from where it was fired, its way (unit) and how far it went
bool ShotLine(uint32_t shot, uint32_t contact, float from[3], float way[3], float& length);

// a triangle of a character's skin as it stands now, and where its corners are in its group's texture. All are wound
// the same way.
struct SkinTriangle {
    uint32_t mesh, group;
    uint32_t number;    // in the group
    uint16_t index[3];  // its corners among the mesh's vertices
    float at[3][3];
    float uv[3][2];
};

// the triangles about a point, some a little out of reach
void TrianglesNear(X86Context& ctx, uint32_t character, const float at[3], float reach,
                   const std::function<void(const SkinTriangle&)>& each);

}  // namespace game

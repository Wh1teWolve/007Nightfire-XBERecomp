#pragma once
#include <cstdint>
#include <vector>

#include "xdk/hle.h"

namespace game {

// The PC version's guns in the player's hands: xray\<name>.pcg holds one with the PC's hands and animations

// round a character's draw (0x16C20, fov.cpp): while its first-person model carries one of them, the gun draws in
// place of the console's hands and parts
void BeginHeldGun(X86Context& ctx, uint32_t object);
void EndHeldGun();

// a point of a figure (0x13070, fov.cpp): where the gun that stands in has its muzzle or sheds its shells
void PlaceGunPoint(uint32_t object, uint32_t point, uint32_t position, uint32_t matrix);

bool HidesPart(uint32_t object);  // a part of the console gun one of them stands in for

bool DrawHeldGun(X86Context& ctx, uint32_t item);  // a mesh about to draw (0xDDE50, xray.cpp); true if it must not

void FreePcGuns(X86Context& ctx);  // the level's tables are about to empty
void ForgetPcGunBuffers();         // the engine let every buffer go

// from xray.cpp: the slot in the engine's table of textures of a DXT1 picture, like the record of a loaded one
uint32_t MakePictureSlot(X86Context& ctx, uint32_t width, uint32_t height, const std::vector<uint8_t>& dxt,
                         uint32_t like);
void FreeMeshBuffers(X86Context& ctx, uint32_t vertex_buffer, uint32_t index_buffer);

}  // namespace game

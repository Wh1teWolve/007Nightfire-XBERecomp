#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

bool XrayFiltered(uint32_t view);  // x-ray vision is on in it, with X-RAY FILTER

// the character whose mesh draws, 0 after: from the draw of a character's mesh (0xE0960, stains.cpp)
void SetDrawnCharacter(uint32_t object);

// the alpha test's reference to set for the one asked (0xE5650, blood.cpp): a see-through body's hair would fail the
// game's
uint32_t AlphaReference(uint32_t asked);

// the console's own mesh, for its stains: over the PC's body where that is shown, nothing in x-ray where the clothes
// are gone
void DrawStainedMesh(X86Context& ctx, uint32_t mesh, uint32_t object, uint32_t matrix);

// the slot in the engine's table of textures of a picture in xray\<name>.xrp, like the loaded picture in another slot;
// 0 without the file or the room
uint32_t PictureFromFile(X86Context& ctx, const char* name, uint32_t like);

bool HasXrayFile(const char* name);  // there is an xray\<name>

}  // namespace game

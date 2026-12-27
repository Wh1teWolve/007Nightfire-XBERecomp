#pragma once
#include <cstdint>
#include <vector>

#include "d3d/d3d8.h"
#include "xdk/hle.h"

namespace game {

gpu::VisionKind VisionOf(uint32_t view);  // how the renderer shows it through the glasses, 0 as it is

// the character whose mesh draws, 0 after: from the draw of a character's mesh (0xE0960, stains.cpp)
void SetDrawnCharacter(uint32_t object);
bool DrawnAsPc(uint32_t object);  // he has a body of the PC version, by the setting
void ForgetDrawnAsPc(uint32_t object);  // as it is freed: another may get its address
uint32_t SetFirstPersonFighter(uint32_t object);  // returns the previous owner of the view model

// the alpha test's reference to set for the one asked (0xE5650, blood.cpp): a see-through body's hair would fail the
// game's
uint32_t AlphaReference(uint32_t asked);

// the console's own mesh, for its stains: over the PC's body where that is shown, nothing in x-ray where the clothes
// are gone
void DrawStainedMesh(X86Context& ctx, uint32_t mesh, uint32_t object, uint32_t matrix);

// the picture in xray\<name>.xrp as the file has it, DXT1 or A8R8G8B8 with its levels as the console keeps them
struct XrayPicture {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> dxt;  // empty when there is none
    bool plain = false;        // it is A8R8G8B8 as the console keeps it, not DXT1
};
XrayPicture ReadXrayPicture(const char* name);
// the slot in the engine's table of textures of a picture in xray\<name>.xrp, like the loaded picture in another slot;
// 0 without the file or the room
uint32_t PictureFromFile(X86Context& ctx, const char* name, uint32_t like);

bool HasXrayFile(const char* name);  // there is an xray\<name>
// the pixels of xray\<name>.xrp when it is A8R8G8B8 (an XRP2), rows from the top; empty when it is not there
std::vector<uint32_t> ReadXrayPixels(const char* name, uint32_t& width, uint32_t& height);

// each frame (debug.cpp): the bodies swapped in or back, by the glasses or Numpad 9
void XrayFrame();

}  // namespace game

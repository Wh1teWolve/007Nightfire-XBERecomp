#pragma once
#include <cstdint>
#include <functional>

// Pictures made for the screen's own pixels, drawn through the HUD's renderer in the place of one of its sheets.
namespace driving {

struct Picture {
    uint32_t reference = 0;  // what the renderer draws it by, 0 when it could not be made
    uint32_t texture = 0;
    uint32_t w = 0, h = 0;  // a power of two each
};

// the alpha at a texel's middle, of 1 each way
using AlphaAt = std::function<float(float, float)>;

// white, with the shape in its alpha; w and h are rounded up. It has no levels, so it is for drawing under two texels to a pixel
Picture MakePicture(float w, float h, const AlphaAt& alpha);

// one of colours, 0xAARRGGBB, as they are; its sides powers of two, else none
Picture MakeColourPicture(uint32_t w, uint32_t h, const uint32_t* argb);

// the picture's reference becomes like the game's to the sheet, but for the texture
void ReferLike(const Picture& picture, uint32_t sheet);

// how much of a pixel is within a shape whose edge passes its middle at distance 0 and is in by d pixels
float In(float d);

// pixels of the target the HUD draws on to a pixel of its 480 high frame
float ScreenScale();

constexpr uint32_t kRendererSheets = 0x10;  // the HUD's renderer: its sheets' texture references
constexpr uint32_t kReferenceTo = 0x40;     // a reference's, 0 without a texture

}  // namespace driving

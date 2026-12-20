#pragma once
#include <cstdint>
#include <functional>
#include <vector>

#include "game/blood_pictures.h"

namespace game {

// where the console keeps a texel of a w x h texture: the bits of x and y interleaved, x first, the longer side's
// last bits on top
uint32_t Swizzled(uint32_t x, uint32_t y, uint32_t w, uint32_t h);

struct Rect {
    uint32_t x0, y0, x1, y1;  // the last ones within
};

// a picture and room for its smaller levels
std::vector<Picture> Levels(Picture picture);

// A texture of the console's with its smaller levels; 0 when there is no memory for it. Any thread may make one.
uint32_t MakeGreyTexture(Picture picture);  // the picture's grey as it is, to be coloured when drawn
// The texture's texels stay out of quick saves, which then do not hold them (a scope at 1440p is 8 MB): only for a
// picture that is never drawn over once made, as loading leaves texels as they are. CopyTexture's and MakeDxt5Texture's
// are left out already. Gives back the texture.
uint32_t KeepOutOfSaves(uint32_t texture);
void FillGreyTexture(uint32_t texture, Picture picture);  // another picture of that size
uint32_t MakeColourTexture(uint32_t width, uint32_t height);  // A8R8G8B8 of one level, to be filled
// a copy of an A8R8G8B8 texture, each texel of its first level as change has it; 0 when it has another form
uint32_t CopyTexture(uint32_t texture, const std::function<uint32_t(uint32_t)>& change);
// blocks are its levels' one after another, as they come in the game's files
uint32_t MakeDxt5Texture(uint32_t width, uint32_t height, uint32_t levels, const void* blocks, uint32_t bytes);
uint32_t MakeBloodTexture(uint32_t width, uint32_t height);  // blood red times a picture's grey; clear at first

// draws what changed of a blood texture's picture, the first of levels, into it and the levels
void FillBloodTexture(uint32_t texture, std::vector<Picture>& levels, const Rect& changed);

}  // namespace game

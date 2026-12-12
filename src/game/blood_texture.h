#pragma once
#include <cstdint>
#include <vector>

#include "game/blood_pictures.h"

namespace game {

struct Rect {
    uint32_t x0, y0, x1, y1;  // the last ones within
};

// a picture and room for its smaller levels
std::vector<Picture> Levels(Picture picture);

// A texture of the console's with its smaller levels; 0 when there is no memory for it. Any thread may make one.
uint32_t MakeGreyTexture(Picture picture);  // the picture's grey as it is, to be coloured when drawn
uint32_t MakeBloodTexture(uint32_t width, uint32_t height);  // blood red times a picture's grey; clear at first

// draws what changed of a blood texture's picture, the first of levels, into it and the levels
void FillBloodTexture(uint32_t texture, std::vector<Picture>& levels, const Rect& changed);

}  // namespace game

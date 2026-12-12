#pragma once
#include <cstdint>

#include "game/blood_pictures.h"

namespace game {

// a texture of the console's made from a picture, with its smaller levels; 0 when there is no memory for it
uint32_t MakeGreyTexture(Picture picture);  // its grey as it is, to be coloured when drawn
uint32_t MakeBloodTexture(const Picture& picture);  // blood red times its grey

// draws the picture into a texture MakeBloodTexture made from one of the same size
void FillBloodTexture(uint32_t texture, const Picture& picture);

}  // namespace game

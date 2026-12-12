#pragma once
#include <cstdint>

#include "common/key_pictures.h"

namespace game {

// the record of a key's picture by its texture id, 0 if the id is none of ours
uint32_t KeyTexture(uint32_t id);

// an id a menu image can be given (message 0x24) for a picture of ours, put back in the game's tables if a level took
// it out; 0 when there is no room. The picture has to stay where it is.
uint32_t PictureId(const KeyPicture* picture);

}  // namespace game

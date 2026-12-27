#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "d3d/key_art.h"

// The pictures of keys and mouse buttons as textures of the game's, made as they are first asked for.
namespace game {

struct KeyPicture {
    uint32_t texture;  // a D3DTexture, 0 when there was no memory
    int width;         // of the picture, from the texture's top left
    int height;
    int texture_width;
    int texture_height;
    float Width(float tall) const { return tall * float(width) / float(height); }  // shown this tall
};

const KeyPicture& KeyPictureOf(const std::string& key);  // a name of key_art's

// a picture as its texture holds it, all but the memory of the game's: any thread may make one
struct ReadyPicture {
    uint32_t width = 0, height = 0;
    std::vector<uint32_t> texels;
};
ReadyPicture PreparePicture(int width, int height, std::vector<uint32_t> bgra);  // its sides powers of two
KeyPicture PlacePicture(const ReadyPicture& ready);
KeyPicture MakePicture(int width, int height, std::vector<uint32_t> bgra);  // of any picture, its sides powers of two

}  // namespace game

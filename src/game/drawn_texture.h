#pragma once
#include <cstdint>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "game/paint.h"

// A level's texture that shows a picture of ours: its headers point at larger pixels that stay for good, or at the game's
// own again. A level that goes takes the headers with it. Game thread, but for Texels.
namespace game {

constexpr uint32_t kTextureRecords = 0x2ABE80;  // the loaded textures'
constexpr uint32_t kTextureRecordCount = 0x800;

// a texture in the level, and the game's own words in the headers of its pictures
struct FoundTexture {
    static constexpr uint32_t kMost = 8;
    uint32_t record = 0;
    uint32_t count = 0;
    struct {
        uint32_t data, format;
    } own[kMost] = {};
};

struct OwnPixels {
    uint32_t data = 0, format = 0, bytes = 0;
};

bool TextureNamed(uint32_t record, const char* name);
std::string_view TextureName(uint32_t record);  // none for what is no texture
bool FindTexture(FoundTexture& found, const char* name);  // false when the level has none
bool StillThere(const FoundTexture& found, const char* name);
uint32_t TextureOf(const FoundTexture& found, uint32_t picture);  // a picture's D3D texture header

bool MakePixels(OwnPixels& pixels, uint32_t width, uint32_t height);  // once; false when there was no memory
void PutPixels(const OwnPixels& pixels, const FoundTexture& found, const std::vector<uint32_t>& texels);
void PointTexture(FoundTexture& found, const OwnPixels& pixels, bool ours);

std::vector<uint32_t> Texels(paint::Image image);  // every level of its sizes, as the console keeps them

std::unordered_set<uint32_t> TexturesNamed(const char* start);  // the D3D textures of the level whose names begin so

void SeeTexture(uint32_t number);             // each time the game draws with one, by its header's number
bool TextureSeen(const FoundTexture& found);  // drawn within the last frames
void CountTextureFrame();                     // once a frame

}  // namespace game

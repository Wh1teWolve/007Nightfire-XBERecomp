#pragma once
#include <cstdint>
#include <vector>

// The achievements' pictures as Driving.xbe's notice of one shows them: default.xbe reads them from the menus' own file and
// keeps them in shadercache, where the other image finds them.
namespace game {

struct NoticePicture {
    uint32_t image = 0;  // its hash
    uint32_t width = 0, height = 0;
    std::vector<uint32_t> bgra;
};

bool NoticePicturesKept(const std::vector<uint32_t>& images);  // all of them are in the file
void KeepNoticePictures(const std::vector<NoticePicture>& pictures);
NoticePicture ReadNoticePicture(uint32_t image);  // no width without it

}  // namespace game

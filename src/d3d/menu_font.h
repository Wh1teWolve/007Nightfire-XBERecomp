#pragma once
#include <cstdint>
#include <vector>

namespace gpu::sharp {

// draws the letters over picture, a font sheet scale times its size in B8G8R8A8; false when the sheet is none
// of the game's or there is no font file. texels: its own size, width across
bool DrawLetters(const std::vector<uint32_t>& texels, uint32_t width, uint32_t scale, std::vector<uint32_t>& picture);

// whether DrawLetters has letters for a sheet, and a number that changes with what it draws them from
bool KnownLetters(const std::vector<uint32_t>& texels);
uint64_t LettersVersion();

// whether they are of the sheet with the slanted letters of the menus' titles, and there is a file to draw those from
bool TitleLetters(const std::vector<uint32_t>& texels);

}  // namespace gpu::sharp

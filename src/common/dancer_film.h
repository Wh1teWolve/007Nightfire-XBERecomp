#pragma once
#include <cstdint>
#include <vector>

// The film of the dancer in the pause menus, on foot and driving, with smooth edges.
namespace game {

constexpr int kFilmSide = 128, kSmoothSide = 512;  // texels

// the picture in the film's texture, a linear A8R8G8B8 one; false when it has another form
bool ReadFilm(uint32_t texture, std::vector<uint32_t>& out);

enum class FilmShape {
    kLight,  // she is what is not black, and is added to the screen
    kAlpha,  // she is what has an alpha, and is blended by it
};

// the film's picture enlarged into an A8R8G8B8 texture of kSmoothSide each way
void DrawSmooth(const std::vector<uint32_t>& film, uint32_t texture, FilmShape in);

}  // namespace game

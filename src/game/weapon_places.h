#pragma once
#include <array>
#include <cstdint>
#include <vector>

// The spots for a set's weapons in each multiplayer map, in the level's order: which of them one can walk to, a bit each,
// and where a map with too few has more for a set of six. Made by tools/pc_maps/weapon_places.py.
namespace game {

struct LevelPlaces {
    uint32_t level;  // or the number of a converted map (pc_maps.h)
    uint32_t count, walk;
    std::vector<std::array<float, 3>> more;
};

inline const LevelPlaces* PlacesOf(uint32_t level, uint32_t pc_map) {
    static const LevelPlaces all[] = {
        {0x07000023, 16, 0xfffe, {}},
        {0x07000024, 23, 0x5fe9f7, {}},
        {0x07000025, 24, 0xffffff, {}},
        {0x07000026, 18, 0x5fff, {}},
        {0x07000027, 17, 0x1ffff, {}},
        {0x07000028, 17, 0x1fff3, {}},
        {0x07000029, 18, 0x3ffff, {}},
        {0x0700004B, 24, 0xff3fff, {}},
        {1, 20, 0xfffff, {}},  // casino
        {2, 28, 0x3661b19, {}},  // caviar
        {3, 28, 0x1fff81f, {}},  // romania
        {4, 28, 0xfffeffb, {}},  // power
        {5, 13, 0x698, {{13.56f, 0.30f, -0.91f}, {-10.64f, 1.52f, -55.51f}, {-0.24f, -0.10f, 7.09f}, {-7.24f, 0.10f, -23.91f}, {5.16f, 1.52f, -56.11f}, {-13.04f, 1.52f, -42.71f}, {9.96f, 1.52f, -43.91f}, {14.56f, 0.33f, -10.91f}, {-15.84f, 0.10f, -4.71f}}},  // japan
        {6, 14, 0x31ea, {{-56.90f, 0.91f, -7.57f}, {-8.30f, -1.10f, 22.83f}, {-24.30f, -2.05f, 1.03f}, {19.70f, -1.37f, -32.37f}, {12.90f, 0.10f, 24.43f}, {-2.90f, -2.81f, -32.77f}}},  // jungle
        {7, 28, 0x3fc7e33, {}},  // tower
        {8, 18, 0x37ddf, {}},  // office
        {9, 25, 0x1fff6af, {}},  // island
        {10, 19, 0x7ffe3, {}},  // maint
        {11, 16, 0x93c3, {{-9.38f, -0.25f, -0.69f}, {-3.98f, 0.10f, -26.29f}, {-39.18f, 0.10f, -38.29f}, {-39.18f, 0.10f, -76.09f}, {-22.38f, -0.71f, -18.29f}, {18.62f, 0.74f, -39.49f}}},  // austria
        {12, 26, 0x3dfffef, {}},  // knox
    };
    constexpr uint32_t kBorrowed = 0x07000026;  // the level a converted map takes the place of
    uint32_t wanted = level == kBorrowed && pc_map ? pc_map : level;
    for (const LevelPlaces& l : all)
        if (l.level == wanted) return &l;
    return nullptr;
}

}  // namespace game

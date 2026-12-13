#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "d3d/backend_common.h"
#include "d3d/surfaces.h"

// Gold guns as polished metal: their draws mirror the scene drawn so far (gold_hlsl.h) instead of showing a yellow
// texture. The setting REFLECTIVE GOLD GUNS.
namespace gpu::gold {

constexpr int kRoomStage = 3;  // the texture stage, unused by the guns, that holds the copy of the scene

// the shaders of a draw that Guns::Metal took
std::string VertexHlsl(std::string s);
std::string PixelHlsl(std::string s);

class Guns {
public:
    // whether the draw is a gun's gold
    bool Metal(const State& s, const Assembled& a, uint32_t surface, uint32_t count, uint64_t present);
    // the game's own shine, drawn again over what Metal took: grey, so it is left out
    bool OwnShine(const State& s, uint32_t count, uint64_t present) const;
    // whether the copy of the scene is of another frame or view, or much was drawn since
    bool NeedsRoom(const State& s, uint64_t present);

private:
    std::vector<uint64_t> drawn_;  // this frame's, by their meshes
    uint64_t drawn_present_ = 0;
    struct Room {
        uint64_t present = UINT64_MAX;
        uint64_t draws = 0;
        uint32_t target = 0;
        uint32_t x = 0;
        uint32_t y = 0;
    } room_;
};

}  // namespace gpu::gold

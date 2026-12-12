#pragma once
#include <cstdint>

#include "d3d/backend_common.h"

// What a level's textures are pictures of, for the surface pass (surface_hlsl.h): looked up once for each texture in a
// list of the game's own (surface_list.inc). Drawn into the scene's stencil beside the character mark.
namespace gpu::surfaces {

enum class Kind : uint8_t {
    None,
    Water,
    Ice,
    Polished,
    Snow,
    Ground,
    Stone,
    Metal,  // the last three bits of stencil hold
    Flake,  // the game draws one of these two while it snows or rains
    Ripple,
    Gold,  // of a gun: its shader mirrors the scene (gold_hlsl.h)
};

// a texture's, kept beside it and emptied with its new bytes
struct Found {
    bool known = false;
    Kind kind = Kind::None;
};

Kind Of(Found& found, const TextureDesc& d, const uint32_t* palette);

// what was drawn at stage 0: the surfaces since the last pass, and lately the snow and rain
class Seen {
public:
    void Saw(Kind kind, uint64_t present);
    // the pass's settings (surface_hlsl.h's more) with the flakes and the wetness brought down to how much it snows and
    // rains; whether it has anything to draw
    bool Work(float* more, uint64_t present);

private:
    float Share(int which, uint64_t present);
    uint32_t kinds_ = 0;  // a bit each
    uint64_t seen_[2] = {};
    uint64_t eased_[2] = {};
    float share_[2] = {};
};

}  // namespace gpu::surfaces

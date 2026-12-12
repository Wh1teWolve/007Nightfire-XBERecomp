#pragma once
#include <cstdint>

#include "d3d/backend_common.h"
#include "gpu/texturedumper.h"

// The 2D art (text, HUD) enlarged with sharp edges and drawn in the textures' place, as a texture
// pack's images are, and the button pictures as today's Xbox controller has them (button_art.cpp).
namespace gpu::sharp {

// a texture's copy, kept beside it
struct Copy {
    uint64_t changed = 0;  // the frame its bytes last changed in
    uint64_t key = 0;      // the name of its bytes, once asked for
    bool settled = false;  // it has its copy, or there is none
    bool drawn = false;    // the picture drawn in its place is the copy
};

// the main menu is up: its pictures stay the game's own, as portraits and photographs turn out badly enlarged
void InMenus(bool menus);

// the setting changes which textures are copied: every texture is looked up again
uint32_t Generation();

// stage reads 2D art, and tx's bytes have been still for some frames
bool Wanted(const State& s, const TextureDesc& d, const FormatInfo& fi, const Copy& copy, uint64_t frame);

uint64_t Key(const TextureDesc& d, const uint8_t* guest, const uint32_t* palette);
// as texturedumper::Take: the first ask copies the texture's bytes and starts the work off the calling thread
texturedumper::Lookup Take(uint64_t key, const TextureDesc& d, const uint8_t* guest, const uint32_t* palette,
                           texturedumper::Image& out);

}  // namespace gpu::sharp

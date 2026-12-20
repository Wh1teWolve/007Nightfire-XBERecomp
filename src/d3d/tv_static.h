#pragma once
#include <cstdint>
#include <string>

#include "d3d/backend_common.h"

// The levels' TV static: Atlantis's monitors, and the same snow in Paris, the Phoenix building and Phoenix Fire. The game
// turns through four still pictures of it a few times a second; here each screen draws snow of its own every field
// (tv_static_hlsl.h), with the tube's lines and hum bar, and now and then a tear, a roll, a flash or a card, on each at
// its own times. The draws go the way of the space sky's (sky.h, kTvStatic), which gives them the place in the model and
// the clock. The setting GADGET SCREENS AND TERMINALS.
namespace gpu::tv {

// game thread (game/screen_static.cpp): the D3D textures of the static's pictures as the level has them, none without
void Show(const uint32_t* textures, uint32_t count);
// whether a draw is of a screen with the static
bool Static(const State& s, const Assembled& a);

std::string PixelHlsl(std::string s);   // its pixel shader, from the plain one
std::string CoverHlsl(std::string s);   // with ScenePixelHlsl's output: TAA keeps little of last frame's snow

}  // namespace gpu::tv

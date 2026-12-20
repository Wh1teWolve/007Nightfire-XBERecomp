#pragma once

namespace game {

// The levels' textures of TV static, found by their names, handed to the renderer, which draws the screens with them
// as screens of their own (d3d/tv_static.h); the setting GADGET SCREENS AND TERMINALS. Game thread, once a frame.
void UpdateScreenStatic();

}  // namespace game

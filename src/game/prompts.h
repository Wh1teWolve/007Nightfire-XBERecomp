#pragma once
#include <cstdint>

#include "common/key_pictures.h"
#include "xdk/hle.h"

namespace game {

// the record of a key's picture by its texture id, 0 if the id is none of ours
uint32_t KeyTexture(uint32_t id);

// an id a menu image can be given (message 0x24) for a picture of ours, put back in the game's tables if a level took
// it out; 0 when there is no room. The picture has to stay where it is.
uint32_t PictureId(const KeyPicture* picture);

// the button of a menu legend's part at x (page pixels) in that text widget, as the legend is shown: its part goes from
// halfway through the gap before its button to halfway through the one after. 0 off the legend, or for a text that is
// none.
char LegendButtonAt(X86Context& ctx, uint32_t widget, int x);

}  // namespace game

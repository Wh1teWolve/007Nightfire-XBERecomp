#pragma once
#include <cstdint>

struct X86Context;

namespace driving {

// within an image's draw (0xD69A0, sniper_scope.cpp): draws the image if it is a key's picture, false if it is not
bool DrawKeyPicture(X86Context& ctx, uint8_t* base);

}  // namespace driving

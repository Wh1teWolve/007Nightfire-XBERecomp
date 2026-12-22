#pragma once
#include <cstdint>

#include "game/paint.h"

// The pictures on the screens of Bond's phone and of the Decryptor, one for each moment: gold lines on black, as the
// modern radar has them. No words, so they suit every language.
namespace game::gadget_art {

struct Moment {
    double time = 0;     // seconds, for what always moves
    float on = 10;       // seconds since it was taken out
    float use = -1;      // seconds since its use began, below 0 when it is not in use
    float done = -1;     // seconds since its use ended, below 0 before one has
    float lock = 0;      // 0 to 1: a point to grapple to is in view
    int hour = 0, minute = 0;
    char code[5] = {};  // the lock's it is at work on, '*' for a digit not found yet; empty for none
};

using paint::Image;

constexpr uint32_t kSide = 256;

Image Phone(const Moment& m);       // inside, over the keys: the grapple's finder
Image PhoneFront(const Moment& m);  // the small one, half as high: the clock
Image DecryptorFront(const Moment& m);  // the clock too, and at a lock its code
Image Decryptor(const Moment& m);   // the code it looks for
Image DecryptorLid(const Moment& m);  // lines of code as it starts, then that

}  // namespace game::gadget_art

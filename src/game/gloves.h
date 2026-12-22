#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// The matches have four pairs of bare first-person arms, by the character's sex and skin, for everyone: also for those
// whose figure wears long black gloves, Kiko among them. Theirs are drawn in black leather, made from the same picture.
// While one of these lives, the arms' mesh has the gloves' picture (round 0xDDE50, xray.cpp).
class Gloves {
public:
    Gloves(X86Context& ctx, uint32_t mesh);
    ~Gloves();
    Gloves(const Gloves&) = delete;
    Gloves& operator=(const Gloves&) = delete;

private:
    uint32_t at_ = 0, own_ = 0;  // the texture table's place, and the picture it had
};

}  // namespace game

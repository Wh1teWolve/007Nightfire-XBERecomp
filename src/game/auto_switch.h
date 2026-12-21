#pragma once
#include <cstdint>

namespace game {

// while it lives, the player is asked the mission's setting or the match's in place of the codename's
class AutoSwitchRule {
public:
    explicit AutoSwitchRule(uint32_t own);  // what the player has of their own
    ~AutoSwitchRule();
    AutoSwitchRule(const AutoSwitchRule&) = delete;
    AutoSwitchRule& operator=(const AutoSwitchRule&) = delete;

private:
    uint32_t at_ = 0;
    uint8_t was_ = 0;
};

// a player's first-person weapon was updated (0xBCAA0, reload_cancel.cpp): one who took something out since every gun
// ran dry is on the fists by choice if they go back to them
void RanDryFrame(uint32_t player);

}  // namespace game

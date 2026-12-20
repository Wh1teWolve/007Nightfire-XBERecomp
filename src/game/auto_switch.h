#pragma once
#include <cstdint>

namespace game {

// while it lives, the player is asked the mission's setting or the match's in place of the codename's; and a player
// whose weapons are all empty takes out the one they get, whatever the setting
class AutoSwitchRule {
public:
    AutoSwitchRule(uint32_t own, uint32_t weapon);  // what the player has of their own, and what they get
    ~AutoSwitchRule();
    AutoSwitchRule(const AutoSwitchRule&) = delete;
    AutoSwitchRule& operator=(const AutoSwitchRule&) = delete;

private:
    uint32_t own_ = 0, weapon_ = 0;
    uint32_t at_ = 0;
    uint8_t was_ = 0;
    bool empty_ = false;
};

}  // namespace game

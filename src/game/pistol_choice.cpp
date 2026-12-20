// Which pistol the medals' upgrades give. The game counts each player's pistol upgrades in a byte (0xB9E30) and picks
// by it: in a mission the PPK, the gold PPK, the P99 and the gold P99 (0x181B14), in a match the gold of either
// (0x181B84, 0x181B94). The byte is set here as a level starts, to fewer than were won where the options ask for it and
// to none in a match, so that all of a level goes by one choice. What was won stays in the rewards, which the codename keeps.
#include "game/pistol_choice.h"

#include <algorithm>

#include "common/options.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kRewardsWon = 0x25D6E8;  // 64 bits a player
constexpr uint32_t kRewardsSize = 8;
constexpr uint32_t kUpgrades = 0x279120;  // bytes, the pistol's first of a player's nine
constexpr uint32_t kUpgradesSize = 9;

uint32_t PistolsWon(uint32_t player) {
    uint32_t won = R32(kRewardsWon + player * kRewardsSize);
    uint32_t count = 0;
    for (uint32_t bit = 0; bit < game::kPistolUpgrades; bit++) count += won >> bit & 1;
    return count;
}

}  // namespace

uint32_t game::PistolUpgradesWon() { return PistolsWon(0); }

void game::ChoosePistols() {
    const Options& o = Opt();  // the mission pistol
    for (uint32_t player = 0; player < uint32_t(kPlayers); player++) {
        uint32_t count = PistolsWon(player);
        if (R32(kMultiplayer)) {
            count = 0;  // a match never has the gold ones
        } else if (o.mission_pistol) {
            count = std::min(count, o.mission_pistol - 1);
        }
        G<uint8_t>(kUpgrades + player * kUpgradesSize) = uint8_t(count);
    }
}

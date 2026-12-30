#pragma once
#include <array>
#include <cstdint>
#include <optional>

#include "common/lan.h"
#include "xdk/hle.h"

// The guns that lie about in Bomb Defusal: those of who died and those swapped for another, nothing else lies there.
// Only two can be carried: the shop (bomb_shop.cpp), which knows what everyone has, gives one to a player with less who
// walks over it, and swaps one for that in hand as a player with two presses the action key. They stay until the next round. In a network
// match every copy lays and takes away the same ones.
namespace game {

struct BombGun {
    uint16_t id = 0;
    uint8_t ware = 0;  // the shop's
    uint16_t rounds = 0, spare = 0;
    std::array<float, 3> at{};
    float turn = 0;
};

uint16_t LayBombGun(X86Context& ctx, const BombGun& gun);  // one of this copy's own, its number given here
// the one a character reaches from there, the nearest and rather one ahead, but not that one
std::optional<BombGun> BombGunNear(const float (&from)[3], float yaw, float reach, std::optional<uint16_t> not_it = {});
bool TakeBombGun(X86Context& ctx, uint16_t id, uint32_t slot);  // false when it is gone
void ClearBombGuns(X86Context& ctx);
void TakeBombGunEvent(X86Context& ctx, const lan::Event& event);

bool LayingBombGun();                // the game's own code does it now
bool IsBombGun(uint32_t object);     // a pickup of the game's that is one

}  // namespace game

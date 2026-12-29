#pragma once
#include <chrono>
#include <cstdint>
#include <string>

#include "common/weapon_wheel.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// What the loadouts (loadouts.cpp) and Bomb Defusal's shop (bomb_shop.cpp) give, take and show: a character's weapons and
// rounds, by the numbers of their records.
namespace game::arms {

using kernel::G;
using kernel::R32;

constexpr uint32_t kUnarmed = 0x01;
constexpr uint32_t kHandWeapon = 0xB8, kOwn = 0xBC, kType = 0xDB;  // of a character
constexpr uint32_t kInHand = 0x52, kWanted = 0x53;                 // of its weapon
constexpr uint8_t kComputer = 2, kPlayer = 3;
constexpr uint32_t kPlayer1Actions = 0x1FE6E4, kPlayerBlock = 0x158, kBlockPort = 0x142;  // the players' input (keyboard.cpp)

uint32_t Record(uint32_t weapon);
uint32_t BaseOf(uint32_t weapon);
uint32_t ObjectIn(uint32_t slot);

struct Pack {  // what a character carries
    uint32_t weapons;  // 12 bytes each: the rounds in it, a word, then whether it has it
    uint32_t rounds;   // a word for each kind
    bool Has(uint32_t weapon) const { return G<uint8_t>(weapons + BaseOf(weapon) * 12 + 2) != 0; }
    void Take(uint32_t weapon) const;
    void Fill(uint32_t weapon) const;
    void OneAlone(uint32_t weapon) const;  // of those thrown or laid
    int Rounds(uint32_t weapon) const;     // in it and to spare
    uint16_t& In(uint32_t weapon) const;
    uint16_t& Spare(uint32_t weapon) const;
    uint16_t Most(uint32_t weapon) const;  // to spare
};
Pack PackOf(uint32_t who, bool player);

bool Alive(X86Context& ctx, uint32_t who);
void Give(X86Context& ctx, uint32_t who, bool player, uint32_t weapon);
void Hold(X86Context& ctx, uint32_t who, bool player, uint32_t weapon);
// everyone has the knife in place of the fists, and what they came in with stays in hand
void AddKnife(X86Context& ctx, uint32_t who, bool player, uint32_t first);

wheel::Item ItemOf(X86Context& ctx, uint32_t weapon);  // as the lists show one
int PadOf(uint32_t p);  // the player's controller, as the menus' players list them, -1 for none

inline bool Edge(bool now, bool& was) {
    const bool before = was;  // on a key let go too, or it would only ever count once
    was = now;
    return now && !before;
}

}  // namespace game::arms

#pragma once
#include <bitset>
#include <cstdint>
#include <span>

#include "xdk/hle.h"

namespace game {

// The exploding arrows of the Delta Repeater, in multiplayer matches only. Where weapons are chosen, Delta Repeater (EXP)
// is the crossbow that comes with them. To the game that is a weapon of its own, made from the crossbow's record, with
// arrows of its own kind; to who plays there is one bow, called Delta Repeater, with a reserve of each kind it was found
// with, and the fire mode key changes its arrows with the bow's reload. An arrow sticks where it hits, to people too, and only then does its
// fuse start.

constexpr uint32_t kBow = 0x11;
// The Korsakov K5 of who earned its upgrade, which no match has: a match lends the record, and the missions have it back.
constexpr uint32_t kExpBow = 0x44;
constexpr uint8_t kExpArrows = 0x11;  // its kind of rounds, which no weapon of the game takes
constexpr uint16_t kExpBowSpare = 6;   // beside the three in it, as one starts with it or finds it

bool ExpBowInPlay();                              // this match has it
bool IsExpBow(uint32_t weapon);                   // by its record's number, while in play
uint32_t LikeBow(uint32_t weapon);                // the crossbow's number for it, any other's own
void LendExpBow(std::span<const uint32_t> weapons);  // with kExpBow among them it is in play
void TakeBackExpBow();
uint32_t ExpBowText(uint32_t id);  // its name where it is chosen and its mode, by our ids, 0 for any other
uint32_t ExpBowName();             // the name's id

// the bow a player with both does not have ready is not stepped to while this lasts, and is not in the wheel
class OneBow {
public:
    explicit OneBow(uint32_t controller);
    ~OneBow();
    OneBow(const OneBow&) = delete;
    OneBow& operator=(const OneBow&) = delete;

private:
    uint32_t steps_ = 0;
};
uint32_t PutAwayBow(uint32_t controller);  // that one's record, 0 for none

// While someone gets what lies there (0xA7710): with one weapon found at a time, the bow is one of them with both kinds
class BowFound {
public:
    BowFound(uint32_t pickup, uint32_t who);  // the pickup's own
    ~BowFound();
    BowFound(const BowFound&) = delete;
    BowFound& operator=(const BowFound&) = delete;

private:
    uint32_t who_ = 0, weapon_ = 0, rule_ = 0;
    bool person_ = false, both_ = false;
    std::bitset<0x54> had_;  // the weapons, before
};

void BowKeys(X86Context& ctx, uint32_t player);        // before the buttons for what is in hand (0xBA8F0)
bool BowOutOfArrows(uint32_t player);                  // one kind has run out: the other goes in instead of another weapon
bool DrawsExpArrows();                                 // the crossbow or arrow being drawn (gun_look.h) has them on it
void ShowArrows(X86Context& ctx, uint32_t player);     // after the first-person weapon's parts (0xBB300)
void ArrowStep(X86Context& ctx, uint32_t round);       // before a round's update (0x23670)
// The copy that shot says whom its arrow hit, and where: the one made from that shot here, which may have flown past them,
// sticks to them too, and hurts them as it goes off.
void ExpArrowHit(uint32_t victim, uint32_t shooter, const float (&place)[3]);

}  // namespace game

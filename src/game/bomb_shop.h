#pragma once
#include <cstdint>
#include <string>

#include "xdk/hle.h"

// Bomb Defusal's money and shop. Before each round everyone buys with the credits they have: any two guns of those their
// side is sold (a third asks which it replaces), armour, a grenade or a mine of each kind, and a kit that halves the defusing for the defenders. Who lives
// through a round keeps what they have, who dies loses it, and the gun in their hand falls for another to take. Credits come from rounds won and lost, kills and the bomb; at
// the start of each half all begin anew. Each copy of a network match keeps its own players' and computer players'.
namespace game {

void ReadyBombShop();  // a match's weapons are picked: what is sold gets its records
void BombShopRound(X86Context& ctx, int round);  // its sides are set, and everyone is about to be put back
uint32_t BombShopFirstWeapon(uint32_t slot);     // the record a player comes in with
// each frame, once the players' input is read: whatever they press while everyone chooses is the shop's alone
void BombShopFrame(X86Context& ctx, bool match);
bool BombShopOpen(uint32_t player);
std::string BombShopPaid(uint32_t player);  // the credits they were just given, with more than one player here
bool BombShopOffered(uint32_t player);  // it has opened by itself, a moment into the choosing
bool BombShopTakesMouse(int player);

void BombShopKilled(X86Context& ctx, uint32_t by, uint32_t who);  // whose gun falls there
void BombShopFell(X86Context& ctx, uint32_t who);               // its gun alone
bool DropBombGun(X86Context& ctx, uint32_t player);  // the gun in their hand, a step ahead of them; false for anything else there
void BombShopLoses(X86Context& ctx, uint32_t slot, uint8_t ware);  // a gun that a player of another copy took first
void BombShopPays(uint32_t slot, int credits);  // for planting or defusing it
// a round is over: whether the attackers have won it, by the bomb or by defusing it, and whether it had been planted
void BombShopOver(bool attackers, bool by_bomb, bool planted);
constexpr int kPlantPays = 200, kDefusePays = 200;

uint32_t BombWareRecord(uint8_t ware);       // of a gun in this match, 0 for none
std::string BombGunPrompt(uint32_t player);  // what the action key would do with the gun lying there, empty for none

bool HasDefuseKit(uint32_t slot);
constexpr float kBombArmour = 50;    // all of it
float BombArmour(uint32_t slot);     // what one has of it, bought or left from the round before

}  // namespace game

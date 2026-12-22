#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "common/lan.h"
#include "xdk/hle.h"

// The game's side of a match over the local network (common/lan.h): the other copies' players are this match's bots,
// moved from the network in place of their own thoughts.
namespace game {

void LanFrame(X86Context& ctx);  // each frame, once the input is read
void ShowCodenameLater(X86Context& ctx);  // a codename page's own codename, picked the frame after its list is filled

// The codename loaded on the main menu, empty for none. The multiplayer pages name a match's people Player 1 to 4 or by
// a profile of their own (Default); the first is given the codename instead, each frame, offline as well as over LAN.
std::string Codename();
void NameFirstPlayer(X86Context& ctx);
bool LanMatchOn();               // set up or played
bool LanPuppet(uint32_t object);   // a character another copy plays
bool LanPerson(int slot);          // a person at another copy, in the match or its results
uint32_t LanOthers();  // on the results of a match over the network: how many it had besides our own, else 0
bool LanGone(int slot);            // the copy that played this place in the match has left
float LanCrouch(uint32_t object);  // metres its body is lowered by

// a round to be made by a shooter: false when it is another copy's to make. Then one that was made, for the others.
bool LanMayShoot(uint32_t shooter);
struct LanRound {
    uint32_t shooter, record, origin, direction, sound;  // 0x211F0's
};
void LanShot(const LanRound& round);

// a round, or 0 for a blast, about to hurt a character: false when that is settled on another copy
bool LanMayHurt(uint32_t character, uint32_t round);

// one of the modes' things is brought home, Espionage's blueprint: false on a guest, where the host's decides it
bool LanMayScore(uint32_t thing);

// the lobby's
lan::Rules LanRules();                       // the match as it is chosen here, but for Random's weapons
bool TakeLanRules(const lan::Rules& rules);  // false without the host's map
void SetUpLanMatch(const lan::Match& match);  // before its level loads, which brings the characters
void ShowLanBots(const std::vector<lan::Player>& players);
void SetLanTeam(uint8_t local, uint8_t team);  // one of this copy's players or the host's bots, team as lan::Player's  // the host's, where a guest's pages read them

}  // namespace game

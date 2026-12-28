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
bool LanPlaying();  // a match over the network is on, with its characters there
bool LanWho(uint32_t object, uint8_t& peer, uint8_t& local);  // whose player it is in it
bool LanPuppet(uint32_t object);   // a character another copy plays
uint32_t LanPlayer(uint8_t peer, uint8_t local);  // the object of a copy's player in the match, 0 for none
void KillComputer(X86Context& ctx, uint32_t object);  // a computer player of this copy, by nobody
uint16_t LanKeyOf(uint32_t character);  // the player it is of, lan::kNoOne for none
uint32_t LanCharacter(uint16_t key);    // theirs here, 0 for none
bool LanPerson(int slot);          // a person at another copy, in the match or its results
uint32_t LanOthers();  // on the results of a match over the network: how many it had besides our own, else 0
bool LanHostBack();                // a guest's match is behind the host, who is in the lobby or in the next one
bool LanWithoutHost();             // a guest's match that ends as the host is gone
bool LanGone(int slot);            // the copy that played this place in the match has left
// a person of another copy as they go: their legs turned to where they go, their upper body up or down
bool LanPoses(uint32_t object);
bool LanBackwards(uint32_t object);  // its walk is played the other way round
float LanLean(uint32_t object);      // how far up its player looks as it goes, radians
void LanPose(uint32_t object, uint32_t instance, uint32_t parents);
float LanCrouch(uint32_t object);  // metres its body is lowered by

// a round to be made by a shooter: false when it is another copy's to make. Then one that was made, for the others.
bool LanMayShoot(uint32_t shooter);
struct LanRound {
    uint32_t shooter, record, origin, direction, sound;  // 0x211F0's
};
void LanShot(const LanRound& round);

// a round, or 0 for a blast, about to hurt a character: false when that is settled on another copy
bool LanMayHurt(uint32_t character, uint32_t round);

// While the pause menu is open in a match over the network, which goes on behind it, its player's controls are the
// menu's alone: held back from the game's objects for as long as one of these lives.
class LanMenuHold {
public:
    LanMenuHold();
    ~LanMenuHold();
    LanMenuHold(const LanMenuHold&) = delete;
    LanMenuHold& operator=(const LanMenuHold&) = delete;
};
bool LanMenuHolds(int player);

// the match's seed over the network, that all copies have, for what each would draw by itself; 0 otherwise
uint32_t LanSeed();
bool LanHoldsEnd();  // a guest's match that would end now, by its own count, is to wait for the host's

// one of the modes' things is brought home, Espionage's blueprint: false on a guest, where the host's decides it
bool LanMayScore(uint32_t thing);

// the lobby's
lan::Rules LanRules();                       // the match as it is chosen here, but for Random's weapons
bool TakeLanRules(const lan::Rules& rules);  // false without the host's map
void SetUpLanMatch(const lan::Match& match);  // before its level loads, which brings the characters
void ShowLanBots(const std::vector<lan::Player>& players);
void SetLanTeam(uint8_t local, uint8_t team);  // one of this copy's players or the host's bots, team as lan::Player's  // the host's, where a guest's pages read them

}  // namespace game

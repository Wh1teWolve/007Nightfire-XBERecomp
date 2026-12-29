#pragma once
#include <array>
#include <cstdint>
#include <string>

#include "common/match_slots.h"
#include "game/bomb_mode.h"
#include "game/xray.h"
#include "xdk/hle.h"

namespace game {

// Three more multiplayer modes, played in rounds, beside Gun Game (gun_game.cpp has the mode list they are in).
//
// Infection: a few players start on the knife team (Phoenix's side), the others (MI6's) with a SPAS-12 and a P99 and
// only a few loads for them. A survivor who dies joins the knife team. The round is the knife team's once nobody is left
// to infect, the survivors' when its time is up, and each survivor then scores 3. Two rounds: in the second the first
// knife team comes from those who were survivors at the start of the first. Nothing lies about but armour.
//
// One in the Chamber: everyone has the Golden Gun with one round and the knife; each kill, the knife's too, gives the
// killer one more round. Whoever dies waits for the next round; the last one standing scores 3 more. Five rounds.
//
// Bomb Defusal: two sides, one plants a bomb and the other keeps it from that; bomb_mode.h has its rules. Its rounds, 12
// unless the host chooses by the points a match goes to and one more when the sides are even, are each begun with 15
// seconds to buy weapons, and the dead wait for the next one.
//
// To the game they are Team Arena and Arena: their rules here hold the game's own score and time limits back, and its
// time is each round's. In LAN and online matches the host's copy keeps the rounds and tells the others (lan_match.cpp's
// ShareScores); each copy arms its own players and gives their kills' rounds.
enum class RoundMode : uint8_t { None, Infection, Chamber, Bomb };

bool Infection();        // chosen, and the match's mode is the one it goes by
bool OneInTheChamber();
bool BombDefusal();
bool RoundModeOn();      // any of them
void SetRoundMode(RoundMode mode);  // the mode list's choice
RoundMode RoundModeChosen();
// Infection: the team one was on as they were killed, a moment after they turned; -1 otherwise
int TeamAtDeath(uint32_t slot);
RoundMode ChosenRoundMode();
std::string RoundModeName();  // UTF-8, empty without one
uint32_t RoundModeBase(RoundMode mode);  // the game's mode it goes by

void ArmRoundMode();  // a match's weapons are picked (0xA8030, weapon_sets.cpp)
void RoundModeFrame(X86Context& ctx);
uint32_t RoundModeSpawnWeapon(uint32_t slot);  // the record to come into the match with, 0 for another rule's
bool RoundModeHoldsBack(uint32_t slot);        // one of those dead who wait for the next round
std::string RoundModeMark(uint32_t slot);      // what the scoreboard says beside a name, "" for nothing
std::string RoundModeTeamName(uint32_t team);  // "" for the game's
bool RoundModeWaits(X86Context& ctx, uint32_t slot);      // dead and out until the next round
bool RoundModeWatchable(X86Context& ctx, uint32_t slot, uint32_t by);  // standing in the round, for those who wait to watch

// the host's rounds, for the other copies of a LAN match: slots as this copy has them
struct RoundShare {
    uint8_t round = 0, phase = 0, why = 0;
    int8_t why_slot = -1;
    std::array<bool, match_slots::kAll> infected{}, out{};
    BombShare bomb;
};
RoundShare HostRoundShare();
void TakeRoundShare(const RoundShare& share);
constexpr uint8_t kMostRounds = 60, kMostPhase = 3, kMostWhy = 10;

// round the match's step (0xA2B80, match_end.cpp): at its end one winner by points, the teams aside
class RoundModeEnd {
public:
    RoundModeEnd();
    ~RoundModeEnd();
    RoundModeEnd(const RoundModeEnd&) = delete;
    RoundModeEnd& operator=(const RoundModeEnd&) = delete;

private:
    bool on_;
    uint32_t points_ = 0, sides_ = 0;
};

// the menus: our texts by id, 0 for another; the pictures by id
uint32_t RoundModeText(uint32_t id);
constexpr uint32_t kInfectionPicture = 0x3000E01, kChamberPicture = 0x3000E02, kBombPicture = 0x3000E04;  // after Gun Game's; Sharpshooter's is between them
constexpr const char* kInfectionPictureName = "infection";
constexpr const char* kChamberPictureName = "one_in_the_chamber";
constexpr const char* kBombPictureName = "bomb_defusal";
uint32_t RoundModeNameText(RoundMode mode);   // ids of the name and of what it is
uint32_t RoundModeAboutText(RoundMode mode);
bool RoundModePicture(const char* name, XrayPicture& picture);  // false for another name

}  // namespace game

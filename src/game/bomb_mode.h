#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "common/match_slots.h"
#include "xdk/hle.h"

// Bomb Defusal's own rules, for round_modes.cpp, which keeps its rounds: who attacks, where each side starts, the bomb,
// its two sites and who does what to it.
//
// The attackers have one bomb, carried by one of them, which can be dropped for another to take up and falls with who
// carries it. It is planted at a site by standing there with the action key held, and goes off 40 seconds later unless a
// defender holds the key beside it for 7. The round is the attackers' when it goes off or no defender is left before it is
// planted or after, the defenders' when it is defused, the time is up without it planted, or no attacker is left and it is
// not. Everybody plays both sides: they change after half of the rounds. Before each round everyone picks a loadout
// under a camera over the map: pistols, then submachine guns, then rifles, over and over, each half from the start, with
// two better ones for the side that won the round before. Which team attacks first is drawn for each match.
namespace game {

constexpr uint32_t kBombRounds = 15;  // unless the host chooses, and of 2 minutes
constexpr uint32_t kBombMinutes = 2;
constexpr float kBombChoosing = 10, kBombFuse = 40, kPlantFor = 3.2f, kDefuseFor = 7;  // seconds

enum class BombIs : uint8_t { Nowhere, Carried, Dropped, Planted, Exploded, Defused };

// what the host tells the other copies, slots as the copy has them
struct BombShare {
    BombIs is = BombIs::Nowhere;
    int8_t carrier = -1, actor = -1;
    uint8_t act = 0;      // BombAct of the actor
    uint8_t part = 0;     // how far, of 255
    uint8_t site = 0;
    uint8_t winner = 0;   // of the round before: 0 none, else the team and 1
    float left = 0;       // of the time to choose, or the bomb's
    float turn = 0;
    std::array<float, 3> at{};
};

enum class BombEnd : uint8_t { None, Exploded, Defused, AttackersOut, DefendersOut, TimeUp };

bool BombAttacks(uint32_t team);      // in this round
void ReadyBombMatch();                // a match's weapons are picked
void ForgetBombMatch();               // left, or over
void BombRound(X86Context& ctx, int round, int rounds, bool guest);  // before everyone is put back
void BombPlayed(X86Context& ctx);     // the time to choose is over
// each frame of a round: phase 0 to choose, 1 played, 2 over; left what the first has. What ends it, on the host alone
BombEnd BombFrame(X86Context& ctx, int phase, float left, const std::array<bool, match_slots::kAll>& out);
BombEnd BombTimeUp(X86Context& ctx);  // the clock has run out: the round's, or the bomb's once planted
void BombWon(uint32_t team);          // the round is this team's
bool BombPlanted();                   // and its time runs
int BombWins(uint32_t team);
BombShare HostBombShare();
void TakeBombShare(const BombShare& share);

// a guest's player asks for something, which only the host may do: 1 holds the key, 2 no longer, 3 drops the bomb
void TakeBombWish(uint32_t slot, uint8_t wish);

// the loadouts a player may pick in this round, by their place among all of the match's (loadouts.cpp)
struct BombLoadout {
    uint32_t first, second;  // Custom's numbers
};
std::vector<BombLoadout> BombLoadouts();
constexpr int kBombTier = 7, kBombBase = 5;  // each tier's, and how many of them are everyone's
struct BombOffer {
    int first = 0, count = kBombBase;
};
BombOffer BombOffered(uint32_t slot);
bool BombChoosing();

int BombStart(X86Context& ctx, uint32_t team, uint32_t object);  // the start (0x261D58) a player comes in at, -1 for the game's own
// computer players: whether one has something to do for its side, and so hunts nobody it does not see
bool BombBotBusy(uint32_t slot);
bool BombBotGuards(uint32_t slot);  // it stands where it keeps watch, and is not stuck
void BombRadar(X86Context& ctx, uint32_t seen_by);  // after 0x9DA80: the sites, and for the attackers their bomb
enum class BombMark : uint8_t { None, SiteA, SiteB, Bomb };
BombMark BombRadarMark(uint32_t entry);  // which of them an entry of the radar's list is

}  // namespace game

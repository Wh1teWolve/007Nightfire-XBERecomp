#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Achievements: the missions' and medals' are the set of 007 Nightfire Remastered
// (third_party/nightfire_remastered/LICENSE), the rest this fork's. Every mission is scored by default.xbe, the driving
// ones too, so it alone awards those; Driving.xbe shows the same list and awards what is won at the wheel
// (driving/bond_moves.cpp, driving/vehicle_hud.cpp). Unlocks are kept in achievements.toml beside the exe.
namespace game {

constexpr uint32_t kBombBadge = 0x0300FF01;  // among the images: the fork's own bomb in the menus' ring (game/menu_images.cpp)

struct Achievement {
    std::string title;
    std::string description;
    uint32_t points = 0;
    uint32_t image = 0;    // one of the menus' own, by its hash
    uint32_t mission = 0;  // the one to complete, its first level, 0 for the others
    uint32_t played_in = 0;  // the mission it is won in, if one: its first level
    bool unlocked = false;
    std::string when;   // the day it was unlocked
    std::string state;  // UNLOCKED, else how far it is or LOCKED
};

// one just unlocked, as long as it is to be shown
struct Unlock {
    std::string title;
    uint32_t points = 0;
    uint32_t image = 0;
    float age = 0;  // seconds it has been shown for, of
    float lasts = 0;
    bool fresh = false;  // not shown before
};

// what this fork keeps of a mission's runs, from its results (achievements.toml's [missions])
struct MissionRuns {
    uint32_t completed = 0;
    uint32_t deaths = 0;     // of player 1 while playing it, on foot
    uint32_t best_time = 0;  // hundredths of a second, 0 for none yet
    uint32_t accuracy = 0;   // the best, percent
    uint32_t kills = 0;      // the most opponents dispatched in a run
    uint32_t subdued = 0;
    uint32_t health = 0;     // the most left at the end, percent
    uint32_t crashes = 0;    // of the Aston Martin, driving.xbe's
    uint32_t tokens = 0;     // the most 007 Bonus tokens found in a run
    std::array<uint32_t, 4> headshots{};  // the most in a run, by the difficulty it was played at
    uint32_t Headshots() const { return *std::max_element(headshots.begin(), headshots.end()); }
};

struct AchievementTotals {
    int unlocked = 0;
    int count = 0;
    uint32_t points = 0;
    uint32_t all_points = 0;
};

void AchievementsFrame();  // default.xbe's game thread, once a frame
bool MissionResultsUp();   // a mission completed shows its results
// the feats each image watches for itself, by id: won, or one step on towards their goal; CountOnce takes each thing
// once
constexpr uint32_t kEveryWeapon = 22;  // how many weapons that achievement takes
void Achieve(std::string_view id);
void CountTowards(std::string_view id);
void CountOnce(std::string_view id, uint32_t thing);
void WatchForDeath(uint32_t player, float health);
void CountCrash(uint32_t level);  // the Aston Martin's, in the mission of that first level
std::string LastCodename();                // the codename last loaded, empty for none yet
void NoteCodename(const std::string& name);  // a saved codename, as it is loaded
MissionRuns MissionRunsOf(uint32_t level);
uint32_t MissionTokens(uint32_t level);  // the 007 Bonus tokens a mission has, by its first level; 0 for none
uint32_t RunHeadshots();                 // each image's: player 1's in the mission played last (game/mission_tally.cpp)  // by its first level  // player 1's, once a frame; no player between levels
std::vector<Achievement> Achievements();
AchievementTotals CountAchievements(const std::vector<Achievement>& list);
std::string AchievementsSummary(const std::vector<Achievement>& list);  // "3 of 19 unlocked, 45 of 480 points"
bool UnlockToShow(Unlock& unlock);  // the notice's, each frame it can be drawn; false when none is due

bool ScoresMissions();  // each image's: the scores are in this image's memory
bool HasAchievementsScreen();  // each image's: the list has a page of its own (game/achievements_screen.h)

}  // namespace game

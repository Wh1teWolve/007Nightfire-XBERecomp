#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Achievements: the missions' and medals' are the set of 007 Nightfire Remastered
// (third_party/nightfire_remastered/LICENSE), the rest this fork's. Every mission is scored by default.xbe, the driving
// ones too, so it alone awards those; Driving.xbe shows the same list and awards what is won at the wheel
// (driving/bond_moves.cpp, driving/vehicle_hud.cpp). Unlocks are kept in achievements.toml beside the exe.
namespace game {

struct Achievement {
    std::string title;
    std::string description;
    uint32_t points = 0;
    uint32_t image = 0;    // one of the menus' own, by its hash
    uint32_t mission = 0;  // the one to complete, its first level, 0 for the others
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
void WatchForDeath(uint32_t player, float health);  // player 1's, once a frame; no player between levels
std::vector<Achievement> Achievements();
AchievementTotals CountAchievements(const std::vector<Achievement>& list);
std::string AchievementsSummary(const std::vector<Achievement>& list);  // "3 of 19 unlocked, 45 of 480 points"
bool UnlockToShow(Unlock& unlock);  // the notice's, each frame it can be drawn; false when none is due

bool ScoresMissions();  // each image's: the scores are in this image's memory
bool HasAchievementsScreen();  // each image's: the list has a page of its own (game/achievements_screen.h)

}  // namespace game

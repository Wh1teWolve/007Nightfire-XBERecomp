#include "common/achievements.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <deque>
#include <fstream>
#include <mutex>

#include <toml++/toml.hpp>

#include "app/app.h"
#include "core/log.h"
#include "kernel/kernel.h"

namespace game {

namespace {

using kernel::R32;

// A mission completed: the Results page is up, the mission state says success. Loading a saved game restores the whole
// profile at once and never makes that state, so a finished save awards nothing by itself.
constexpr uint32_t kMenuPage = 0x25F388;  // player 1's
constexpr uint32_t kResultsPage = 0x40000036;
constexpr uint32_t kMissionState = 0x17E544;
constexpr uint32_t kSuccess = 6;
constexpr uint32_t kMissionDone = 0x25FE20;  // its first level; 0x1F65C8 keeps the furthest mission instead
constexpr uint32_t kDifficulty = 0x1F65A8;
constexpr uint32_t kMultiplayer = 0x260018;  // not 0 in a match
constexpr uint32_t k00Agent = 3;

// a mission's score record: the medals' targets, the best total and this run's
constexpr uint32_t kRecords = 0x17F198;
constexpr uint32_t kRecordSize = 0x3C;
constexpr uint32_t kGoldTarget = 0x0C;
constexpr uint32_t kPlatinumTarget = 0x10;
constexpr uint32_t kBest = 0x30;
constexpr uint32_t kThisRun = 0x34;
// its categories, Bond Moves first: how many there are, how many this run found
constexpr uint32_t kStats = 0x17E8F8;
constexpr uint32_t kStatsSize = 0xB8;
constexpr uint32_t kFound = 0x08;

struct Mission {
    const char* id;
    const char* name;
    uint32_t level;
    bool bond_moves;  // it has some to find
    uint32_t image;   // the mission menu's of it
};
constexpr int kMissionCount = 12;
constexpr std::array<Mission, kMissionCount> kMissions = {{
    {"paris_prelude", "Paris Prelude", 0x09000001, true, 0x03000085},
    {"the_exchange", "The Exchange", 0x07000005, true, 0x03000084},
    {"alpine_escape", "Alpine Escape", 0x09000005, true, 0x030000B0},
    {"enemies_vanquished", "Enemies Vanquished", 0x09000006, true, 0x030000B2},
    {"double_cross", "Double Cross", 0x07000001, true, 0x0300008C},
    {"night_shift", "Night Shift", 0x07000009, true, 0x0300008E},
    {"chain_reaction", "Chain Reaction", 0x0700000C, true, 0x0300008D},
    {"phoenix_fire", "Phoenix Fire", 0x07000011, true, 0x0300008F},
    {"deep_descent", "Deep Descent", 0x09000002, true, 0x030000AE},
    {"island_infiltration", "Island Infiltration", 0x09000003, true, 0x030000AF},
    {"countdown", "Countdown", 0x07000014, true, 0x03000151},
    {"equinox", "Equinox", 0x0700001B, false, 0x03000142},
}};
constexpr int kLastMission = kMissionCount - 1;
constexpr uint32_t kMissionPoints = 10;
constexpr uint32_t kLastMissionPoints = 25;

uint32_t Record(int mission) { return kRecords + kRecordSize * uint32_t(mission); }

bool Reaches(int mission, uint32_t score, uint32_t medal) {
    uint32_t target = R32(Record(mission) + medal);
    return target && R32(Record(mission) + score) >= target;
}

int BestMedals(uint32_t medal) {
    int count = 0;
    for (int i = 0; i < kMissionCount; i++) count += Reaches(i, kBest, medal);
    return count;
}

// what a mission just completed has to be, for each of the set past the missions themselves
bool Gold(int mission) { return Reaches(mission, kThisRun, kGoldTarget); }
bool Platinum(int mission) { return Reaches(mission, kThisRun, kPlatinumTarget); }
bool AllGold(int) { return BestMedals(kGoldTarget) == kMissionCount; }
bool AllPlatinum(int) { return BestMedals(kPlatinumTarget) == kMissionCount; }
bool As00Agent(int) { return R32(kDifficulty) == k00Agent; }
bool LastAs00Agent(int mission) { return mission == kLastMission && As00Agent(mission); }
bool AllBondMoves(int mission) {
    uint32_t stats = kStats + kStatsSize * uint32_t(mission);
    return kMissions[size_t(mission)].bond_moves && R32(stats) && R32(stats + kFound) >= R32(stats);
}

consteval uint32_t MissionsWithBondMoves() {
    return uint32_t(std::ranges::count_if(kMissions, [](const Mission& m) { return m.bond_moves; }));
}

struct Feat {
    const char* id;
    const char* title;
    const char* description;
    uint32_t points;
    bool (*met)(int mission);  // null for those won as the game is played (game/feats.cpp, driving/bond_moves.cpp)
    uint32_t image;
    uint32_t medal = 0;  // counted towards every mission's
    uint32_t goal = 0;   // how many of something it takes
};
constexpr Feat kFeats[] = {
    {"gold_standard", "Gold Standard", "Earn a gold medal on any mission.", 10, Gold, 0x0300013E},
    {"platinum_standard", "Platinum Standard", "Earn a platinum medal on any mission.", 25, Platinum, 0x0300013F},
    {"golden_service", "Golden Service", "Hold a gold medal on every mission.", 50, AllGold, 0x030000ED, kGoldTarget},
    {"platinum_service", "Platinum Service", "Hold a platinum medal on every mission.", 100, AllPlatinum, 0x0300019C,
     kPlatinumTarget},
    {"double_o", "Double-O Status", "Complete any mission on 00 Agent.", 10, As00Agent, 0x030000A7},
    {"licensed_to_thrill", "Licensed to Thrill", "Complete Equinox on 00 Agent.", 50, LastAs00Agent, 0x03000194},
    {"bond_moves", "Shaken, Not Stirred", "Find every Bond Move in a mission.", 10, AllBondMoves, 0x03000147},
    {"every_bond_move", "Nobody Does It Better", "Find every Bond Move in every mission.", 100, nullptr, 0x03000135, 0,
     MissionsWithBondMoves()},
    {"trojan_horse", "Special Delivery", "Ride through the castle gate in the back of the truck in The Exchange.", 10,
     nullptr, 0x03000193},
    {"lights_out", "Lights Out", "Cut the castle's searchlights at their circuit breakers in The Exchange.", 10, nullptr,
     0x030000C4},
    {"high_wire", "High Wire Act", "Cross the wire along the castle wall, hand over hand, in The Exchange.", 10, nullptr,
     0x030000E2},
    {"ducts", "The Quiet Way In", "Reach the security office through the air ducts in Night Shift.", 10, nullptr,
     0x030000A0},
    {"two_wheels", "On Two Wheels", "On two wheels, slip between the roadblock's cars in Paris Prelude.", 10,
     nullptr, 0x030000FB},
    {"gondola", "Out of Order", "Drop the gondola on the guards below it in Alpine Escape.", 10, nullptr, 0x030000B5},
    {"stairs", "Taking the Stairs", "Drive up the stairs and jump into the village square in Enemies Vanquished.", 10,
     nullptr, 0x03000103},
    {"bath_house", "You Only Live Twice", "Swim into the bath house by its underwater entrance in Double Cross.", 10,
     nullptr, 0x030000A2},
    {"crane", "Going Up", "Grapple up and drop onto the moving crane in Chain Reaction.", 10, nullptr, 0x030000B6},
    {"no_fly_zone", "No-Fly Zone", "Shoot down the helicopter outside the sky bridge in Phoenix Fire.", 10, nullptr,
     0x030000F5},
    {"air_tanks", "Under Pressure", "Destroy a mini-sub by blowing up the air tanks beside it in Deep Descent.", 10,
     nullptr, 0x030000EB},
    {"chasm", "Leap of Faith", "Find the secret route and jump the chasm in Island Infiltration.", 10, nullptr, 0x0300009C},
    {"green_boards", "Off the Grid", "Cut the green circuit board in all three security panels in Countdown.", 10, nullptr,
     0x030000B7},
    {"furious_q", "Q Will Be Furious", "Crash the Aston Martin 10 times.", 5, nullptr, 0x03000190, 0, 10},
    {"mind_the_gap", "Mind the Gap", "Fall to your death.", 5, nullptr, 0x030000A3},
    {"expect_you_to_die", "No, Mr. Bond, I Expect You to Die", "Die 25 times, in missions or matches.", 10, nullptr,
     0x030000A5, 0, 25},
    {"decryptor", "Cracking the Code", "Open 5 locks with the Decryptor.", 15, nullptr, 0x030000F4, 0, 5},
    {"q_worm", "The Worm Has Turned", "Infect a Phoenix computer with the Q-Worm.", 10, nullptr, 0x030000E4},
    {"overkill", "Overkill", "Take down a single enemy with a guided rocket launcher.", 5, nullptr, 0x03000191},
    {"every_weapon", "Right Tool for the Job", "Take down an enemy with each of the game's 22 weapons, in missions or matches.", 50, nullptr, 0x03000138, 0,
     kEveryWeapon},
    {"photo_evidence", "Photo Evidence", "Photograph Drake's bodyguard Kiko with the lighter's camera in The Exchange.", 10, nullptr,
     0x03000112},
    {"golden_gun", "The Man with the Golden Gun", "Take down an enemy with the Golden Gun.", 15, nullptr, 0x0300011A},
    {"view_to_a_kill", "A View to a Kill", "Take down an enemy more than 60 meters away.", 15, nullptr, 0x030000FE},
    {"live_and_let_die", "Live and Let Die", "Take down three enemies with one explosion.", 25, nullptr, 0x03000108},
    {"living_daylights", "The Living Daylights", "Take down 25 enemies with silenced weapons.", 15, nullptr, 0x030000F3,
     0, 25},
    {"jaws", "Nothing Up My Sleeve", "Take down 10 enemies with your bare hands.", 15, nullptr, 0x03000111, 0, 10},
    {"last_round", "Make It Count", "Take down an enemy with the last round in the magazine.", 10, nullptr, 0x030000F0},
    {"stunning", "Stunning Performance", "Use the stunner on an enemy.", 10, nullptr, 0x030000E6},
    {"for_your_eyes_only", "For Your Eyes Only", "Take down an enemy while looking through the x-ray glasses.", 15,
     nullptr, 0x030000E3},
    {"hats_off", "Hats Off", "Take down an opponent with Oddjob's hat.", 15, nullptr, 0x03000116},
    {"say_cheese", "Say Cheese", "Take a picture in photo mode.", 10, nullptr, 0x030000DF},
    {"world_is_not_enough", "The World Is Not Enough", "Play on 10 different multiplayer maps.", 25, nullptr,
     0x03000137, 0, 10},
    {"right_on_time", "Right on Time", "Defuse the bomb with 7 seconds left in Bomb Defusal.", 15, nullptr, kBombBadge},
    {"licence_to_kill", "Licence to Kill", "Take down 500 enemies.", 50, nullptr, 0x030000F2, 0, 500},
};
constexpr size_t kCount = kMissionCount + std::size(kFeats);

using Clock = std::chrono::steady_clock;
constexpr float kShownFor = 6;  // seconds

std::mutex g_lock;
bool g_loaded = false;
std::string g_codename;  // the last one played, for the Dossier opened from the main menu
std::array<std::string, kCount> g_when;  // empty while locked
std::array<uint32_t, kCount> g_progress{};  // towards a feat's goal
std::array<std::vector<uint32_t>, kCount> g_things;  // what counted, where each counts once
std::array<MissionRuns, kMissionCount> g_runs{};
std::deque<Unlock> g_shown;  // the notice's, the first on screen
Clock::time_point g_shown_since;

const char* IdOf(size_t i) { return i < kMissionCount ? kMissions[i].id : kFeats[i - kMissionCount].id; }
const char* TitleOf(size_t i) { return i < kMissionCount ? kMissions[i].name : kFeats[i - kMissionCount].title; }
uint32_t PointsOf(size_t i) {
    if (i == kLastMission) return kLastMissionPoints;
    return i < kMissionCount ? kMissionPoints : kFeats[i - kMissionCount].points;
}

uint32_t ImageOf(size_t i) { return i < kMissionCount ? kMissions[i].image : kFeats[i - kMissionCount].image; }

std::filesystem::path File() { return app::ExeDir() / "achievements.toml"; }

void Load() {
    if (g_loaded) return;
    g_loaded = true;
    std::error_code ec;
    if (!std::filesystem::exists(File(), ec)) return;
    try {
        toml::table t = toml::parse_file(File().string());
        g_codename = t["last_codename"].value_or(std::string());
        for (size_t i = 0; i < kCount; i++) g_when[i] = t["unlocked"][IdOf(i)].value_or(std::string());
        for (size_t i = 0; i < kCount; i++) {
            g_progress[i] = t["progress"][IdOf(i)].value_or(0u);
            const toml::array* things = t["counted"][IdOf(i)].as_array();
            if (!things) continue;
            for (const toml::node& thing : *things) g_things[i].push_back(thing.value_or(0u));
        }
        for (size_t i = 0; i < kMissionCount; i++) {
            auto m = t["missions"][kMissions[i].id];
            g_runs[i] = {m["completed"].value_or(0u), m["deaths"].value_or(0u), m["best_time"].value_or(0u),
                         m["accuracy"].value_or(0u), m["kills"].value_or(0u), m["subdued"].value_or(0u),
                         m["health"].value_or(0u), m["crashes"].value_or(0u)};
            g_runs[i].tokens = m["tokens"].value_or(0u);
            if (const toml::array* heads = m["headshots"].as_array())
                for (size_t d = 0; d < heads->size() && d < g_runs[i].headshots.size(); d++)
                    g_runs[i].headshots[d] = (*heads)[d].value_or(0u);
        }
    } catch (const std::exception& e) {
        LOGE("achievements: the file could not be read: %s", e.what());
        std::filesystem::copy_file(File(), app::ExeDir() / "achievements.toml.bad", std::filesystem::copy_options::overwrite_existing, ec);
    }
}

void Save() {
    toml::table unlocked, progress, counted;
    for (size_t i = 0; i < kCount; i++) {
        if (!g_when[i].empty()) unlocked.insert(IdOf(i), g_when[i]);
        if (g_progress[i]) progress.insert(IdOf(i), int64_t(g_progress[i]));
        if (g_things[i].empty()) continue;
        toml::array things;
        for (uint32_t thing : g_things[i]) things.push_back(int64_t(thing));
        counted.insert(IdOf(i), things);
    }
    toml::table missions;
    for (size_t i = 0; i < kMissionCount; i++) {
        const MissionRuns& r = g_runs[i];
        if (!r.completed && !r.deaths && !r.crashes) continue;
        toml::array heads;
        for (uint32_t h : r.headshots) heads.push_back(int64_t(h));
        missions.insert(kMissions[i].id, toml::table{{"completed", int64_t(r.completed)}, {"deaths", int64_t(r.deaths)},
                                                     {"best_time", int64_t(r.best_time)}, {"accuracy", int64_t(r.accuracy)},
                                                     {"kills", int64_t(r.kills)}, {"subdued", int64_t(r.subdued)},
                                                     {"health", int64_t(r.health)}, {"crashes", int64_t(r.crashes)},
                                                     {"tokens", int64_t(r.tokens)}, {"headshots", heads}});
    }
    toml::table all{{"unlocked", unlocked}, {"progress", progress}, {"counted", counted}, {"missions", missions}};
    if (!g_codename.empty()) all.insert("last_codename", g_codename);
    // beside it first: a crash or a full drive leaves the one there was
    const std::filesystem::path part = app::ExeDir() / "achievements.toml.part";
    std::ofstream out(part);
    out << all << "\n";
    out.close();
    std::error_code ec;
    if (out) std::filesystem::rename(part, File(), ec);
    if (!out || ec) LOGE("achievements: the file could not be written");
}

std::string Today() {
    std::time_t now = std::time(nullptr);
    char text[32];
    std::strftime(text, sizeof(text), "%Y-%m-%d", std::localtime(&now));
    return text;
}

// the run's results, as the Results page reads them from its categories: dispatched, subdued, accuracy, health left
// and time, each its value 8 past its start
constexpr uint32_t kKills = 0x1C, kSubdued = 0x30, kAccuracy = 0x6C, kHealthLeft = 0x80, kTime = 0x94;
constexpr uint32_t kTokens = 0xA8, kTokensNeeded = 0xA0;  // the 007 Bonus's found and needed

// each frame the page is up, as the scores may be written after it opens: the bests only grow
bool KeepRun(int mission, bool first) {
    MissionRuns& r = g_runs[size_t(mission)];
    uint32_t stats = kStats + kStatsSize * uint32_t(mission);
    bool changed = first;
    if (first) r.completed++;
    auto most = [&](uint32_t& kept, uint32_t value) {
        if (value <= kept) return;
        kept = value;
        changed = true;
    };
    most(r.kills, R32(stats + kKills));
    most(r.subdued, R32(stats + kSubdued));
    most(r.accuracy, std::min(R32(stats + kAccuracy), 100u));
    most(r.health, std::min(R32(stats + kHealthLeft), 100u));
    most(r.tokens, std::min(R32(stats + kTokens), R32(stats + kTokensNeeded)));
    most(r.headshots[std::min<size_t>(R32(kDifficulty), r.headshots.size() - 1)], RunHeadshots());
    uint32_t time = R32(stats + kTime);
    if (time && (!r.best_time || time < r.best_time)) {
        r.best_time = time;
        changed = true;
    }
    if (first)
        LOGR("achievements: run of %s: time %u, accuracy %u, dispatched %u, subdued %u, health %u, tokens %u of %u, headshots %u at difficulty %u",
             kMissions[size_t(mission)].id, time, R32(stats + kAccuracy), R32(stats + kKills), R32(stats + kSubdued),
             R32(stats + kHealthLeft), R32(stats + kTokens), R32(stats + kTokensNeeded), RunHeadshots(), R32(kDifficulty));
    return changed;
}

int MissionDone() {
    uint32_t level = R32(kMissionDone);
    for (int i = 0; i < kMissionCount; i++)
        if (kMissions[size_t(i)].level == level) return i;
    return -1;
}

void Award(size_t i) {
    g_when[i] = Today();
    g_shown.push_back({.title = TitleOf(i), .points = PointsOf(i), .image = ImageOf(i), .lasts = kShownFor, .fresh = true});
    LOGR("achievements: %s unlocked", IdOf(i));
}

// a locked feat's place in the lists, kCount for none
size_t LockedFeat(std::string_view id) {
    Load();
    for (size_t i = kMissionCount; i < kCount; i++) {
        if (id == IdOf(i)) return g_when[i].empty() ? i : kCount;
    }
    LOGE("achievements: there is no %.*s", int(id.size()), id.data());
    return kCount;
}

void Step(size_t i) {
    if (++g_progress[i] >= kFeats[i - kMissionCount].goal) Award(i);
    Save();
}

}  // namespace

bool MissionResultsUp() { return R32(kMenuPage) == kResultsPage && R32(kMissionState) == kSuccess; }

void Achieve(std::string_view id) {
    std::lock_guard<std::mutex> lock(g_lock);
    size_t i = LockedFeat(id);
    if (i == kCount) return;
    Award(i);
    Save();
}

void CountTowards(std::string_view id) {
    std::lock_guard<std::mutex> lock(g_lock);
    size_t i = LockedFeat(id);
    if (i != kCount) Step(i);
}

void CountOnce(std::string_view id, uint32_t thing) {
    std::lock_guard<std::mutex> lock(g_lock);
    size_t i = LockedFeat(id);
    if (i == kCount || std::ranges::find(g_things[i], thing) != g_things[i].end()) return;
    g_things[i].push_back(thing);
    Step(i);
}

void WatchForDeath(uint32_t player, float health) {
    static bool alive = false;
    if (player && alive && health <= 0) CountTowards("expect_you_to_die");
    // a mission's, not a match's: default.xbe keeps which mission it is
    if (player && alive && health <= 0 && ScoresMissions() && !R32(kMultiplayer)) {
        std::lock_guard<std::mutex> lock(g_lock);
        Load();
        int mission = MissionDone();
        if (mission >= 0) {
            g_runs[size_t(mission)].deaths++;
            Save();
        }
        LOGR("achievements: a death in %08X", R32(kMissionDone));
    }
    alive = player && health > 0;
}

void AchievementsFrame() {
    static bool logged = false;
    bool done = MissionResultsUp();
    if (!done) {
        logged = false;
        return;
    }
    bool first = !logged;
    if (!logged) LOGR("achievements: a mission done, %08X", R32(kMissionDone));
    logged = true;
    int mission = MissionDone();
    if (mission < 0) return;
    // each frame the page is up, as the scores may be written after it opens
    if (AllBondMoves(mission)) CountOnce("every_bond_move", kMissions[size_t(mission)].level);
    std::lock_guard<std::mutex> lock(g_lock);
    Load();
    bool awarded = KeepRun(mission, first);
    for (size_t i = 0; i < kCount; i++) {
        if (!g_when[i].empty()) continue;
        bool met = i < kMissionCount ? int(i) == mission : kFeats[i - kMissionCount].met && kFeats[i - kMissionCount].met(mission);
        if (!met) continue;
        Award(i);
        awarded = true;
    }
    if (awarded) Save();
}

void CountCrash(uint32_t level) {
    std::lock_guard<std::mutex> lock(g_lock);
    Load();
    for (size_t i = 0; i < kMissionCount; i++) {
        if (kMissions[i].level != level) continue;
        g_runs[i].crashes++;
        Save();
    }
}

// the feats won in one mission, by their id
constexpr std::pair<const char*, uint32_t> kPlayedIn[] = {
    {"licensed_to_thrill", 0x0700001B}, {"trojan_horse", 0x07000005}, {"lights_out", 0x07000005},
    {"high_wire", 0x07000005},          {"photo_evidence", 0x07000005}, {"ducts", 0x07000009},
    {"two_wheels", 0x09000001},         {"gondola", 0x09000005},       {"stairs", 0x09000006},
    {"bath_house", 0x07000001},         {"crane", 0x0700000C},         {"no_fly_zone", 0x07000011},
    {"air_tanks", 0x09000002},          {"chasm", 0x09000003},         {"green_boards", 0x07000014}};

std::string LastCodename() {
    std::lock_guard<std::mutex> lock(g_lock);
    Load();
    return g_codename;
}

void NoteCodename(const std::string& name) {
    std::lock_guard<std::mutex> lock(g_lock);
    Load();
    if (name.empty() || name == g_codename) return;
    g_codename = name;
    Save();
}

MissionRuns MissionRunsOf(uint32_t level) {
    std::lock_guard<std::mutex> lock(g_lock);
    Load();
    for (size_t i = 0; i < kMissionCount; i++)
        if (kMissions[i].level == level) return g_runs[i];
    return {};
}

uint32_t MissionTokens(uint32_t level) {
    for (size_t i = 0; i < kMissionCount; i++)
        if (kMissions[i].level == level) return R32(kStats + kStatsSize * uint32_t(i) + kTokensNeeded);
    return 0;
}

std::vector<Achievement> Achievements() {
    std::lock_guard<std::mutex> lock(g_lock);
    Load();
    std::vector<Achievement> list;
    for (size_t i = 0; i < kCount; i++) {
        Achievement a;
        bool mission = i < kMissionCount;
        a.title = TitleOf(i);
        a.description = mission ? "Complete " + a.title + "." : kFeats[i - kMissionCount].description;
        a.points = PointsOf(i);
        a.image = ImageOf(i);
        a.mission = mission ? kMissions[i].level : 0;
        a.played_in = a.mission;
        for (auto [id, level] : kPlayedIn)
            if (!mission && std::string_view(id) == IdOf(i)) a.played_in = level;
        a.when = g_when[i];
        a.unlocked = !a.when.empty();
        uint32_t medal = mission ? 0 : kFeats[i - kMissionCount].medal;
        uint32_t goal = mission ? 0 : kFeats[i - kMissionCount].goal;
        if (a.unlocked) a.state = "UNLOCKED";
        else if (medal && ScoresMissions()) a.state = std::to_string(BestMedals(medal)) + " / " + std::to_string(kMissionCount);
        else if (goal) a.state = std::to_string(g_progress[i]) + " / " + std::to_string(goal);
        else a.state = "LOCKED";
        list.push_back(std::move(a));
    }
    return list;
}

AchievementTotals CountAchievements(const std::vector<Achievement>& list) {
    AchievementTotals t;
    for (const Achievement& a : list) {
        t.count++;
        t.all_points += a.points;
        if (!a.unlocked) continue;
        t.unlocked++;
        t.points += a.points;
    }
    return t;
}

std::string AchievementsSummary(const std::vector<Achievement>& list) {
    AchievementTotals t = CountAchievements(list);
    return std::to_string(t.unlocked) + " of " + std::to_string(t.count) + " unlocked, " + std::to_string(t.points) +
           " of " + std::to_string(t.all_points) + " points";
}

bool UnlockToShow(Unlock& unlock) {
    std::lock_guard<std::mutex> lock(g_lock);
    auto shown_for = [] { return std::chrono::duration<float>(Clock::now() - g_shown_since).count(); };
    if (!g_shown.empty() && !g_shown.front().fresh && shown_for() > kShownFor) g_shown.pop_front();
    if (g_shown.empty()) return false;
    Unlock& first = g_shown.front();
    if (first.fresh) g_shown_since = Clock::now();
    first.age = shown_for();
    unlock = first;
    first.fresh = false;
    return true;
}

}  // namespace game

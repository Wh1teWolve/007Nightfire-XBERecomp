#pragma once
#include <cstdint>

// Where a multiplayer match keeps its players. The game has room for four people and six computer players, its arrays
// packed against what follows them; code_patches.cpp moves them here, right after the game's image, and lengthens each
// loop over them. In a LAN match every player of another PC has a computer player's place, so that a match of sixteen
// takes fifteen of those; the menus set up no more than eight.
namespace match_slots {

constexpr uint32_t kPeople = 4, kComputers = 15, kAll = kPeople + kComputers;
constexpr uint32_t kMenuComputers = 8;
constexpr uint32_t kMostInMatch = 16, kMostHumans = 8;  // of all the PCs together
constexpr uint32_t kSize = 0x30;  // of a record and of a score

constexpr uint32_t kMemory = 0x310000, kMemorySize = 0x10000;

constexpr uint32_t kGameRecords = 0x25FE38, kGameScores = 0x262738, kGameSlots = 10;
constexpr uint32_t kRecords = kMemory + 0x038;  // name, +0x20 team, +0x24 character, +0x28 radar, +0x2C handicap
constexpr uint32_t kScores = kMemory + 0x738;   // +0x04 kills, +0x08 deaths, +0x18 score, +0x1C object, +0x26 flags, +0x28 killer
constexpr uint32_t kTeams = kRecords + 0x20, kCharacters = kRecords + 0x24, kRadars = kRecords + 0x28, kHandicaps = kRecords + 0x2C;
constexpr uint32_t kObjects = kScores + 0x1C, kComputerObjects = kObjects + kPeople * kSize;
constexpr uint32_t kComputerCount = 0x260048;

constexpr uint32_t kAims = kMemory + 0xB00;     // for a computer player's choice of whom to fight: a float each,
constexpr uint32_t kAimsSeen = kMemory + 0xB60;  // and a byte
constexpr uint32_t kMates = kMemory + 0xC20;     // whom a computer player may follow, to choose one
constexpr uint32_t kRanks = kMemory + 0xB80;     // the results page's: score and slot

// when each computer player may go for each of the things that lie about again; the game's are in the thing's record, at
// +0x3C, room for six
constexpr uint32_t kThings = 0x260078, kThingSize = 0x58, kThingCount = 64, kGameWaits = 0x3C;
constexpr uint32_t kWaits = kMemory + 0x9200, kWaitsSize = kComputers * 4;

// what the radar shows (0x9DA80): an entry of 0x14 for each other player and objective; the game's has room for 22
constexpr uint32_t kGameRadarList = 0x263220, kGameRadarListEnd = 0x2633D8, kRadarEntry = 0x14, kRadarEntries = 64;
constexpr uint32_t kRadarList = kMemory + 0xA200;

constexpr uint32_t kGameBrainSize = 0x768;
constexpr uint32_t kBrains = kMemory + 0x1000;
constexpr uint32_t kSights = kGameBrainSize;  // in a brain, 16 bytes for each slot; the game's are at 0x88, room for ten
constexpr uint32_t kBrainSize = kSights + kAll * 0x10 + 8;

// the computer players as the menus set them up, and as they were chosen
constexpr uint32_t kGameSetup = 0x245282, kGameComputers = kGameSlots - kPeople;
constexpr uint32_t kSetup = kMemory + 0xC80, kSetupSize = 0x12, kSetupCharacter = 0x10;

static_assert(kRecords + kAll * kSize <= kScores && kScores + kAll * kSize <= kAims);
static_assert(kAims + kAll * 4 <= kAimsSeen && kAimsSeen + kAll <= kRanks && kRanks + kAll * 8 <= kMates);
static_assert(kMates + kAll * 4 <= kSetup && kSetup + kComputers * kSetupSize <= kBrains);
static_assert(kBrains + kComputers * kBrainSize <= kWaits && kWaits + kThingCount * kWaitsSize <= kRadarList);
static_assert(kRadarList + kRadarEntries * kRadarEntry <= kMemory + kMemorySize);

}  // namespace match_slots

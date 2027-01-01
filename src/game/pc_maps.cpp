// Levels of the PC version in place of an Xbox one. A level is one package: its sounds, models and animations, and as
// its last entry the map. tools/pc_maps/convert.py makes a map in the game's own format from a PC level, for the
// package of the Xbox level it borrows the rest from. The package's loader (0xE04A0) reads the file whole into one
// block of the game's heap, sized by the file's length (0xE2D50): the block is asked for larger here, and the map
// written over the package's own once it is read.
//
// The multiplayer menu offers the ones there after its own eight maps. Their level is the one they borrow from, and
// which map it gets is kept aside.
//
// maps\<name>.bin: "NFPM", version, the replaced map's id and size, then the map.
//
// The player's own maps come after those: levels of the PC version's kind put in custom_maps\, next to the exe, which
// tools/pc_maps/custom.py makes ready in custom_maps\converted\. It is started from here when one is not. They are for
// matches on this computer, and with other copies of the game while all of them have the same files.
//
// RetroWars's are in retrowars_maps\ (tools/retrowars). Matches with other copies may have them, as the PC version's.

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "app/app.h"
#include "common/lan.h"
#include "common/match_slots.h"
#include "common/options.h"
#include "common/resources.h"
#include "core/log.h"
#include "d3d/wall_light.h"
#include "game/barrel_guns.h"
#include "game/compactor_art.h"
#include "game/lan_match.h"
#include "game/mission_hands.h"
#include "game/open_doors.h"
#include "game/pc_content.h"
#include "game/pc_maps.h"
#include "game/dossier.h"
#include "game/drawn_texture.h"
#include "game/gun_game.h"
#include "game/pc_sight.h"
#include "game/pc_water.h"
#include "game/ravine.h"
#include "game/random_weapons.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

#include <windows.h>

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kPackage = 0x2ADF74;  // the package read last
constexpr uint32_t kEntries = 0x20;      // u32 size, u8 type, the id as text
constexpr uint32_t kEntrySize = 14;
constexpr uint8_t kMapEntry = 1;

struct Header {
    char magic[4];
    uint32_t version, replaced_id, replaced_size;
};

struct Map {
    std::string file, name, about;
};
const Map kMaps[] = {
    {"casino", "Casino", "Raise the stakes in the halls and galleries of a grand casino."},
    {"caviar", "Caviar Factory", "Fight between the tanks and catwalks of Zukovsky's caviar factory."},
    {"romania", "Romania", "Cross a snowbound village to reach the enemy's base."},
    {"power", "Power Station", "Keep clear of the machinery in this island power station."},
    {"japan", "Japanese Estate", "Paper walls give little cover in the gardens and halls of this estate."},
    {"jungle", "Jungle", "Hunt your enemies through the ruins on Drake's island."},
    {"tower", "Tower", "Two teams, one skyscraper."},
    {"office", "Offices", "Turn the offices of Phoenix International into a battlefield."},
    {"island", "Island Base", "Storm the concrete base on Drake's island."},
    {"maint", "Maintenance", "Tight corridors and deep shafts below the tower."},
    {"austria", "Austria", "Storm the towers and courtyards of a castle in the snow."},
    {"knox", "Fort Knox Grounds", "Take the whole fort, from the guard posts outside to the vault below."},
};
constexpr uint32_t kGameMaps = uint32_t(std::size(kMaps));
constexpr uint32_t kMapCount = 60;  // with RetroWars's and the player's own after those
constexpr char kCustom[] = "custom_maps\\converted\\";  // what the files of those begin with
constexpr char kRetroWars[] = "retrowars_maps\\";
// RetroWars's come next, there or not: their numbers are the same on every PC, so a new one goes to the end. The names
// are for the games of others with them; those here have them from the texts beside them.
const Map kFromRetroWars[] = {
    {"retrowars_maps\\rw_beringia", "Beringia", ""},
    {"retrowars_maps\\rw_bloc", "Bloc", ""},
    {"retrowars_maps\\rw_blochalloween", "Bloc Halloween", ""},
    {"retrowars_maps\\rw_bluestorm", "Blue Storm", ""},
    {"retrowars_maps\\rw_cadoro", "Cadoro", ""},
    {"retrowars_maps\\rw_coldcave", "Cold Cave", ""},
    {"retrowars_maps\\rw_harbor_elia", "Harbor Elia", ""},
    {"retrowars_maps\\rw_khali", "Khali", ""},
    {"retrowars_maps\\rw_khyber", "Khyber", ""},
    {"retrowars_maps\\rw_marien", "Marien", ""},
    {"retrowars_maps\\rw_ravello_2nd_st", "Ravello 2nd Street", ""},
    {"retrowars_maps\\rw_redclover", "Red Clover", ""},
    {"retrowars_maps\\rw_artifact", "Artifact", ""},
};
constexpr uint32_t kFixedMaps = kGameMaps + uint32_t(std::size(kFromRetroWars));
constexpr uint32_t kArtifact = game::kRetroOwnMapNumber;
static_assert(kArtifact == kFixedMaps);
constexpr uint32_t kBorrowed = 0x07000026;  // Phoenix Base: one room, so it asks for no portals

constexpr uint32_t kRows = 0x17C6A0;  // the map menu's: picture, name, description, level, unlocked, text while locked
constexpr uint32_t kRowSize = 24;
constexpr uint32_t kRowLevel = 12;
constexpr uint32_t kOwnRows = 8;
constexpr uint32_t kBorrowedRow = 3;
constexpr uint32_t kFirstText = 0x1000900;  // past the game's texts: a name and a description each
constexpr uint32_t kFirstPicture = 0x3000F00;  // past the game's pictures too
constexpr uint32_t kTextSize = 0x60;
// our table's rows: 0x7F680 also reads the rows beside the one shown, row 999 where there is none, which in the
// game's own table is harmless image memory; ours has room for it, left empty
constexpr uint32_t kTableRows = 1000;
static_assert(kOwnRows + kMapCount < 999, "row 999 is none");
constexpr uint32_t kGetRow = 0x40;  // a list's messages
constexpr uint32_t kSetRange = 0x27;
constexpr uint32_t kListMade = 0x51;  // the map page's
constexpr uint32_t kRowPicked = 0x4B;
constexpr uint32_t kShowRow = 0x49, kShowRowToo = 0x54;  // the band moved to a row, and once more

// a thing in the level
constexpr uint32_t kFirstThing = 0x1DF34C;
constexpr uint32_t kNextThing = 0x14;
constexpr uint32_t kPlace = 0x24, kPlaceNow = 0xA0;  // the second in its matrix
constexpr uint32_t kMiddle = 0x60;
constexpr uint32_t kOwn = 0xBC;     // what its kind keeps
constexpr uint32_t kRemoved = 0xCC;  // a bit, 0x10
constexpr uint32_t kDoorState = 0xD0;
constexpr uint32_t kThingKind = 0xDB;
constexpr uint16_t kShut = 2, kOpen = 4;
// a door's own
constexpr uint32_t kDoorFlags = 0x6C;
constexpr uint32_t kOpenFor = 0x6E;  // frames
// The converted maps' doors have one of these, the game's own have neither
constexpr uint16_t kOpensNear = 0x40;  // for whoever comes near
constexpr uint16_t kOpensNearBot = 0x80;  // for the computer's players, who never use a door; others open it by hand
constexpr float kNear = 1.5f, kNearHeight = 1.4f;  // metres
// What a button moves, and the button: doors too, moved from here. Each has the number of its group and how long it stays
// where the game's doors keep the sound of a locked one (tools/pc_maps/movers.py).
constexpr uint16_t kMoves = 0x100, kButton = 0x200, kTrigger = 0x400, kCrushes = 0x800, kLift = 0x1000, kSpins = 0x2000, kDrops = 0x4000;
constexpr uint16_t kOpening = 8, kShutting = 0x10;
constexpr uint32_t kDoorPhase = 0x4C;  // float, how far along its track
constexpr uint32_t kDoorWay = 0x54;    // float, 1 to the track's end, -1 back
constexpr uint32_t kDoorGroup = 0x60;
constexpr uint32_t kDoorLast = 0x6A;  // the last key's number
constexpr uint32_t kUntilPressed = 0xFF;
constexpr uint32_t kRadius = 0x6C;
constexpr uint32_t kRate = 0x17C0F4;  // frames a second
constexpr float kCrushed = 0.8f;  // of its way: from here it leaves no room
constexpr float kCrushReach = 0.45f;
constexpr uint32_t kModel = 0xB4, kModelLow = 0x1C, kModelHigh = 0x28;
constexpr uint8_t kPersonKind = 3;  // who plays here; 2 the computer's and the other copies'
constexpr uint8_t kDoorKind = 0x1C, kStill = 1;  // up to it: what just stands there
constexpr uint32_t kPlayer = 0x1F6654;
constexpr uint32_t kBots = match_slots::kComputerObjects, kBotSize = match_slots::kSize, kBotCount = match_slots::kComputerCount;

std::string g_name;
std::vector<uint8_t> g_file;
uint32_t g_extra = 0;  // bytes the package being read is to grow by

bool LocalMap(const std::string& name) { return name.starts_with(kCustom) || name.starts_with(kRetroWars); }

std::wstring Path(const std::string& name, const wchar_t* ending = L".bin") {
    std::wstring file = std::wstring(name.begin(), name.end()) + ending;
    if (LocalMap(name)) return (app::ExeDir() / file).wstring();
    return (game::Resource("maps") / file).wstring();
}

const Header& Head() { return *reinterpret_cast<const Header*>(g_file.data()); }
uint32_t MapSize() { return uint32_t(g_file.size() - sizeof(Header)); }

bool Read(const std::string& name) {
    std::ifstream in(Path(name), std::ios::binary);
    g_file.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    if (g_file.size() > sizeof(Header) && !std::memcmp(Head().magic, "NFPM", 4) && Head().version == 1) {
        game::ClearOfBarrels(std::span<uint8_t>(reinterpret_cast<uint8_t*>(g_file.data()) + sizeof(Header), MapSize()));
        return true;
    }
    LOGR("pc maps: maps\\%s.bin is missing or not a converted map", name.c_str());
    g_file.clear();
    return false;
}

// the package's own map makes way
bool Replace() {
    uint32_t package = R32(kPackage), count = package ? R32(package + 4) : 0;
    if (!count) return false;
    uint32_t at = kEntries + R32(package);  // its first word leaves out the 32 bytes before the entries
    for (uint32_t i = 0; i + 1 < count; i++) at += R32(package + kEntries + i * kEntrySize);
    uint32_t last = package + kEntries + (count - 1) * kEntrySize;
    if (G<uint8_t>(last + 4) != kMapEntry || R32(last) != Head().replaced_size) {
        LOGR("pc maps: %s is not made for this level", g_name.c_str());
        return false;
    }
    std::memcpy(&G<uint8_t>(package + at), g_file.data() + sizeof(Header), MapSize());
    W32(last, MapSize());
    LOGR("pc maps: %s, %u bytes for the level's own %u", g_name.c_str(), MapSize(), Head().replaced_size);
    return true;
}

bool IsThere(const std::wstring& file) { return GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES; }

// a map's name and line from the text beside it
void ReadTexts(Map& map) {
    std::ifstream in(Path(map.file, L".txt"));
    std::string name;
    if (!std::getline(in, name) || name.empty()) return;
    map.name = name;
    std::getline(in, map.about);
}

// the maps by number: ours and RetroWars's, then the player's own in the order they were found, which holds until the
// game ends
std::vector<Map>& Maps() {
    static std::vector<Map> maps = [] {
        std::vector<Map> all(std::begin(kMaps), std::end(kMaps));
        all.insert(all.end(), std::begin(kFromRetroWars), std::end(kFromRetroWars));
        return all;
    }();
    return maps;
}

// the folder the player's own maps are put in
std::filesystem::path CustomFolder() { return std::filesystem::path(Path(kCustom, L"")).parent_path().parent_path(); }

// the player's own that are ready and not known yet
void FindCustom() {
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(Path(kCustom, L""), error)) {
        if (entry.path().extension() != L".txt") continue;
        std::wstring wide = entry.path().stem().wstring();
        if (std::ranges::any_of(wide, [](wchar_t c) { return c > 0x7E; })) continue;
        std::string file = kCustom + std::string(wide.begin(), wide.end());
        if (!IsThere(Path(file))) continue;
        Map map{file, "", ""};
        ReadTexts(map);
        if (map.name.empty()) continue;
        if (auto known = std::ranges::find(Maps(), file, &Map::file); known != Maps().end()) *known = map;
        else if (Maps().size() < kMapCount) Maps().push_back(map);
    }
}

// what the player's own maps are to other copies, by their files; made on a thread of its own, as they are large
struct OwnMaps {
    std::mutex lock;
    std::map<std::string, uint32_t> told;
    std::atomic<bool> busy = false, read = false;
};
OwnMaps& Own() {
    static OwnMaps* own = new OwnMaps;  // never freed: the thread may outlast the game's end
    return *own;
}

uint32_t ToldOf(uint32_t number) {
    if (number <= kFixedMaps || number > Maps().size()) return 0;
    OwnMaps& own = Own();
    std::lock_guard lock(own.lock);
    auto it = own.told.find(Maps()[number - 1].file);
    return it != own.told.end() ? it->second : 0;
}

// the number here of a map that another copy tells of: 0 for one of its player's own that is not here
uint32_t NumberHere(uint32_t told) {
    if (!(told & lan::kOwnMap)) return told;
    for (uint32_t number = kFixedMaps + 1; number <= Maps().size(); number++)
        if (ToldOf(number) == told) return number;
    return 0;
}

// the level, and where Bomb Defusal has its places in it: what a match depends on
uint32_t NumberOfFiles(const std::string& name) {
    uint64_t sum = 0xCBF29CE484222325;  // FNV-1a
    auto add = [&](const std::wstring& path) {
        std::ifstream in(path, std::ios::binary);
        std::vector<char> part(1 << 20);
        uint64_t size = 0;
        while (in.read(part.data(), std::streamsize(part.size())), in.gcount() > 0) {
            size += uint64_t(in.gcount());
            for (std::streamsize i = 0; i < in.gcount(); i++) sum = (sum ^ uint8_t(part[size_t(i)])) * 0x100000001B3;
        }
        sum = (sum ^ size) * 0x100000001B3;
        return size > 0;
    };
    if (!add(Path(name))) return 0;
    add((CustomFolder() / name.substr(sizeof kCustom - 1)).wstring() + L".bomb");
    return uint32_t(sum ^ sum >> 32) | lan::kOwnMap;
}

std::vector<uint32_t> g_offered;

// the maps whose files are there and which the match may have; the player's own only while their level is
void FindOffered() {
    g_offered.clear();
    if (!lan::On()) FindCustom();
    for (uint32_t i = kGameMaps; i < kFixedMaps; i++) ReadTexts(Maps()[i]);
    for (uint32_t i = 0; i < Maps().size(); i++) {
        const std::string& file = Maps()[i].file;
        if (!IsThere(Path(file)) || !game::PcMapAllowed(i + 1)) continue;
        if (file.starts_with(kCustom) && !IsThere((CustomFolder() / file.substr(sizeof kCustom - 1)).wstring() + L".bsp")) continue;
        g_offered.push_back(i);
    }
}

const std::vector<uint32_t>& Offered() {
    static const bool once = (FindOffered(), true);
    (void)once;
    return g_offered;
}

uint32_t RowCount() { return kOwnRows + uint32_t(Offered().size()); }

void FillRows(uint32_t at) {
    std::memcpy(&G<uint8_t>(at), &G<uint8_t>(kRows), kOwnRows * kRowSize);
    for (uint32_t i = 0; i < Offered().size(); i++) {
        uint32_t row = at + (kOwnRows + i) * kRowSize, map = Offered()[i];
        std::memcpy(&G<uint8_t>(row), &G<uint8_t>(kRows + kBorrowedRow * kRowSize), kRowSize);
        W32(row, kFirstPicture + map);
        W32(row + 4, kFirstText + map * 2);
        W32(row + 8, kFirstText + map * 2 + 1);
        W32(row + kRowLevel, kBorrowed);
        W32(row + 16, 1);
    }
    uint32_t texts = at + kTableRows * kRowSize;
    for (uint32_t i = 0; i < Maps().size(); i++) {
        strncpy_s(&G<char>(texts + i * 2 * kTextSize), kTextSize, Maps()[i].name.c_str(), _TRUNCATE);
        strncpy_s(&G<char>(texts + (i * 2 + 1) * kTextSize), kTextSize, Maps()[i].about.c_str(), _TRUNCATE);
    }
}

// the game's rows and ours after them, then our texts
uint32_t Rows() {
    static uint32_t at = 0;
    if (at) return at;
    at = mem::AllocSystem(kTableRows * kRowSize + kMapCount * 2 * kTextSize);
    if (at) FillRows(at);
    return at;
}

bool IsBot(uint32_t thing) {
    for (uint32_t i = 0; i < R32(kBotCount) && i < match_slots::kComputers; i++)
        if (R32(kBots + i * kBotSize) == thing) return true;
    return false;
}

// Over the network the doors are the host's: a guest's open and shut as it tells (SharePcMapDoors), and by themselves only
// for the players there, until it is heard of again.
bool g_host_moves = false;  // on a guest that hears of its host's

// who stands at a door that opens for them, 0 for nobody
uint32_t AtDoor(uint32_t door, uint16_t flags, float near_by = kNear) {
    for (uint32_t t = R32(kFirstThing); t; t = R32(t + kNextThing)) {
        uint8_t kind = G<uint8_t>(t + kThingKind);
        if ((kind != kPersonKind && (kind != 2 || g_host_moves)) || (R32(t + kRemoved) & 0x10)) continue;
        float x = G<float>(t + kMiddle) - G<float>(door + kMiddle), y = G<float>(t + kMiddle + 4) - G<float>(door + kMiddle + 4),
              z = G<float>(t + kMiddle + 8) - G<float>(door + kMiddle + 8);
        if (x * x + z * z > near_by * near_by || y > kNearHeight || y < -kNearHeight) continue;
        if ((flags & kOpensNear) || IsBot(t)) return t;
    }
    return 0;
}

void UseDoor(X86Context& ctx, uint32_t door, uint32_t who) {
    const X86Context before = ctx;
    kernel::CallGuest(ctx, 0x2F1F0, {door, who, 0});
    ctx = before;
}

// the bits from 0x40 up are ours, and mean nothing in the game's own levels
uint16_t DoorFlags(uint32_t door) { return G<uint16_t>(R32(door + kOwn) + kDoorFlags) & (g_name.empty() ? 0x3F : 0xFFFF); }

template <class F>
void EachMover(uint32_t group, F&& f) {
    for (uint32_t t = R32(kFirstThing); t; t = R32(t + kNextThing))
        if (G<uint8_t>(t + kThingKind) == kDoorKind && (DoorFlags(t) & kMoves) && G<uint8_t>(R32(t + kOwn) + kDoorGroup) == group) f(t);
}

// Starts all of a group: from rest, or back if they stay until pressed again. A lift goes on to its next stop.
bool Press(X86Context& ctx, uint32_t group, uint32_t who) {
    bool busy = false;
    EachMover(group, [&](uint32_t t) {
        uint16_t state = G<uint16_t>(t + kDoorState);
        bool stays = G<uint8_t>(R32(t + kOwn) + kDoorGroup + 1) == kUntilPressed || (DoorFlags(t) & kLift);
        busy |= (state & (kOpening | kShutting)) || ((state & kOpen) && !stays);
    });
    if (busy) return false;
    std::vector<uint32_t> movers;
    EachMover(group, [&](uint32_t t) { movers.push_back(t); });
    for (uint32_t t : movers) {
        uint32_t own = R32(t + kOwn);
        bool on = (DoorFlags(t) & kLift) && G<uint16_t>(t + kDoorState) == kOpen && G<float>(own + kDoorPhase) < 1 && G<float>(own + kDoorWay) > 0;
        UseDoor(ctx, t, who);
        if (on) {  // the game would send it back
            G<float>(own + kDoorWay) = 1;
            G<uint16_t>(t + kDoorState) = kOpening;
        }
    }
    return true;
}

// the players no further from its box than that, sideways and upwards: it is not turned
std::vector<uint32_t> AtBox(uint32_t mover, float beside, float above) {
    std::vector<uint32_t> out;
    uint32_t model = R32(mover + kModel);
    for (uint32_t t = R32(kFirstThing); t; t = R32(t + kNextThing)) {
        uint8_t kind = G<uint8_t>(t + kThingKind);
        if ((kind != 2 && kind != 3) || (R32(t + kRemoved) & 0x10)) continue;
        bool at = true;
        for (uint32_t a = 0; a < 12; a += 4) {
            float p = G<float>(t + kMiddle + a) - G<float>(mover + kPlaceNow + a);
            at &= p > G<float>(model + kModelLow + a) - beside && p < G<float>(model + kModelHigh + a) + (a == 4 ? above : beside);
        }
        if (at) out.push_back(t);
    }
    return out;
}

// The game carries whoever stands on a thing along with it: not on a trapdoor. (where it was: x, z)
void StayBehind(uint32_t door, const float* was) {
    for (uint32_t t : AtBox(door, 0.2f, 1.0f))
        for (uint32_t a = 0; a < 2; a++) G<float>(t + kPlace + a * 8) -= G<float>(door + kPlaceNow + a * 8) - was[a];
}

void Crush(X86Context& ctx, uint32_t door) {
    constexpr uint32_t kHurt = 0xAC0A0, kNobody = 0xFFFFFFFF;  // (object, damage), its data in esi, by whom in edi, what by in ebx
    constexpr uint32_t kPastArmour = 5;  // and its killer forgotten: the map's doing
    for (uint32_t t : AtBox(door, kCrushReach, 0)) {
        if (game::LanPuppet(t)) continue;  // its own copy's crusher does it
        if (G<uint8_t>(t + kThingKind) != kPersonKind) {
            game::KillComputer(ctx, t);
            continue;
        }
        const X86Context before = ctx;
        ctx.esi = R32(t + kOwn);
        ctx.edi = kNobody;
        ctx.ebx = kPastArmour;
        kernel::CallGuest(ctx, kHurt, {t, std::bit_cast<uint32_t>(1000.0f)});
        ctx = before;
    }
}

// ---- over the network ----

constexpr uint32_t kDoorSpeed = 0x50;  // float, of its track in a 60th of a second
constexpr uint16_t kDoorMoves = kOpening | kShutting, kDoorStates = kShut | kOpen | kDoorMoves;
constexpr float kApart = 0.3f;  // seconds a door may be ahead of the host's or behind it
std::array<int64_t, lan::kMostDoors> g_own_use{};  // a guest's: until when a door is as it was used here, for the host's to follow

template <class F>
void EachDoor(F&& f) {
    uint32_t i = 0;
    for (uint32_t t = R32(kFirstThing); t && i < lan::kMostDoors; t = R32(t + kNextThing))
        if (G<uint8_t>(t + kThingKind) == kDoorKind) f(i++, t);
}

// a player of this copy has used a door here, or what a button moves: for the host to do the same
void TellUse(uint32_t door, uint32_t who) {
    if (!g_host_moves) return;
    uint32_t used = lan::kMostDoors;
    const bool moves = DoorFlags(door) & kMoves;
    const uint32_t group = G<uint8_t>(R32(door + kOwn) + kDoorGroup);
    const int64_t until = lan::Clock() + 400 + 2 * std::clamp(lan::Trip(lan::Me()), 0, 500);
    EachDoor([&](uint32_t i, uint32_t d) {
        if (d == door) used = i;
        if (d == door || (moves && (DoorFlags(d) & kMoves) && G<uint8_t>(R32(d + kOwn) + kDoorGroup) == group)) g_own_use[i] = until;
    });
    uint8_t local = 0;
    while (local < match_slots::kPeople && game::LanPlayer(lan::Me(), local) != who) local++;
    if (used < lan::kMostDoors && local < match_slots::kPeople)
        lan::UseDoor(local, uint8_t(used), G<uint16_t>(door + kDoorState) & (kOpening | kOpen));
}

void TakeUse(X86Context& ctx, const lan::DoorUse& use) {
    const uint32_t who = game::LanPlayer(use.peer, use.local);
    EachDoor([&](uint32_t i, uint32_t door) {
        if (i != use.index || !who) return;
        const uint16_t flags = DoorFlags(door), state = G<uint16_t>(door + kDoorState);
        // already so here, by itself or by someone else's hand; a lift's button only says to go on
        if (!(flags & kLift) && use.opens == ((state & (kOpening | kOpen)) != 0)) return;
        const X86Context before = ctx;
        if (!(flags & kMoves)) kernel::CallGuest(ctx, 0x2F1F0, {door, who, !(flags & kOpensNear)});
        else if (flags & (kButton | kTrigger)) Press(ctx, G<uint8_t>(R32(door + kOwn) + kDoorGroup), who);
        ctx = before;
    });
}

// Sub Pen's doors and lifts go by plates in the floor, each copy's by who it sees there. A copy whose own people or
// computer players stand on one tells the others, over and over while they do: a puppet may just miss it.
constexpr size_t kPlateChannels = 256;
std::array<int64_t, kPlateChannels> g_plate_told{}, g_plate_until{};  // lan::Clock: told last, stood on elsewhere until

// another session's clock is another
void FreshPlates() {
    static uint32_t session = 0;
    const uint32_t now = lan::SessionCount();
    if (std::exchange(session, now) == now) return;
    g_plate_told = {};
    g_plate_until = {};
}

// a door here goes as the host's does
void Follow(X86Context& ctx, uint32_t door, const lan::Door& there, float ago) {
    const uint32_t own = R32(door + kOwn);
    const uint16_t state = there.state & kDoorStates, here = G<uint16_t>(door + kDoorState) & kDoorStates;
    const float a_second = G<float>(own + kDoorSpeed) * 60, way = there.state & lan::kDoorBack ? -1.0f : 1.0f;
    float& phase = G<float>(own + kDoorPhase);
    float to = float(there.phase) / 65535;
    auto start = [&](float along, uint16_t as) {
        const X86Context before = ctx;
        ctx.ebx = as;
        ctx.esi = door;
        kernel::CallGuest(ctx, 0x2EDB0, {});  // its state, with the sound of a door that starts
        ctx = before;
        G<float>(own + kDoorWay) = along;
    };
    if (state & kDoorMoves) {
        to = std::clamp(to + way * a_second * ago, 0.0f, 1.0f);
        if (here != state || G<float>(own + kDoorWay) * way < 0) start(way, state);
        if (std::abs(to - phase) > kApart * a_second) phase = to;
        return;
    }
    if (here == state && std::abs(to - phase) < 0.01f) {
        if (state == kOpen) G<uint16_t>(own + kOpenFor) = 0;  // the host's shuts it
        return;
    }
    const float left = to - phase, along = left < 0 ? -1.0f : 1.0f;
    if ((here & kDoorMoves) && left * G<float>(own + kDoorWay) >= 0 && std::abs(left) < 2 * kApart * a_second) return;  // about there
    if (!(here & kDoorMoves) || G<float>(own + kDoorWay) * along < 0) start(along, state == kOpen ? kOpening : kShutting);
    phase = to - along * 0.001f;  // its next frame ends there
}

// before the game's own frame of it
void Move(X86Context& ctx, uint32_t door) {
    uint32_t own = R32(door + kOwn), group = G<uint8_t>(own + kDoorGroup), stay = G<uint8_t>(own + kDoorGroup + 1);
    uint16_t flags = G<uint16_t>(own + kDoorFlags), state = G<uint16_t>(door + kDoorState);
    if (flags & kSpins) {
        G<uint16_t>(door + kDoorState) = kOpening;
        G<float>(own + kDoorWay) = 1;
        if (state == kOpen) G<float>(own + kDoorPhase) = 0;
        return;
    }
    if (state == kShut && (flags & (kTrigger | kOpensNearBot)) && (!g_host_moves || (flags & kTrigger))) {
        uint32_t who = AtDoor(door, flags & kTrigger ? kOpensNear : kOpensNearBot, G<float>(door + kRadius) * 0.7f);
        if (who && Press(ctx, group, who)) TellUse(door, who);
    }
    if (state == kOpen && stay != kUntilPressed && !(flags & kLift) && !g_host_moves) {
        uint32_t frames = ++G<uint16_t>(own + kOpenFor);
        if (frames * 2 >= stay * R32(kRate)) UseDoor(ctx, door, R32(kPlayer));
    }
    if ((flags & kCrushes) && state == kOpening && G<float>(own + kDoorPhase) > kCrushed) Crush(ctx, door);
}

// a lift stops at each place of its track
void StopLift(uint32_t door, float before) {
    uint32_t own = R32(door + kOwn);
    if (!(G<uint16_t>(door + kDoorState) & (kOpening | kShutting))) return;
    float last = G<uint16_t>(own + kDoorLast), phase = G<float>(own + kDoorPhase);
    bool up = G<float>(own + kDoorWay) > 0;
    float stop = up ? std::floor(before * last + 1e-5f) + 1 : std::ceil(before * last - 1e-5f) - 1;
    if (stop <= 0 || stop >= last || (up ? phase * last < stop : phase * last > stop)) return;
    G<float>(own + kDoorPhase) = stop / last;
    G<uint16_t>(door + kDoorState) = kOpen;
}

constexpr uint32_t kRay = 0x2C4E0, kFreeContacts = 0x294D0;
constexpr uint32_t kRoomMarks = 0x10, kMarkThing = 0x14, kMarkRoom = 0x18;  // the first mark; what a mark is on, the other 0
constexpr uint32_t kHeap = 0x80000000, kHeapEnd = 0x88000000;
constexpr uint32_t kContactPlace = 0x38, kContactMaterial = 0x44, kContactRoom = 0x48, kContactThing = 0x4C, kThingRoom = 0x20;
constexpr uint8_t kLetsShotsThrough = 0x40;

// Whether nothing but what only stops players is between two places.
bool Sees(X86Context& ctx, uint32_t room, uint32_t ignore, std::array<float, 3> from, const std::array<float, 3>& to, uint32_t mask) {
    static const uint32_t own = mem::AllocSystem(32);
    for (int i = 0; i < 8; i++) {
        for (uint32_t a = 0; a < 3; a++) {
            G<float>(own + a * 4) = from[a];
            G<float>(own + 12 + a * 4) = to[a];
        }
        kernel::W32(own + 24, 0);
        kernel::CallGuest(ctx, kRay, {own, own + 12, room, ignore, 0, own + 24, 0, mask, 0x10});
        uint32_t contact = R32(own + 24);
        if (!contact) return true;
        bool through = G<uint8_t>(contact + kContactMaterial) & kLetsShotsThrough;
        float gap = 0;
        for (uint32_t a = 0; a < 3; a++) {
            float d = to[a] - from[a];
            gap += d * d;
        }
        gap = std::sqrt(gap);
        for (uint32_t a = 0; a < 3; a++) from[a] = G<float>(contact + kContactPlace + a * 4) + (to[a] - from[a]) / (std::max)(gap, 0.01f) * 0.03f;
        kernel::CallGuest(ctx, kFreeContacts, {own + 24});
        if (!through || gap < 0.05f) return false;
    }
    return false;
}

// How far a converted map's pickups are taken from. The PC version's lie on shelves, ledges and racks further from where
// one can stand than the game's own, which ask for a player within 1.1 metres of them.
constexpr uint32_t kPickupState = 0x18;
constexpr uint32_t kHealthLeft = 0x90, kBotFlags = 0x3F4;
constexpr float kAside = 1.5f, kBelow = -1.7f, kAbove = 3.0f, kMiddleUp = 1.1f;  // metres, the heights from the feet

bool Reaches(X86Context& ctx, uint32_t who, uint32_t pickup) {
    float x = G<float>(who + kPlace) - G<float>(pickup + kMiddle), z = G<float>(who + kPlace + 8) - G<float>(pickup + kMiddle + 8),
          up = G<float>(pickup + kMiddle + 4) - G<float>(who + kPlace + 4) + kMiddleUp;
    if (x * x + z * z > kAside * kAside || up < kBelow || up > kAbove) return false;
    auto at = [](uint32_t p, float up) { return std::array<float, 3>{G<float>(p), G<float>(p + 4) + up, G<float>(p + 8)}; };
    const X86Context before = ctx;
    bool sees = false;
    // over a table's edge too, which hides its middle from the feet beside it
    for (float eye : {0.0f, 0.6f})
        for (float over : {0.15f, 0.5f}) sees = sees || Sees(ctx, R32(who + kThingRoom), who, at(who + kPlace, eye), at(pickup + kMiddle, over), 0x725);
    ctx = before;
    return sees;
}

// the picked one's row number, 0 for none of ours
uint32_t Picked() {
    for (uint32_t i = 0; i < Offered().size(); i++)
        if (g_name == Maps()[Offered()[i]].file) return kOwnRows + i;
    return 0;
}

}  // namespace

// Bullet holes hang on what was hit and are drawn along with it. A converted map's walls are in several things, most of
// them without a picture of their own, so nothing would be seen: they go to the room, like those on its own walls.
uint32_t game::PcMapWallRoom(uint32_t contact) {
    if (g_name.empty() || !contact || R32(contact + kContactRoom)) return 0;
    uint32_t thing = R32(contact + kContactThing);
    return thing && G<uint8_t>(thing + kThingKind) <= kStill ? R32(thing + kThingRoom) : 0;
}

// The game draws a room's marks right after the room. A converted map's walls are things of their own: drawn later, they
// cover the marks, and the room a shot's contact names is often not drawn at all. So the marks wait for the last of them.
namespace {
std::vector<uint32_t> g_marked;  // rooms, of this level
bool g_marks_turn = false;
}  // namespace

void game::PcMapMarked(uint32_t room) {
    if (!g_name.empty() && room && std::ranges::find(g_marked, room) == g_marked.end()) g_marked.push_back(room);
}

void game::DrawPcMapMarks(X86Context& ctx, uint32_t view) {
    if (g_name.empty()) return;
    constexpr uint32_t kRoomLight = 0xD9BD0, kDrawMarks = 0xDA1D0;  // eax the room (view on the stack); eax the first mark, edi the view
    const X86Context before = ctx;
    g_marks_turn = true;
    for (uint32_t room : g_marked) {
        uint32_t first = R32(room + kRoomMarks);
        if (first < kHeap || first >= kHeapEnd || R32(first + kMarkRoom) != room) continue;  // none, or a level that is gone
        ctx.eax = room;
        kernel::CallGuest(ctx, kRoomLight, {view});
        ctx.eax = first;
        ctx.edi = view;
        kernel::CallGuest(ctx, kDrawMarks, {});
    }
    g_marks_turn = false;
    ctx = before;
}

X86_EXTERN_FUNC(__imp__sub_000DA1D0);
X86_FUNC(sub_000DA1D0) {
    if (!g_name.empty() && !g_marks_turn && ctx.eax && !R32(ctx.eax + kMarkThing)) return kernel::Return(ctx, ctx.eax, 0);
    __imp__sub_000DA1D0(ctx, base);
}

bool game::PcMapUnseenWall(uint32_t contact) {
    // those that have such walls: BOUNDS in tools/retrowars/retro_maps.py, whose names the converter knows no material by
    constexpr uint8_t kNoMaterial = 21;
    constexpr std::string_view kMaps[] = {"rw_beringia", "rw_bloc", "rw_blochalloween", "rw_cadoro",
                                          "rw_harbor_elia", "rw_ravello_2nd_st", "rw_marien"};
    if (g_name.empty() || !contact || (G<uint8_t>(contact + kContactMaterial) & 0x7F) != (kNoMaterial | kLetsShotsThrough)) return false;
    const std::string_view file = std::string_view(g_name).substr(g_name.rfind('\\') + 1);
    return std::ranges::find(kMaps, file) != std::end(kMaps);
}

void game::SetPcMap(const std::string& name) { g_name = name; }

std::string game::PcMapFile() { return g_name; }

std::wstring game::PcMapBeside(const wchar_t* ending) {
    if (g_name.empty()) return {};
    if (g_name.starts_with(kCustom)) return (CustomFolder() / g_name.substr(sizeof kCustom - 1)).wstring() + ending;
    return Path(g_name, ending);
}

bool game::SetPcMapNumber(uint32_t number) {
    const bool none = !number;
    number = NumberHere(number);
    // a guest's is the host's choice: having it is enough
    bool here = none || (PcMapHere(number) && (lan::Guest() || PcMapAllowed(number)));
    g_name = here && number ? Maps()[number - 1].file : "";
    if (!g_name.empty() && !Picked() && Rows()) {  // the rows are from before the match could have it
        FindOffered();
        FillRows(Rows());
    }
    return here;
}

bool game::PcMapHere(uint32_t number) {
    number = NumberHere(number);
    return number && number <= Maps().size() && IsThere(Path(Maps()[number - 1].file));
}

bool game::PcMapAllowed(uint32_t number) {
    if (!lan::On()) return true;
    number = NumberHere(number);
    if (number > kFixedMaps) {  // the player's own: chosen, or what every guest has too
        const uint32_t told = ToldOf(number);
        if (!told) return false;
        if (lan::Hosting()) return g_name == Maps()[number - 1].file || lan::GuestsHaveMap(told);
        lan::Rules rules;
        return lan::HostRules(rules) && rules.pc_map == told;
    }
    uint32_t may = PcContent();
    if (number <= kGameMaps) return may & kPcMaps << (number - 1);
    if (number != kArtifact) return number < kArtifact && (may & kRetroMaps);
    if (may & kRetroOwnMap) return true;  // chosen, so that who joins now needs it too
    return lan::Hosting() && (may & kRetroMaps) && PcMapHere(kArtifact) && lan::GuestsHave(kRetroOwnMap);
}

bool game::RetroMapsHere() {
    for (uint32_t number = kGameMaps + 1; number < kArtifact; number++)
        if (!PcMapHere(number) || !IsThere(Path(Maps()[number - 1].file, L".light"))) return false;
    return true;
}

uint32_t game::RetroMadeAs() {
    uint32_t number = 0;
    std::ifstream(Path(std::string(kRetroWars) + "made_as", L".txt")) >> number;
    return number < 1u << 12 ? number : 0;
}

uint32_t game::PcMapsHere() {
    uint32_t maps = 0;
    for (uint32_t i = 0; i < kGameMaps; i++)
        if (PcMapHere(i + 1)) maps |= 1u << i;
    return maps;
}

uint32_t game::PcMapNumber() {
    for (uint32_t i = 0; i < Maps().size(); i++) {
        if (g_name == Maps()[i].file) return i + 1;
    }
    return 0;
}

uint32_t game::PcMapTold() {
    const uint32_t number = PcMapNumber();
    return number > kFixedMaps ? ToldOf(number) : number;
}

std::vector<uint32_t> game::OwnMapsTold() {
    std::vector<uint32_t> all;
    for (uint32_t number = kFixedMaps + 1; number <= Maps().size(); number++)
        if (const uint32_t told = ToldOf(number)) all.push_back(told);
    return all;
}

void game::LookAtOwnMaps() {
    OwnMaps& own = Own();
    if (own.busy.exchange(true)) return;
    FindCustom();
    if (Rows()) FillRows(Rows());  // their names
    std::vector<std::string> files;
    for (uint32_t i = kFixedMaps; i < Maps().size(); i++) files.push_back(Maps()[i].file);
    std::thread([files] {
        using Stamp = std::array<std::pair<int64_t, uint64_t>, 2>;
        static std::map<std::string, Stamp> looked;  // this thread's alone, one at a time
        OwnMaps& own = Own();
        for (const std::string& file : files) {
            Stamp now{};
            const std::wstring paths[] = {Path(file), (CustomFolder() / file.substr(sizeof kCustom - 1)).wstring() + L".bomb"};
            for (size_t i = 0; i < now.size(); i++) {
                WIN32_FILE_ATTRIBUTE_DATA about{};
                if (!GetFileAttributesExW(paths[i].c_str(), GetFileExInfoStandard, &about)) continue;
                now[i] = {int64_t(about.ftLastWriteTime.dwHighDateTime) << 32 | about.ftLastWriteTime.dwLowDateTime,
                          uint64_t(about.nFileSizeHigh) << 32 | about.nFileSizeLow};
            }
            if (auto it = looked.find(file); it != looked.end() && it->second == now) continue;
            const uint32_t told = NumberOfFiles(file);
            looked[file] = now;
            LOGR("custom maps: %s is %08X to other copies", file.c_str(), told);
            std::lock_guard lock(own.lock);
            own.told[file] = told;
        }
        own.read = true;
        own.busy = false;
    }).detach();
}

bool game::OwnMapsRead() { return Own().read; }

bool game::OnCustomMap() { return LocalMap(g_name); }

namespace {
constexpr uint32_t kNoMesh = 0xFFFFFFFF;
uint32_t g_sheet = kNoMesh;  // the mesh of Beringia's water: a sheet that ends where the map does

void FindSheet() {
    constexpr uint32_t kMeshes = 0x2A0E68, kMeshName = 0x2C, kMostMeshes = 0x800;
    const auto water = [](uint32_t i) {
        const uint32_t mesh = R32(kMeshes + i * 4);
        return mesh && !std::strncmp(&G<char>(mesh + kMeshName), "water", 6);
    };
    if (g_name != "retrowars_maps\\rw_beringia") g_sheet = kNoMesh;
    else if (g_sheet == kNoMesh || !water(g_sheet))
        for (uint32_t i = g_sheet = kNoMesh; ++i < kMostMeshes && g_sheet == kNoMesh;)
            if (water(i)) g_sheet = i;
}
}  // namespace

float game::PcMapColdSea() {
    constexpr float kLevel = 16.632f;  // metres, by its Init.dat
    return g_sheet != kNoMesh ? kLevel : kNoPcWater;
}

float game::PcMapSea() { return Opt().water ? PcMapColdSea() : kNoPcWater; }

bool game::PcMapSky(uint32_t mesh) {
    constexpr uint32_t kMeshes = 0x2A0E68, kMeshName = 0x2C;
    const uint32_t own = mesh < 0x800 ? R32(kMeshes + mesh * 4) : 0;
    return own && !std::strncmp(&G<char>(own + kMeshName), "sky", 3);
}

float game::PcMapLake() {
    constexpr float kLevel = -3.861f;  // as the map's own water gives its room
    return Opt().water && PcMapPods() ? kLevel : kNoPcWater;
}

bool game::PcMapHides(uint32_t mesh) { return mesh == g_sheet && PcMapSea() > kNoPcWater; }

// the Caviar Factory's console has a picture of 32 x 32, for a button one stands right before
static void DrawCompactorFront() {
    constexpr const char* kName = "zuk_compactorfront";
    static game::FoundTexture found;
    static game::OwnPixels pixels;
    if (g_name != "caviar") return;
    static uint32_t frame = 0;
    if (!game::StillThere(found, kName)) {
        found = {};
        if (frame++ % 32 || !game::FindTexture(found, kName)) return;
    }
    if (!pixels.data) {
        const game::paint::Image image = game::CompactorFront();
        if (!game::MakePixels(pixels, image.width, image.height)) return;
        game::PutPixels(pixels, found, game::Texels(image));
    }
    game::PointTexture(found, pixels, game::Opt().hd_textures);  // nothing once it is so
}

void game::PcMapFrame() {
    FindSheet();
    DrawCompactorFront();
    constexpr uint32_t kEvery = 32;  // frames; the level's textures come and go with it alone
    static uint32_t frame = 0;
    static bool found = false;
    if (!gpu::wall_light::Loaded()) {
        found = false;
        return;
    }
    if (found && ++frame % kEvery) return;
    auto walls = TexturesNamed(gpu::wall_light::kName);
    found = !walls.empty();
    gpu::wall_light::SetWalls(std::move(walls));
}

bool game::PcMapPods() { return g_name == "caviar"; }

bool game::PcMapBasin() { return g_name.ends_with("rw_bloc") || g_name.ends_with("rw_blochalloween"); }

// Starts the tool that makes the player's own maps ready, if one is new or has changed (custom.py's stale asks the same),
// or all of them when the converter makes them otherwise now: converted\made_as.txt has another number than its MADE_AS.
// It takes minutes, and the map page has them from the next time it opens.
void game::PrepareCustomMaps() {
    namespace fs = std::filesystem;
    std::error_code error;
    const fs::path folder = CustomFolder();
    auto when = [&](const fs::path& file) {
        std::error_code none;
        fs::file_time_type t = fs::last_write_time(file, none);
        return none ? (fs::file_time_type::min)() : t;
    };
    bool stale = false, any = false;
    for (const auto& entry : fs::directory_iterator(folder, error)) {
        if (_wcsicmp(entry.path().extension().c_str(), L".bsp")) continue;
        fs::path stem = folder / entry.path().stem(), made = folder / "converted" / entry.path().stem();
        auto with = [](fs::path p, const wchar_t* ending) { return fs::path(p.wstring() + ending); };
        fs::file_time_type put = when(entry.path()), done = (std::max)(when(with(made, L".txt")), when(with(made, L".failed")));
        for (const wchar_t* ending : {L".png", L".txt", L".wpt"}) put = (std::max)(put, when(with(stem, ending)));
        stale |= done < put;
        any = true;
    }
    fs::path tool;
    for (fs::path at = folder.parent_path(); tool.empty(); at = at.parent_path()) {
        if (fs::exists(at / "tools" / "pc_maps" / "custom.py", error)) tool = at / "tools" / "pc_maps" / "custom.py";
        if (at == at.parent_path()) break;
    }
    // the number on its own line, as "MADE_AS = 3" in convert.py and "3" in made_as.txt
    auto number = [](const fs::path& file) {
        std::ifstream in(file);
        for (std::string line; std::getline(in, line);) {
            if (line.starts_with("MADE_AS = ")) line.erase(0, 10);
            if (!line.empty() && line.find_first_not_of("0123456789") == std::string::npos) return line;
        }
        return std::string();
    };
    if (any && !tool.empty()) stale |= number(tool.parent_path() / "convert.py") != number(folder / "converted" / "made_as.txt");
    if (!stale) return;
    if (tool.empty()) {
        LOGR("custom maps: one is not ready, and tools\\pc_maps\\custom.py is not here to make it so");
        return;
    }
    fs::create_directories(folder / "converted", error);
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    HANDLE log = CreateFileW((folder / "converted" / "log.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                             OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOW si{sizeof si};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = log;
    PROCESS_INFORMATION pi{};
    bool started = false;
    // a release brings its own
    const std::wstring ours = L"\"" + (tool.parent_path().parent_path() / "python" / "python.exe").wstring() + L"\" -E -s";
    for (const std::wstring& python : {ours, std::wstring(L"py.exe -3"), std::wstring(L"python.exe")}) {
        std::wstring line = python + L" \"" + tool.wstring() + L"\" \"" + folder.wstring() + L"\"";
        started = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr,
                                 tool.parent_path().c_str(), &si, &pi);
        if (started) break;
    }
    if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
    if (started) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    LOGR(started ? "custom maps: making the new ones ready" : "custom maps: Python is needed to make them ready");
}

uint32_t game::PcMapText(uint32_t id) {
    if (id < kFirstText || id >= kFirstText + kMapCount * 2 || !Rows()) return 0;
    return Rows() + kTableRows * kRowSize + (id - kFirstText) * kTextSize;
}

uint32_t game::PcMapRow(uint32_t rows, uint32_t level) {
    uint32_t row = rows == kRows && level == kBorrowed ? Picked() : 0;
    return row && Rows() ? Rows() + row * kRowSize : 0;
}

game::PcMapIds game::PcMapOf(uint32_t number) {
    number = NumberHere(number);
    if (!number || number > Maps().size()) return {};
    return {kFirstText + (number - 1) * 2, kFirstPicture + number - 1};
}

std::string game::PcMapPicture(uint32_t id) {
    return id >= kFirstPicture && id < kFirstPicture + Maps().size()
               ? (id - kFirstPicture < kGameMaps ? "..\\maps\\" : "..\\") + Maps()[id - kFirstPicture].file
               : "";
}

void game::SetPcMapRules() {
    // Off only by the player's own hand: turned on for the first of these maps, back off for one of the game's
    static bool offered = false, ours = false;
    uint32_t& rule = G<uint32_t>(kExplosiveRule);
    if (!g_name.empty()) {
        if (!std::exchange(offered, true) && !rule) rule = 1, ours = true;
    } else if (std::exchange(ours, false)) {
        rule = 0, offered = false;
    }
}

uint32_t game::PcMapHostPicture() { return R32(kRows + kBorrowedRow * kRowSize); }

// the match menu's messages, cdecl (page, list, ..., message): its first row starts a match at once, on one of the game's
// maps
X86_EXTERN_FUNC(__imp__sub_00087460);
X86_FUNC(sub_00087460) {
    if (R32(ctx.esp + 16) == kRowPicked && !g_name.empty()) {
        const X86Context before = ctx;
        if (!(kernel::CallGuest(ctx, 0x72630, {R32(ctx.esp + 8), kGetRow, 0, 0}) & 0xFF)) g_name.clear();
        ctx = before;
    }
    // a quick game puts the setup's rules back: the grapple stays on
    constexpr uint32_t kUntouched = 2;
    const uint32_t grapple = R32(game::kGrappleRule);
    W32(game::kGrappleRule, kUntouched);
    game::ModeList(ctx, base, __imp__sub_00087460);
    if (const uint32_t now = R32(game::kGrappleRule); now == kUntouched) W32(game::kGrappleRule, grapple);
    else if (!now) W32(game::kGrappleRule, 1);
}

namespace {

uint32_t g_list = 0, g_list_of = 0;  // the map page's, once made, and the player its messages come for
bool g_show_again = false;             // its rows have changed since the page drew them
bool MapPageUp() {
    constexpr uint32_t kRecordPage = 0x25F1D0 + 0x1BC, kId = 0x18, kMapPage = 0x40000013;
    uint32_t page = R32(kRecordPage);
    return page > 0x10000 && R32(page + kId) == kMapPage;
}

// The list is made once, as the game starts: a match with other copies has other maps, by its host, its setting and who
// has joined.
void RefillRows(X86Context& ctx, bool made) {
    static std::tuple<bool, uint32_t, uint64_t> made_for;
    uint64_t some = 0;  // Artifact and the player's own, which depend on who has joined
    static_assert(kMapCount <= 64);
    for (uint32_t number = kArtifact; lan::On() && number <= Maps().size(); number++)
        if (game::PcMapAllowed(number)) some |= 1ull << (number - 1);
    std::tuple<bool, uint32_t, uint64_t> now{lan::On(), game::PcContent(), some};
    if (!Rows() || (!made && now == made_for)) return;  // the player's own may be ready by now
    FindOffered();
    FillRows(Rows());
    made_for = now;
    if (made) return;
    const X86Context before = ctx;
    uint32_t row = kernel::CallGuest(ctx, 0x72630, {g_list, kGetRow, 0, 0});
    kernel::CallGuest(ctx, 0x72630, {g_list, kSetRange, 0, RowCount() - 1});
    ctx = before;
    g_show_again = row < kTableRows;  // it is on one still there now
}

}  // namespace

void game::KeepMapList(X86Context& ctx) {
    if (!g_list || !MapPageUp()) return;
    RefillRows(ctx, false);
    if (!std::exchange(g_show_again, false)) return;
    const X86Context before = ctx;
    kernel::CallGuest(ctx, 0x7F680, {g_list_of, g_list, Rows(), 0x100000E9, 0x1000000A, 0x1000000B, 0x10000105, 1u});
    ctx = before;
}

// the map page's messages, cdecl (page, list, ..., message): it reads the rows by number, so ours lie after the game's
// meanwhile, where another table starts
X86_EXTERN_FUNC(__imp__sub_00087790);
X86_FUNC(sub_00087790) {
    uint32_t list = R32(ctx.esp + 8), message = R32(ctx.esp + 16);
    if (message == kListMade) g_list = list;
    if (message == kListMade || list == g_list) RefillRows(ctx, message == kListMade);
    if (list == g_list) g_list_of = R32(ctx.esp + 4);
    if (Offered().empty() || !Rows()) {
        __imp__sub_00087790(ctx, base);
        return;
    }
    // Only these read the rows past the game's eight: 0x49 and 0x54 show the row in the band and two either side
    // (0x7F680, given the table), 0x4B starts on the row picked. They are done here with our table, the game's own
    // stays as it is: past its eight rows come the players' (0x17C8E0) and the bots' (0x17CB98).
    if (message == kShowRow || message == kShowRowToo) {
        const X86Context before = ctx;
        uint32_t row = kernel::CallGuest(ctx, 0x72630, {list, kGetRow, 0, 0});
        ctx = before;
        if (row >= RowCount()) {  // none yet (0x3E9): 0x7F680 reads far past the table, harmless in the game's image only
            __imp__sub_00087790(ctx, base);
            return;
        }
        std::memcpy(&G<uint8_t>(Rows()), &G<uint8_t>(kRows), kOwnRows * kRowSize);  // the game's own may unlock
        kernel::CallGuest(ctx, 0x7F680, {R32(ctx.esp + 4), list, Rows(), 0x100000E9, 0x1000000A, 0x1000000B, 0x10000105,
                                         message == kShowRow ? 1u : 0u});
        ctx = before;
        return kernel::Return(ctx, 1, 0);
    }
    if (message == kRowPicked) {
        const X86Context before = ctx;
        uint32_t row = kernel::CallGuest(ctx, 0x72630, {list, kGetRow, 0, 0}) & 0xFF;
        ctx = before;
        g_name = row >= kOwnRows && row < RowCount() ? Maps()[Offered()[row - kOwnRows]].file : "";
        game::SetPcMapRules();
        if (!g_name.empty()) {  // ours are open to all: the game's test of 0x25D79E or +0x10 passes
            uint32_t level = R32(Rows() + row * kRowSize + kRowLevel);
            W32(0x260040, level);
            W32(0x1F6588, level);
            kernel::CallGuest(ctx, 0x7F320, {0x40000051, R32(ctx.esp + 4), 0x10000105});
            ctx = before;
            return kernel::Return(ctx, 1, 0);
        }
    }
    __imp__sub_00087790(ctx, base);
    if (message == kListMade) {
        const X86Context before = ctx;
        kernel::CallGuest(ctx, 0x72630, {list, kSetRange, 0, RowCount() - 1});
        ctx = before;
    }
}

// puts a list on the row of a level, cdecl (list, rows, count, level)
X86_EXTERN_FUNC(__imp__sub_000759D0);
X86_FUNC(sub_000759D0) {
    game::CodenameListPlace(ctx);
    if (game::PlaceModeList(ctx, base, __imp__sub_000759D0)) return;
    uint32_t row = R32(ctx.esp + 8) == kRows && R32(ctx.esp + 16) == kBorrowed ? Picked() : 0;
    if (!row || !Rows()) {
        __imp__sub_000759D0(ctx, base);
        return;
    }
    uint32_t level = Rows() + row * kRowSize + kRowLevel;
    W32(ctx.esp + 8, Rows());
    W32(ctx.esp + 12, RowCount());
    W32(ctx.esp + 16, ~0u);  // its own for the search
    W32(level, ~0u);
    __imp__sub_000759D0(ctx, base);
    W32(level, kBorrowed);
}

// (file name), cdecl: the file's length
X86_EXTERN_FUNC(__imp__sub_000E2D50);
X86_FUNC(sub_000E2D50) {
    __imp__sub_000E2D50(ctx, base);
    if (g_extra && int32_t(ctx.eax) > 0) ctx.eax += g_extra;
}

// (file name), cdecl
X86_EXTERN_FUNC(__imp__sub_000E04A0);
X86_FUNC(sub_000E04A0) {
    g_marked.clear();
    bool replace = !g_name.empty() && Read(g_name);
    game::g_tiled_ground = replace && g_name.starts_with(kRetroWars);
    if (replace && MapSize() > Head().replaced_size) g_extra = MapSize() - Head().replaced_size;
    uint32_t routes = game::RavineGrowth();
    g_extra += routes;
    uint32_t hands = game::FamasHandsGrowth();
    g_extra += hands;
    __imp__sub_000E04A0(ctx, base);
    g_extra = 0;
    if (routes) game::AddRavineRoutes(R32(kPackage));
    if (hands) game::AddFamasHands(R32(kPackage));
    const bool replaced = replace && Replace();
    // a RetroWars map's file that is read but not made for this level (its name left from an earlier match) is not
    // its map: no forced ambient occlusion or wall light on the level's own
    if (!replaced) game::g_tiled_ground = false;
    game::LoadPcSight(replaced ? Path(g_name, L".vis") : std::wstring());
    gpu::wall_light::Load(game::g_tiled_ground ? Path(g_name, L".light") : std::wstring());
    g_file = {};
    g_host_moves = false;
    g_own_use = {};
}

// a door's frame, cdecl (door)
X86_EXTERN_FUNC(__imp__sub_0002F930);
X86_FUNC(sub_0002F930) {
    uint32_t door = R32(ctx.esp + 4), own = R32(door + kOwn);
    uint16_t flags = DoorFlags(door), state = G<uint16_t>(door + kDoorState);
    game::HoldDoor(door);
    if (flags & kMoves) {
        Move(ctx, door);
        float before = G<float>(own + kDoorPhase), place[] = {G<float>(door + kPlaceNow), G<float>(door + kPlaceNow + 8)};
        __imp__sub_0002F930(ctx, base);
        if (flags & kLift) StopLift(door, before);
        if (flags & kDrops) StayBehind(door, place);
        return;
    }
    if ((flags & (g_host_moves ? kOpensNear : kOpensNear | kOpensNearBot)) && (state & (kShut | kOpen))) {
        uint32_t who = AtDoor(door, flags);
        if (who && (state & kOpen)) G<uint16_t>(own + kOpenFor) = 0;
        if (who && (state & kShut)) {
            UseDoor(ctx, door, who);
            TellUse(door, who);
        }
    }
    __imp__sub_0002F930(ctx, base);
}

// uses a door, cdecl (door, who, by hand), and whether it went
X86_EXTERN_FUNC(__imp__sub_0002F1F0);
X86_FUNC(sub_0002F1F0) {
    uint32_t door = R32(ctx.esp + 4), who = R32(ctx.esp + 8), own = R32(door + kOwn);
    bool by_hand = R32(ctx.esp + 12) != 0;
    if (by_hand && (DoorFlags(door) & kMoves)) {
        bool went = (DoorFlags(door) & kButton) && Press(ctx, G<uint8_t>(own + kDoorGroup), who);
        if (went) TellUse(door, who);
        kernel::Return(ctx, went, 0);
        return;
    }
    __imp__sub_0002F1F0(ctx, base);
    if (by_hand && (ctx.eax & 0xFF)) {
        game::DoorUsed(door, who);
        TellUse(door, who);
    }
}

void game::TakePlate(const lan::Event& event) {
    uint32_t match = 0;
    uint16_t channel = 0;
    std::memcpy(&match, event.data, sizeof match);
    std::memcpy(&channel, event.data + 4, sizeof channel);
    constexpr int64_t kHolds = 700;  // ms, past the next word of it
    FreshPlates();
    if (match == lan::LastMatch().number && channel < kPlateChannels) g_plate_until[channel] = lan::Clock() + kHolds;
}

void game::SharePcMapDoors(X86Context& ctx) {
    g_host_moves = false;
    if (g_name.empty()) return;
    if (lan::Hosting()) {
        for (const lan::DoorUse& use : lan::DoorUses()) TakeUse(ctx, use);
        std::vector<lan::Door> all;
        EachDoor([&](uint32_t i, uint32_t door) {
            const uint32_t own = R32(door + kOwn);
            if ((DoorFlags(door) & (kMoves | kSpins)) == (kMoves | kSpins)) return;
            const uint8_t back = G<float>(own + kDoorWay) < 0 ? lan::kDoorBack : 0;
            all.push_back({uint8_t(i), uint8_t((G<uint16_t>(door + kDoorState) & kDoorStates) | back),
                           uint16_t(std::lround(std::clamp(G<float>(own + kDoorPhase), 0.0f, 1.0f) * 65535))});
        });
        lan::SetDoors(all);
        return;
    }
    std::vector<lan::Door> there;
    float ago = 0;
    g_host_moves = lan::HostDoors(there, ago) && !there.empty();
    if (!g_host_moves) return;
    const int64_t now = lan::Clock();
    EachDoor([&](uint32_t i, uint32_t door) {
        auto found = std::ranges::find(there, i, &lan::Door::index);
        if (found != there.end() && now >= g_own_use[i] && (DoorFlags(door) & (kMoves | kSpins)) != (kMoves | kSpins)) Follow(ctx, door, *found, ago);
    });
}

// whether what a plate in the floor waits for stands on it, cdecl (plate, its own data)
X86_EXTERN_FUNC(__imp__sub_000D2840);
X86_FUNC(sub_000D2840) {
    constexpr uint32_t kTouching = 0xAC, kNextTouch = 4, kToucher = 0x4C, kSets = 0x1C;
    constexpr uint8_t kComputer = 2, kPerson = 3;
    constexpr int64_t kEvery = 400;  // ms
    const uint32_t plate = R32(ctx.esp + 4), own = R32(ctx.esp + 8);
    __imp__sub_000D2840(ctx, base);
    const uint32_t channel = R32(own + kSets);
    if (channel >= kPlateChannels || !game::LanPlaying()) return;
    FreshPlates();
    const int64_t now = lan::Clock();
    if ((ctx.eax & 0xFF) && now - g_plate_told[channel] >= kEvery) {
        for (uint32_t touch = R32(plate + kTouching); touch; touch = R32(touch + kNextTouch)) {
            const uint32_t who = R32(touch + kToucher);
            const uint8_t kind = who ? G<uint8_t>(who + kThingKind) : 0;
            if ((kind != kComputer && kind != kPerson) || game::LanPuppet(who)) continue;
            lan::Event event{};
            event.kind = lan::Kind::Plate;
            event.by_peer = lan::Me();
            const uint32_t match = lan::LastMatch().number;
            const uint16_t sets = uint16_t(channel);
            std::memcpy(event.data, &match, sizeof match);
            std::memcpy(event.data + 4, &sets, sizeof sets);
            lan::Send(event);
            g_plate_told[channel] = now;
            break;
        }
    }
    if (now < g_plate_until[channel]) ctx.eax = 1;
}

// something is in a moving door's way, cdecl (door): the game turns a shutting one back
X86_EXTERN_FUNC(__imp__sub_0002F070);
X86_FUNC(sub_0002F070) {
    if (DoorFlags(R32(ctx.esp + 4)) & kMoves) {
        kernel::Return(ctx, 0, 0);
        return;
    }
    __imp__sub_0002F070(ctx, base);
}

// Whether one place can be seen from another, cdecl (from, to, room, ignore, 0, what counts). A pickup asks before it goes to
// who is near, and the PC's shelves and tables have walls round them that only stop players: those do not count, and the
// eyes do as well as the middle. The grapple's phone asks before it aims at a point (0xB91E0), and the HUD before it
// marks one (0xB1F90): the PC's points are close to the wall or ceiling they hang from, which met the look at them, and
// walls that only stop players stand in front of some. Neither counts: the look ends short of either end.
static bool g_marks_grapple = false;
float game::GrappleReach() { return G<float>(0x19237C); }  // 50 m in its weapon record, less in a match (LendGrapple)
bool game::SeesGrapplePoint(X86Context& ctx, uint32_t point, uint32_t view, uint32_t player) {
    constexpr uint32_t kSees = 0x2C5B0, kPlace = 0x24, kRoom = 0x20, kEyes = 0xB8, kWhat = 8;
    g_marks_grapple = true;
    bool sees = kernel::CallGuest(ctx, kSees, {point + kPlace, view + kEyes, R32(point + kRoom), player, point, kWhat}) & 0xFF;
    g_marks_grapple = false;
    return sees;
}

X86_EXTERN_FUNC(__imp__sub_0002C5B0);
X86_FUNC(sub_0002C5B0) {
    uint32_t back = R32(ctx.esp), from = R32(ctx.esp + 4), to = R32(ctx.esp + 8), room = R32(ctx.esp + 12), ignore = R32(ctx.esp + 16);
    constexpr uint32_t kPickup = 0xA84D0, kPickupEnd = 0xA88D0, kGrappleAim = 0xB94DC, kGrappleMark = 0xB2699, kSolid = 0x725;
    constexpr float kShortOfPoint = 0.3f;
    if (back == kGrappleMark) {  // the missions' HUD marks no point the grapple cannot reach from here; the game marked those in white
        constexpr uint32_t kPlace = 0x24;  // of the player, whom the look ignores
        float d[3];
        for (uint32_t i = 0; i < 3; i++) d[i] = G<float>(from + i * 4) - G<float>(ignore + kPlace + i * 4);
        if (std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) >= game::GrappleReach()) {
            kernel::Return(ctx, 0, 0);
            return;
        }
    }
    __imp__sub_0002C5B0(ctx, base);
    bool pickup = back >= kPickup && back < kPickupEnd;
    if (g_name.empty() || !(pickup || back == kGrappleAim || back == kGrappleMark || g_marks_grapple) || (ctx.eax & 0xFF)) return;
    auto at = [](uint32_t p, float up) { return std::array<float, 3>{G<float>(p), G<float>(p + 4) + up, G<float>(p + 8)}; };
    const X86Context after = ctx;
    bool sees = false;
    if (pickup) {
        sees = Sees(ctx, room, ignore, at(from, 0), at(to, 0.1f), kSolid) || Sees(ctx, room, ignore, at(from, 0.6f), at(to, 0.15f), kSolid) ||
               Sees(ctx, room, ignore, at(from, 0.6f), at(to, 0.5f), kSolid);
    } else {
        std::array<float, 3> a = at(from, 0), b = at(to, 0), near_a, near_b;
        float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        float length = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        float cut = length > 2 * kShortOfPoint ? kShortOfPoint / length : 0.5f;
        for (int i = 0; i < 3; i++) near_a[i] = a[i] + d[i] * cut, near_b[i] = b[i] - d[i] * cut;
        sees = Sees(ctx, room, ignore, near_a, near_b, kSolid);
    }
    ctx = after;
    if (sees) ctx.eax |= 1;
}

// A level's start, cdecl (place, turned, side), when it loads. RetroWars's maps have some of a third side, which the game
// drops: all over the map, for matches without teams. Those come first in their files and then take the place of the two
// teams' own, which stand close together.
X86_EXTERN_FUNC(__imp__sub_0009D2B0);
X86_FUNC(sub_0009D2B0) {
    constexpr uint32_t kTeamPlay = 0x260024, kMode = 0x26003C, kSidesMode = 0x400;
    constexpr uint32_t kStarts = 0x261D58, kStartSize = 0x1C, kStartUsed = 0x18, kStartCount = 64;
    constexpr uint16_t kAnyone = 2;  // the side, and what marks a start of these as used
    uint32_t side = ctx.esp + 12;
    if (!g_name.starts_with(kRetroWars) || R32(kTeamPlay) || R32(kMode) == kSidesMode) {
        __imp__sub_0009D2B0(ctx, base);
        return;
    }
    auto used = [](uint32_t i) -> uint16_t& { return G<uint16_t>(kStarts + i * kStartSize + kStartUsed); };
    if (G<uint16_t>(side) != kAnyone) {
        for (uint32_t i = 0; i < kStartCount; i++) {
            if (used(i) == kAnyone) G<uint16_t>(side) = kAnyone;  // dropped
        }
        __imp__sub_0009D2B0(ctx, base);
        return;
    }
    uint32_t next = 0;
    while (next < kStartCount && used(next)) next++;
    G<uint16_t>(side) = 0;
    __imp__sub_0009D2B0(ctx, base);
    if (next < kStartCount && used(next)) used(next) = kAnyone;
}

// a pickup's frame, cdecl (pickup)
X86_EXTERN_FUNC(__imp__sub_000A84D0);
X86_FUNC(sub_000A84D0) {
    uint32_t pickup = R32(ctx.esp + 4), own = pickup ? R32(pickup + kOwn) : 0;
    if (own) game::RollRandomPickup(ctx, pickup, own);
    if (own) game::LightPickup(pickup, own);
    auto there = [&] { return G<uint16_t>(own + kPickupState) == 1 && !(R32(pickup + kRemoved) & 0x10); };
    if (!g_name.empty() && own && there()) {
        std::array<uint32_t, match_slots::kAll> who = {};
        for (uint32_t i = 0; i < 4; i++) {
            uint32_t t = R32(kPlayer + i * 4);
            if (t && G<uint16_t>(t + kDoorState) == 1 && G<uint8_t>(t + kThingKind) != 0x12) who[i] = t;
        }
        for (uint32_t i = 0; i < match_slots::kComputers && i < R32(kBotCount); i++) {
            uint32_t t = R32(kBots + i * kBotSize), o = t ? R32(t + kOwn) : 0;
            if (!o || G<uint8_t>(t + kThingKind) == 0x11 || (G<uint8_t>(t + 0xDA) & 1)) continue;
            uint32_t flags = R32(o + kBotFlags);
            if ((flags & 0x100) && !(flags & 0x600) && G<float>(o + kHealthLeft) > 0) who[4 + i] = t;
        }
        for (uint32_t t : who) {
            if (!t || !Reaches(ctx, t, pickup)) continue;
            const X86Context before = ctx;
            ctx.edi = own;  // it wants this one there
            kernel::CallGuest(ctx, 0xA7710, {pickup, t});
            ctx = before;
            if (!there()) break;
        }
    }
    __imp__sub_000A84D0(ctx, base);
}

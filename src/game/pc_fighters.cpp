// Imported multiplayer fighters. The game has 29 characters (0 to 0x1C), in tables its code walks with
// fixed ends: the menus' rows (0x17C8E0 for players, 0x17CB98 for bots), their traits (0x163628) and the templates they
// are made from (0x1637C0). Imported fighters follow them here. The menus meet them through the functions that look rows
// and traits up, and a match makes each from a console character whose skeleton their body was fitted to: the number is
// the host's while the game picks what to load and makes the character, and ours again after. Who wears the PC's body
// is told by the number in the character's record.
#include "common/lan.h"
#include "common/match_slots.h"
#include "common/save_keep.h"
#include "game/mission_bodies.h"
#include "game/mission_tally.h"
#include "game/pc_fighters.h"
#include "game/lan_lobby.h"
#include "game/lan_match.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <string>
#include <unordered_map>

#include "game/bot_setup.h"
#include "common/translations.h"
#include "game/pc_content.h"
#include "game/dossier.h"
#include "game/gun_game.h"
#include "game/round_modes.h"
#include "game/pc_maps.h"
#include "game/prompts.h"
#include "game/weapon_sets.h"
#include "game/xray.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;
using game::FighterLook;

constexpr uint32_t kFirst = 0x1D;
constexpr const char* kDrakeRound = game::kSpaceDrakePicture;

struct Fighter {
    const char* name;
    const char* about;
    const char* body;     // in xray\, made from the player's own PC disc
    const char* picture;  // in xray\, the host's without it
    const char* round;    // and for the bot page's dial
    uint32_t host;
    FighterLook look;
    int skin = -1;  // a mission character's, for FighterLook::Mission (mission_bodies.cpp)
    bool earned = false;  // not in the menus before it is unlocked (SpaceDrakeUnlocked)
};
constexpr Fighter kFighters[] = {
    {"Q", "Head of MI6's Q Branch.", "mp_q.fighter.xrm", "mp_q", "mp_q_round", 0x0D, FighterLook::Pc},
    {"Zoe", "Zoe Nightshade, CIA agent.", "mp_zoe.fighter.xrm", "mp_zoe", "mp_zoe_round", 0x04, FighterLook::Pc},
    {"Sniper", "Sniper from RetroWars.", "rw_sniper.fighter.xrm", "rw_sniper", "rw_sniper_round", 0x0D, FighterLook::Sniper},
    {"Medic", "Medic from RetroWars.", "rw_medic.fighter.xrm", "rw_medic", "rw_medic_round", 0x04, FighterLook::Medic},
    {"Engineer", "Engineer from RetroWars.", "rw_engineer.fighter.xrm", "rw_engineer", "rw_engineer_round", 0x0D, FighterLook::Engineer},
    // mission characters, read from the game's own files, with the host's traits; their pictures in xray\ made by
    // tools/mission_skins (the host's without them)
    {"Red Beret", "Phoenix elite from Chain Reaction.", "", "ms_red_beret", "ms_red_beret_round", 0x0A, FighterLook::Mission, 0},
    {"Phoenix Rifleman", "Phoenix soldier from Chain Reaction.", "", "ms_phoenix_rifleman", "ms_phoenix_rifleman_round", 0x0A, FighterLook::Mission, 1},
    {"Yakuza Coat", "Yakuza in a black trench coat.", "", "ms_yakuza_coat", "ms_yakuza_coat_round", 0x08, FighterLook::Mission, 2},
    {"Yakuza Red Coat", "Yakuza in a red trench coat.", "", "ms_yakuza_red_coat", "ms_yakuza_red_coat_round", 0x08, FighterLook::Mission, 3},
    {"Kiko Suit", "Kiko in her grey suit.", "", "ms_kiko_suit", "ms_kiko_suit_round", 0x03, FighterLook::Mission, 4},
    {"Bond AUF", "Bond from Agent Under Fire.", "", "ms_aof_bond", "ms_aof_bond_round", 0x0C, FighterLook::Mission, 5},
    {"Drake Spacesuit", "Drake in his spacesuit.", "", "ms_drake_space", kDrakeRound, 0x0D, FighterLook::Mission, 6, true},
    // the PC version's again; new ones go last, as the numbers go to other copies
    {"Zoe Snowsuit", "Zoe in her snowsuit.", "mp_zoe_snow.fighter.xrm", "mp_zoe_snow", "mp_zoe_snow_round", 0x04, FighterLook::Snow},
};
constexpr uint32_t kCount = uint32_t(std::size(kFighters));
constexpr uint32_t kLast = kFirst + kCount - 1;
constexpr uint32_t kFirstTranslated = 0x28;
static_assert(kFirst + kCount == 0x2A);  // others count on the numbers: mission_bodies.cpp by the outfit, lan.cpp
constexpr uint32_t kTraitsOf = 0x04;  // whose traits they have, Alura's: an MI6 agent's

constexpr uint32_t kPlayerRows = 0x17C8E0;  // these have the round pictures of the bot page
constexpr uint32_t kBotRows = 0x17CB98;     // and these the others' square ones
constexpr uint32_t kRowSize = 0x18;  // picture, name, description, number, unlocked, text while locked
constexpr uint32_t kRowUnlocked = 0x10;
constexpr uint32_t kPastBotRows = kBotRows + kFirst * kRowSize;
constexpr uint32_t kShownRows = 0x245338;  // the bot page's own copy of the players' rows; nothing uses what follows it
constexpr uint32_t kTraits = 0x163628;
constexpr uint32_t kTraitsSize = 0x0E;
constexpr uint32_t kFirstText = 0x10007F0;  // past the game's texts: a name and a description each

constexpr uint32_t kFirstPicture = 0x3000FF0;  // past the game's pictures too; the round ones after the others
constexpr uint32_t kPictures = kCount * 2;

constexpr uint32_t kRecords = match_slots::kCharacters;  // everyone's number, players 0 to 3 and bots from 4
constexpr uint32_t kObjects = match_slots::kObjects;  // and their object
constexpr uint32_t kRecordSize = match_slots::kSize;
constexpr uint32_t kEveryone = match_slots::kAll;
constexpr uint32_t kBots = match_slots::kSetup + match_slots::kSetupCharacter;  // the bots' numbers as chosen, a byte each
constexpr uint32_t kBotSize = match_slots::kSetupSize;
constexpr uint32_t kMostBots = match_slots::kComputers;
constexpr uint32_t kMultiplayer = 0x260018;

constexpr uint32_t kAddRow = 0x10;  // a list's messages: (text, value), then the last
constexpr uint32_t kRowsDone = 0x1D;
constexpr uint32_t kSetRange = 0x27;
constexpr uint32_t kBotChoice = 0x10000193;

bool Ours(uint32_t number) { return number >= kFirst && number <= kLast; }
bool Imported(const Fighter& f) { return game::RetroLook(f.look); }  // RetroWars
uint32_t Host(uint32_t number) { return kFighters[number - kFirst].host; }

bool RetroWarsFiles(const Fighter& fighter) {
    if (!game::HasXrayFile(fighter.body)) return false;
    constexpr const char* kHands[] = {"malewhite", "maleblack", "femwhite", "femblack"};
    for (const char* variant : kHands) {
        std::string file = std::string(fighter.picture) + "." + variant + ".xrm";
        if (!game::HasXrayFile(file.c_str())) return false;
    }
    return true;
}

bool Available(uint32_t number) {
    const Fighter& fighter = kFighters[number - kFirst];
    if (fighter.look == FighterLook::Pc) return (game::PcContent() & game::kPcFighters) != 0;
    if (fighter.look == FighterLook::Snow) return (game::PcContent() & game::kPcSnow) != 0;
    if (fighter.look == FighterLook::Mission) return true;  // the game's own files
    static const auto files = [] {
        std::array<bool, kCount> present{};
        for (uint32_t i = 0; i < kCount; i++)
            if (Imported(kFighters[i])) present[i] = RetroWarsFiles(kFighters[i]);
        return present;
    }();
    return files[number - kFirst] && (!lan::On() || (game::PcContent() & game::kRetroFighters));
}

// what the menus and the computer's players have here. Others in a match may be one still locked here, and look it
bool Offered(uint32_t number) { return Available(number) && (!kFighters[number - kFirst].earned || game::SpaceDrakeUnlocked()); }

// the host's picture in place of one of ours
uint32_t HostPicture(uint32_t i) {
    return R32((i < kCount ? kBotRows : kPlayerRows) + kFighters[i % kCount].host * kRowSize);
}

struct Tables {
    uint32_t rows = 0, traits = 0, texts = 0, slots = 0;
};

const Tables& Ready() {
    static Tables t;
    if (t.rows) return t;
    constexpr uint32_t kTextSize = 0x40;
    uint32_t at = mem::AllocSystem(kCount * (2 * kRowSize + 16 + kTraitsSize + 2 * kTextSize) + 8);
    if (!at) return t;
    t.rows = at;
    t.slots = t.rows + 2 * kCount * kRowSize;
    t.traits = t.slots + (kPictures + 1) * 8;  // the last for the maps' and the dossier's
    t.texts = t.traits + kCount * kTraitsSize;
    for (uint32_t i = 0; i < kCount; i++) {
        uint32_t row = t.rows + i * kRowSize, host = kBotRows + kFighters[i].host * kRowSize;
        W32(row, kFirstPicture + i);
        W32(row + 4, kFirstText + i * 2);
        W32(row + 8, kFirstText + i * 2 + 1);
        W32(row + 12, kFirst + i);
        W32(row + kRowUnlocked, 1);
        W32(row + 20, R32(host + 20));
        uint32_t traits = kFighters[i].look == FighterLook::Mission ? kFighters[i].host : kTraitsOf;
        std::memcpy(&G<uint8_t>(t.traits + i * kTraitsSize), &G<uint8_t>(kTraits + traits * kTraitsSize), kTraitsSize);
        // the bot page's, the same with the round picture
        std::memcpy(&G<uint8_t>(row + kCount * kRowSize), &G<uint8_t>(row), kRowSize);
        W32(row + kCount * kRowSize, kFirstPicture + kCount + i);
        // GameText translates a text's parts too: only those that have a whole translation go through it
        const bool translated = kFirst + i >= kFirstTranslated;
        auto text = [&](const char* english) { return translated ? game::GameText(english) : std::string(english); };
        strncpy_s(&G<char>(t.texts + i * 2 * kTextSize), kTextSize, text(kFighters[i].name).c_str(), _TRUNCATE);
        strncpy_s(&G<char>(t.texts + (i * 2 + 1) * kTextSize), kTextSize, text(kFighters[i].about).c_str(), _TRUNCATE);
    }
    return t;
}

// the hosts' numbers in place of ours while it lives
class AsHosts {
public:
    AsHosts() {
        for (uint32_t i = 0; i < kEveryone; i++) {
            everyone_[i] = R32(kRecords + i * kRecordSize);
            if (Ours(everyone_[i])) W32(kRecords + i * kRecordSize, Host(everyone_[i]));
        }
        for (uint32_t i = 0; i < kMostBots; i++) {
            bots_[i] = G<uint8_t>(kBots + i * kBotSize);
            if (Ours(bots_[i])) G<uint8_t>(kBots + i * kBotSize) = uint8_t(Host(bots_[i]));
        }
    }
    ~AsHosts() {
        for (uint32_t i = 0; i < kEveryone; i++)
            if (Ours(everyone_[i])) W32(kRecords + i * kRecordSize, everyone_[i]);
        for (uint32_t i = 0; i < kMostBots; i++)
            if (Ours(bots_[i])) G<uint8_t>(kBots + i * kBotSize) = bots_[i];
    }
    AsHosts(const AsHosts&) = delete;
    AsHosts& operator=(const AsHosts&) = delete;

private:
    uint32_t everyone_[kEveryone];
    uint8_t bots_[kMostBots];
};

bool g_listing = false;  // the players' list is being filled
std::unordered_map<uint32_t, uint32_t> g_wears;  // objects seen in a match record, and their character's number
save::Keep g_keep{g_wears};

}  // namespace

namespace {

// the number of the character the object is, one of ours or 0
uint32_t Wears(uint32_t object) {
    if (!R32(kMultiplayer)) g_wears.clear();
    if (!object || !R32(kMultiplayer)) return 0;
    for (uint32_t i = 0; i < kEveryone; i++) {
        if (R32(kObjects + i * kRecordSize) == object) {
            uint32_t number = R32(kRecords + i * kRecordSize);
            return g_wears[object] = Ours(number) ? number : 0;
        }
    }
    // one left behind by a bot who came back, or a copy
    auto it = g_wears.find(object);
    return it != g_wears.end() ? it->second : 0;
}

}  // namespace

FighterLook game::PcFighterLook(uint32_t object) {
    uint32_t number = Wears(object);
    return number ? kFighters[number - kFirst].look : FighterLook::None;
}

int game::PcFighterSkin(uint32_t object) {
    uint32_t number = Wears(object);
    return number ? kFighters[number - kFirst].skin : -1;
}

namespace {

template <typename Is>
bool AnyoneIs(Is is) {
    for (uint32_t i = 0; i < kEveryone; i++)
        if (is(R32(kRecords + i * kRecordSize))) return true;
    for (uint32_t i = 0; i < kMostBots; i++)
        if (is(G<uint8_t>(kBots + i * kBotSize))) return true;
    return false;
}

}  // namespace

bool game::MissionSkinWorn(int skin) {
    return AnyoneIs([skin](uint32_t number) { return Ours(number) && kFighters[number - kFirst].skin == skin; });
}

bool game::CharacterWorn(uint32_t number) {
    return AnyoneIs([number](uint32_t n) { return n == number; });
}

void game::CopyPcFighter(uint32_t from, uint32_t to) { g_wears[to] = Wears(from); }

bool game::PcFightersHere() {
    for (const Fighter& f : kFighters)
        if (f.look == FighterLook::Pc && !HasXrayFile(f.body)) return false;
    return true;
}

bool game::SnowFighterHere() {
    for (const Fighter& f : kFighters)
        if (f.look == FighterLook::Snow && !HasXrayFile(f.body)) return false;
    return true;
}

bool game::PcFighterOffered(uint32_t number) { return Ours(number) && Offered(number); }

// The game marks Equinox completed in a byte the codename keeps (set by 0x7CBF0 as the mission is won). It gave the
// automatic Glock for it (pc_guns.cpp takes that away) and gives this now, to those who completed it before too.
// The menus of a match load less of a codename: 0x6ECD0 (its place in ebx, the parts wanted) without what it has done in the
// missions, Equinox among it, so its fighter stayed locked there. That one mark is looked up for it, and kept by its name.
static std::unordered_map<std::string, bool> g_equinox_of;
X86_EXTERN_FUNC(__imp__sub_0006ECD0);
X86_FUNC(sub_0006ECD0) {
    constexpr uint32_t kFindPart = 0x6EB30, kReadBits = 0x6B2E0;  // (its place in eax, the name in edi; length out) and (part, bit, out, bits)
    constexpr uint32_t kParts = 0x17C238, kPartCount = 0x17C230, kPartSize = 16, kPartOfMissions = 2;  // which it is, then its name
    constexpr uint32_t kHead = 64, kSeconds = 32, kCount = 8, kEach = 32 + 4;  // bits; the mark follows
    constexpr uint32_t kName = 0x17D558, kNameSize = 16;  // of the one it reads
    const uint32_t codename = ctx.ebx;
    __imp__sub_0006ECD0(ctx, base);
    static const uint32_t out = mem::AllocSystem(12), bit = out + 4, length = out + 8;
    const X86Context before = ctx;
    uint32_t missions = 0;
    for (uint32_t i = 0; i < R32(kPartCount); i++)
        if (R32(kParts + i * kPartSize) == kPartOfMissions) missions = R32(kParts + i * kPartSize + 4);
    ctx.eax = codename, ctx.edi = missions;
    if (const uint32_t part = kernel::CallGuest(ctx, kFindPart, {length})) {
        auto read = [&](uint32_t at, uint32_t bits) {
            W32(bit, at);
            kernel::CallGuest(ctx, kReadBits, {part, bit, out, bits});
            return R32(out);
        };
        const uint32_t count = read(kHead + kSeconds, kCount), mark = kHead + kSeconds + kCount + count * kEach;
        const std::string name(&G<char>(kName), strnlen(&G<char>(kName), kNameSize - 1));
        const bool done = mark < G<uint16_t>(length) * 8u && (read(mark, 1) & 1);
        if (std::exchange(g_equinox_of[name], done) != done) LOGR("fighters: codename %u has%s completed Equinox", codename & 0xFFFF, done ? "" : " not");
    }
    ctx = before;
}

bool game::SpaceDrakeEarned() {
    constexpr uint32_t kEquinoxCompleted = 0x1F65D2;
    return G<uint8_t>(kEquinoxCompleted) != 0;
}

// the first player's codename has completed it, or one loaded for those who share the screen
static bool CompletedByCodename() {
    constexpr uint32_t kJoined = 0x245240, kJoinSize = 0x10, kPeople = 4;  // the join page's records
    for (uint32_t i = 1; i < kPeople; i++)
        if (G<uint8_t>(kJoined + i * kJoinSize)) return std::ranges::any_of(g_equinox_of, [](const auto& of) { return of.second; });
    const auto of = g_equinox_of.find(game::Codename());
    return of != g_equinox_of.end() && of->second;
}

bool game::SpaceDrakeUnlocked() {
    constexpr uint32_t kAllUnlocked = 0x25D79E, kRewardsWon = 0x25D6E8;
    constexpr uint64_t kAllSkins = 0x00FFEFC000000000;  // the PARTY cheat's (cheats_screen.cpp)
    const uint64_t won = uint64_t(R32(kRewardsWon + 4)) << 32 | R32(kRewardsWon);
    return SpaceDrakeEarned() || CompletedByCodename() || G<uint8_t>(kAllUnlocked) || (won & kAllSkins) == kAllSkins;
}

bool game::RetroFightersHere() {
    return std::ranges::all_of(kFighters, [](const Fighter& f) { return !Imported(f) || RetroWarsFiles(f); });
}

uint32_t game::PcFighterStandIn(uint32_t number) {
    return Ours(number) && !Available(number) ? Host(number) : number;
}

// a mission character without its picture shows the game's own of the character it is made as
const char* game::PcFighterFace(uint32_t number) {
    if (!Ours(number)) return nullptr;
    const Fighter& f = kFighters[number - kFirst];
    if (f.look != FighterLook::Mission) return f.round;
    static std::array<int, kCount> there{};  // 0 not looked for, 1 there, 2 not
    int& t = there[number - kFirst];
    if (!t) t = HasXrayFile((std::string(f.round) + ".xrp").c_str()) ? 1 : 2;
    return t == 1 ? f.round : nullptr;
}

uint32_t game::PcFighterFaceOf(uint32_t number) {
    return Ours(number) && kFighters[number - kFirst].look == FighterLook::Mission ? Host(number) : number;
}

uint32_t game::PcFighterName(uint32_t number) {
    return Ours(number) ? PcFighterText(kFirstText + (number - kFirst) * 2) : 0;
}

uint32_t game::PcFighterText(uint32_t id) {
    if (id < kFirstText || id >= kFirstText + kCount * 2) return 0;
    const Tables& t = Ready();
    return t.texts ? t.texts + (id - kFirstText) * 0x40 : 0;
}

void game::ListPcFighters(X86Context& ctx, uint32_t widget, uint32_t message) {
    if (!g_listing || message != kRowsDone || !Ready().rows) return;
    g_listing = false;
    const X86Context before = ctx;
    for (uint32_t i = 0; i < kCount; i++) {
        if (Offered(kFirst + i))
            kernel::CallGuest(ctx, 0x72630, {widget, kAddRow, PcFighterText(kFirstText + i * 2), kFirst + i});
    }
    ctx = before;
}

// a player's list of characters filled, cdecl (page, player)
X86_EXTERN_FUNC(__imp__sub_0007F3D0);
X86_FUNC(sub_0007F3D0) {
    g_listing = true;
    game::bots::OpenList open(ctx, ctx.esp + 4);
    __imp__sub_0007F3D0(ctx, base);
    g_listing = false;
}

// a row by its number, cdecl (rows, number, count)
X86_EXTERN_FUNC(__imp__sub_0007CF70);
X86_FUNC(sub_0007CF70) {
    uint32_t rows = R32(ctx.esp + 4), number = R32(ctx.esp + 8);
    if ((rows == kPlayerRows || rows == kBotRows) && Ours(number) && Ready().rows) {
        uint32_t i = number - kFirst + (rows == kPlayerRows ? kCount : 0);
        kernel::Return(ctx, Ready().rows + i * kRowSize, 0);
        return;
    }
    if (uint32_t map = game::PcMapRow(rows, number)) {
        kernel::Return(ctx, map, 0);
        return;
    }
    if (uint32_t mode = game::GunGameRow(rows, number)) return kernel::Return(ctx, mode, 0);
    __imp__sub_0007CF70(ctx, base);
}

// a character's traits, cdecl (number)
X86_EXTERN_FUNC(__imp__sub_0001A250);
X86_FUNC(sub_0001A250) {
    uint32_t number = R32(ctx.esp + 4);
    if (Ours(number) && Ready().traits) {
        kernel::Return(ctx, Ready().traits + (number - kFirst) * kTraitsSize, 0);
        return;
    }
    __imp__sub_0001A250(ctx, base);
}

// a message to a widget of a page, cdecl (page, id, message, a, b): the range of a bot's choice, set once the page has
// its copy of the rows
X86_EXTERN_FUNC(__imp__sub_00072820);
X86_FUNC(sub_00072820) {
    if (R32(ctx.esp + 8) == kBotChoice && R32(ctx.esp + 12) == kSetRange && R32(ctx.esp + 20) == kFirst - 1 &&
        Ready().rows) {
        // the dial's row is the number the bot gets (0x8AC5B), so each keeps its own row: up to the last there, one
        // missing before it shows barred
        uint32_t last = kFirst - 1;
        for (uint32_t i = 0; i < kCount; i++)
            if (Offered(kFirst + i)) last = kFirst + i;
        for (uint32_t number = kFirst; number <= last; number++) {
            uint32_t row = kShownRows + number * kRowSize;
            std::memcpy(&G<uint8_t>(row), &G<uint8_t>(Ready().rows + (kCount + number - kFirst) * kRowSize), kRowSize);
            W32(row + kRowUnlocked, Offered(number) ? R32(kShownRows + kTraitsOf * kRowSize + kRowUnlocked) : 0);
        }
        W32(ctx.esp + 20, last);
    }
    game::NoteStatsMessage(ctx);
    if (game::TellGunGamePoints(ctx)) return;
    game::TellWeaponSets(ctx, base, __imp__sub_00072820);
}

// the page of everyone in the match to come, which reads the bots' rows by number: ours where the next table starts
X86_EXTERN_FUNC(__imp__sub_000891E0);
X86_FUNC(sub_000891E0) {
    uint8_t saved[kCount * kRowSize];
    bool ready = Ready().rows != 0;
    if (ready) {
        std::memcpy(saved, &G<uint8_t>(kPastBotRows), sizeof saved);
        std::memcpy(&G<uint8_t>(kPastBotRows), &G<uint8_t>(Ready().rows), sizeof saved);
    }
    game::LanLobby(ctx, base, [](X86Context& c, uint8_t* b) {
        game::GunGameLimit points;  // told there
        __imp__sub_000891E0(c, b);
    });
    if (ready) std::memcpy(&G<uint8_t>(kPastBotRows), saved, sizeof saved);
}

// marks whose characters the level loads
X86_EXTERN_FUNC(__imp__sub_0001A1E0);
X86_FUNC(sub_0001A1E0) {
    AsHosts hosts;
    __imp__sub_0001A1E0(ctx, base);
}

// makes a player
X86_EXTERN_FUNC(__imp__sub_000ACAB0);
X86_FUNC(sub_000ACAB0) {
    AsHosts hosts;
    __imp__sub_000ACAB0(ctx, base);
}

// makes a bot, cdecl (number in the match, ..., its settings the fifth): its record's character is set from them
X86_EXTERN_FUNC(__imp__sub_0001B170);
X86_FUNC(sub_0001B170) {
    uint32_t who = G<uint16_t>(ctx.esp + 4), settings = R32(ctx.esp + 20);
    uint32_t number = settings ? G<uint8_t>(settings + 0x10) : 0;
    if (!Ours(number) || who >= kEveryone) {
        __imp__sub_0001B170(ctx, base);
        return;
    }
    G<uint8_t>(settings + 0x10) = uint8_t(Host(number));
    __imp__sub_0001B170(ctx, base);
    G<uint8_t>(settings + 0x10) = uint8_t(number);
    W32(kRecords + who * kRecordSize, number);
}

namespace {

// a picture of the maps' or modes' menu or the dossier by its id: its file, "" for any other, and the game's without it
struct OwnPicture {
    std::string file;
    uint32_t host = 0;
};
OwnPicture PictureOf(uint32_t id) {
    if (id == game::kGunGamePicture) return {game::kGunGamePictureName, game::GunGameHostPicture()};
    if (id == game::kInfectionPicture) return {game::kInfectionPictureName, game::GunGameHostPicture()};
    if (id == game::kChamberPicture) return {game::kChamberPictureName, game::GunGameHostPicture()};
    if (id == game::kBombPicture) return {game::kBombPictureName, game::GunGameHostPicture()};
    if (id == game::kSharpshooterPicture) return {game::kSharpshooterPictureName, game::GunGameHostPicture()};
    if (const char* weapon = game::DossierPicture(id)) return {weapon, game::DossierHostPicture(id)};
    return {game::PcMapPicture(id), game::PcMapHostPicture()};
}

}  // namespace

// a loaded picture by its id, cdecl (id): its slot, width and height, 0 for one not loaded
X86_EXTERN_FUNC(__imp__sub_0006B500);
X86_FUNC(sub_0006B500) {
    if (uint32_t key = game::KeyTexture(R32(ctx.esp + 4))) return kernel::Return(ctx, key, 0);
    uint32_t i = R32(ctx.esp + 4) - kFirstPicture;
    const auto [own, own_host] = PictureOf(R32(ctx.esp + 4));
    if (i >= kPictures && own.empty()) {
        __imp__sub_0006B500(ctx, base);
        return;
    }
    const X86Context before = ctx;
    uint32_t host = kernel::CallGuest(ctx, 0x6B500, {own.empty() ? HostPicture(i) : own_host});
    const Fighter& fighter = kFighters[i % kCount];
    const char* file = !own.empty() ? own.c_str() : i < kCount ? fighter.picture : fighter.round;
    uint32_t slot = host ? game::PictureFromFile(ctx, file, R32(host)) : 0;
    ctx = before;
    uint32_t ours = Ready().slots + (own.empty() ? i : kPictures) * 8;
    if (slot) {
        W32(ours, slot);
        W32(ours + 4, R32(host + 4));  // made in the host's size
    }
    kernel::Return(ctx, slot ? ours : host, 0);
}

// the sprite's picture by what 0x6B500 found, all of it, as 0x6B670 sets it
void ShowPicture(uint32_t sprite, uint32_t found) {
    W32(sprite + 0x0C, R32(found));
    for (uint32_t size : {0x28, 0x2C, 0x34}) W32(sprite + size, R32(found + 4));  // u16 width and height
}

// a menu's sprite given a picture, cdecl (sprite, id): the host's, then ours in its slot
X86_EXTERN_FUNC(__imp__sub_0006B670);
X86_FUNC(sub_0006B670) {
    uint32_t sprite = R32(ctx.esp + 4), id = R32(ctx.esp + 8), i = id - kFirstPicture;
    if (uint32_t found = game::KeyTexture(id)) {
        ShowPicture(sprite, found);
        return kernel::Return(ctx, 1, 0);
    }
    const auto [own, own_host] = PictureOf(id);
    if (i >= kPictures && own.empty()) {
        __imp__sub_0006B670(ctx, base);
        return;
    }
    const X86Context before = ctx;
    uint32_t picture = kernel::CallGuest(ctx, 0x6B500, {id});
    uint32_t slot = picture ? R32(picture) : 0;
    ctx = before;
    W32(ctx.esp + 8, own.empty() ? HostPicture(i) : own_host);
    __imp__sub_0006B670(ctx, base);
    if (slot) W32(sprite + 0x0C, slot);
}

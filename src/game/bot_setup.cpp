#include "game/bot_setup.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <optional>
#include <random>

#include "common/match_slots.h"
#include "game/pc_content.h"
#include "game/pc_fighters.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using game::bots::Level;
using game::bots::Sides;
namespace slots = match_slots;

constexpr int kMost = int(slots::kMenuComputers);

// a bot's record: a character's traits (0x1A250), then what the menus add
constexpr uint32_t kAccuracyAt = 0x00;  // byte: how far off it shoots
constexpr uint32_t kAggressionAt = 0x02, kHealthAt = 0x04;  // words
constexpr uint32_t kSpeedAt = 0x06, kReactionAt = 0x07, kRecoveryAt = 0x08;
constexpr uint32_t kPhoenixAt = 0x09;  // a trait: not one of MI6's
constexpr uint32_t kPersonalityAt = 0x0B;
constexpr uint32_t kOpenAt = 0x0D;  // a trait: the menus may change the others
constexpr uint32_t kTraitsSize = 0x0E;
constexpr uint32_t kPlays = 0x0E, kTeam = 0x0F, kWho = slots::kSetupCharacter, kEdited = 0x11;
constexpr uint32_t kSetUp = 0x245280, kCount = 0x245281;  // bytes: whether the records are to be used, and of how many

constexpr uint32_t kTraitsOf = 0x1A250;       // (character)
constexpr uint32_t kCharacterRow = 0x7CF70;   // (rows, character, count)
constexpr uint32_t kCharacterRows = 0x17C8E0, kCharacters = 29;
constexpr uint32_t kRowName = 0x04, kRowUnlocked = 0x10;
constexpr uint32_t kTextOf = 0x6D460;         // (id, 0)
constexpr uint32_t kAllUnlocked = 0x25D79E;   // byte
// (profile, 0xFF for all of them): puts the rewards won into the rows' unlocked bytes, which only the player's own
// character page did before, so a bot could not be Scaramanga and the others that are won
constexpr uint32_t kApplyUnlocks = 0x7C680;
constexpr uint32_t kBonds[] = {0, 12, 14};    // in his suits: the game has one of him in a match
constexpr uint32_t kMi6Taken = 0x2456B0;      // byte: without teams the one of MI6, a player + 1 or a bot from 10
constexpr uint32_t kBondTaken = 0x2456B1;     // byte: by a player + 1, or by a bot from 10
constexpr uint32_t kFirstBotOwner = 10;
constexpr uint32_t kIsMi6 = 0x7EAE0;           // (character): one of MI6's own

constexpr uint32_t kMode = 0x26003C, kTeamMode = 0x20000000;
constexpr uint32_t kJoined = 0x245240, kJoinSize = 0x10, kJoinTeam = 4, kJoinCharacter = 8, kPlaces = 4;

constexpr uint8_t kLineUp[kMost] = {8, 4, 11, 1, 5, 2, 3, 9};  // who they are if nobody is to choose from

constexpr int kAccuracies[] = {8, 5, 3, 1};
constexpr int kAggressions[] = {2, 3, 4};
constexpr int kSpeeds[] = {0, 1, 2};
constexpr int kReactions[] = {50, 75, 100, 125, 150, 175, 200};
constexpr int kRecoveries[] = {200, 175, 150, 125, 100, 75, 50};
constexpr int kHealths[] = {50, 75, 100, 125, 150, 175, 200, 250, 300};
constexpr int kPersonalities[] = {0, 1, 2, 3, 4, 5, 6, 7, 8};
constexpr uint8_t kPlayerSpeed = 1;  // a player's, without a handicap
constexpr uint16_t kPlayerHealth = 100;

struct Ladder {
    uint32_t at;
    bool word;
    const int* steps;
    int count;
    int easier, harder;  // how many steps a difficulty moves it
};
#define LADDER(at, word, steps, easier, harder) {at, word, steps, int(std::size(steps)), easier, harder}
constexpr Ladder kLadders[game::bots::kSkills] = {
    LADDER(kPersonalityAt, false, kPersonalities, 0, 0), LADDER(kAccuracyAt, false, kAccuracies, -1, 1),
    LADDER(kAggressionAt, true, kAggressions, -1, 1),    LADDER(kSpeedAt, false, kSpeeds, 0, 0),
    LADDER(kReactionAt, false, kReactions, -1, 2),       LADDER(kRecoveryAt, false, kRecoveries, -2, 1),
    LADDER(kHealthAt, true, kHealths, -1, 0),
};
#undef LADDER

Sides g_sides = Sides::Even;
std::array<bool, kMost> g_mi6{};
Level g_new_level = Level::Default;  // the last one chosen for all, which those added later get too
std::array<bool, kMost> g_by_hand{};  // its character was chosen by hand: it comes back with it
std::array<bool, kMost> g_mixed{};   // set up as one of the mixed

// While all have a player's speed and health, the records have those, and here are the bots' own for when they are wanted
// again. Until it is chosen by hand, the mixed have a player's and others their own.
struct Body {
    uint8_t speed = 0;
    uint16_t health = 0;
};
std::array<std::optional<Body>, kMost> g_own{};
std::optional<bool> g_as_player;

std::mt19937& Dice() {
    static std::mt19937 dice{std::random_device{}()};
    return dice;
}
int Roll(int sides) { return int(Dice()() % uint32_t(sides)); }

uint32_t Record(int bot) { return slots::kSetup + uint32_t(bot) * slots::kSetupSize; }

int Read(uint32_t traits, const Ladder& l) { return l.word ? G<uint16_t>(traits + l.at) : G<uint8_t>(traits + l.at); }
void Write(uint32_t traits, const Ladder& l, int step) {
    int value = l.steps[std::clamp(step, 0, l.count - 1)];
    if (l.word) G<uint16_t>(traits + l.at) = uint16_t(value);
    else G<uint8_t>(traits + l.at) = uint8_t(value);
}
int StepOf(int value, const Ladder& l) {
    int best = 0;
    for (int i = 1; i < l.count; i++)
        if (std::abs(l.steps[i] - value) < std::abs(l.steps[best] - value)) best = i;
    return best;
}
int StepIn(uint32_t traits, const Ladder& l) { return StepOf(Read(traits, l), l); }

uint32_t Traits(X86Context& ctx, uint32_t character) { return kernel::CallGuest(ctx, kTraitsOf, {character}); }
bool OwnSideMi6(X86Context& ctx, uint32_t character) { return !G<uint8_t>(Traits(ctx, character) + kPhoenixAt); }

// not one the game has set up anew since, as its quick start does
bool Mixed(int bot) { return g_mixed[size_t(bot)] && G<uint8_t>(Record(bot) + kEdited); }

// a bot's own speed and health are in its record, for them to be read or changed
void ShowOwn(int bot) {
    std::optional<Body>& own = g_own[size_t(bot)];
    const uint32_t record = Record(bot);
    if (own && G<uint8_t>(record + kEdited)) G<uint8_t>(record + kSpeedAt) = own->speed, G<uint16_t>(record + kHealthAt) = own->health;
    own.reset();
}

// and what it is to play with, after any change
void Fit() {
    const bool as_player = game::bots::AsPlayer();
    for (int i = 0; i < kMost; i++) {
        const uint32_t record = Record(i);
        ShowOwn(i);
        uint8_t& edited = G<uint8_t>(record + kEdited);
        if (!as_player || (!edited && i >= game::bots::Count())) continue;
        if (!edited) edited = 1, g_mixed[size_t(i)] = false;  // the game's quick start's
        g_own[size_t(i)] = Body{G<uint8_t>(record + kSpeedAt), G<uint16_t>(record + kHealthAt)};
        G<uint8_t>(record + kSpeedAt) = kPlayerSpeed, G<uint16_t>(record + kHealthAt) = kPlayerHealth;
    }
}

int OwnStep(int bot, const Ladder& l) {
    const std::optional<Body>& own = g_own[size_t(bot)];
    if (own && l.at == kSpeedAt) return StepOf(own->speed, l);
    if (own && l.at == kHealthAt) return StepOf(own->health, l);
    return StepIn(Record(bot), l);
}

int StepAt(uint32_t traits, const Ladder& l, Level level) {
    int by = level == Level::Easy ? l.easier : level == Level::Hard ? l.harder : 0;
    return std::clamp(StepIn(traits, l) + by, 0, l.count - 1);
}

bool IsBond(uint32_t character) { return std::ranges::find(kBonds, character) != std::end(kBonds); }

uint32_t RowOf(X86Context& ctx, uint32_t character) {
    return kernel::CallGuest(ctx, kCharacterRow, {kCharacterRows, character, kCharacters});
}

// whether Bond is free for this one: a player + 1, or a bot from 10
bool BondFreeFor(uint32_t one) {
    uint8_t owner = G<uint8_t>(kBondTaken);
    return !owner || owner == one;
}
bool BondFree(int bot) { return BondFreeFor(kFirstBotOwner + uint32_t(bot)); }

// Without teams the game has one person of MI6's (the rules page refuses "good players playing against each other"):
// whether one besides this place is, as the character page marks them (0x888FF)
bool Mi6TakenBesides(int place) {
    for (int i = 0; i < int(kPlaces); i++) {
        uint32_t joined = kJoined + uint32_t(i) * kJoinSize;
        if (i != place && G<uint8_t>(joined) && R32(joined + kJoinTeam)) return true;
    }
    return false;
}

// those to choose from, in the menus' order, for a bot or for a person (place + 1 as kBondTaken has it)
std::vector<uint32_t> Offered(X86Context& ctx, int bot, uint32_t person = 0) {
    std::vector<uint32_t> all;
    constexpr uint32_t kEveryProfile = 0xFF;
    kernel::CallGuest(ctx, kApplyUnlocks, {kEveryProfile});
    for (uint32_t c = 0; c < kCharacters || game::PcFighterName(c); c++) {
        if (c >= kCharacters && !game::PcFighterOffered(c)) continue;
        uint32_t row = RowOf(ctx, c);
        if (!row || !(G<uint8_t>(row + kRowUnlocked) || G<uint8_t>(kAllUnlocked))) continue;
        if (IsBond(c) && !(person ? BondFreeFor(person) : BondFree(bot))) continue;
        if (person && !game::bots::TeamGame() && OwnSideMi6(ctx, c) && Mi6TakenBesides(person - 1)) continue;
        all.push_back(c);
    }
    return all;
}

void Name(X86Context& ctx, int bot) {
    uint32_t row = RowOf(ctx, G<uint8_t>(Record(bot) + kWho));
    uint32_t text = row ? kernel::CallGuest(ctx, kTextOf, {R32(row + kRowName), 0}) : 0;
    if (!text) return;
    constexpr size_t kNameSize = 32;
    char* name = &G<char>(slots::kRecords + (slots::kPeople + uint32_t(bot)) * slots::kSize);
    size_t length = strnlen(&G<char>(text), kNameSize - 1);
    std::memmove(name, &G<char>(text), length);
    name[length] = 0;
}

void ShareBond() {
    uint8_t& owner = G<uint8_t>(kBondTaken);
    if (owner && owner < kFirstBotOwner) return;
    owner = 0;
    for (int i = 0; i < game::bots::Count(); i++)
        if (IsBond(G<uint8_t>(Record(i) + kWho))) owner = uint8_t(kFirstBotOwner + uint32_t(i));
}

void Become(X86Context& ctx, int bot, uint32_t character, Level level) {
    uint32_t record = Record(bot);
    std::memcpy(&G<uint8_t>(record), &G<uint8_t>(Traits(ctx, character)), kTraitsSize);
    G<uint8_t>(record + kWho) = uint8_t(character);
    g_own[size_t(bot)].reset();
    if (!G<uint8_t>(record + kEdited)) g_mixed[size_t(bot)] = g_new_level == Level::Other;
    G<uint8_t>(record + kEdited) = 1;
    game::bots::SetLevel(ctx, bot, level);
    Name(ctx, bot);
    ShareBond();
}

// for a bot added: anyone who does not play yet, but Bond
uint32_t Newcomer(X86Context& ctx, int bots) {
    std::vector<uint32_t> free;
    for (uint32_t character : Offered(ctx, -1)) {
        bool here = IsBond(character);
        for (int i = 0; i < bots; i++) here |= G<uint8_t>(Record(i) + kWho) == character;
        if (!here) free.push_back(character);
    }
    if (!free.empty()) return free[size_t(Roll(int(free.size())))];
    for (uint32_t character : kLineUp) {
        bool here = false;
        for (int i = 0; i < bots; i++) here |= G<uint8_t>(Record(i) + kWho) == character;
        if (!here) return character;
    }
    return kLineUp[bots];
}

Level KeptLevel(X86Context& ctx, int bot) {
    Level level = game::bots::LevelOf(ctx, bot);
    return level == Level::Other ? Level::Default : level;
}

}  // namespace

namespace game::bots {

int Most() { return kMost; }

int Count() {
    int count = 0;
    while (count < kMost && G<uint8_t>(Record(count) + kPlays)) count++;
    return count;
}

void SetCount(X86Context& ctx, int count) {
    count = std::clamp(count, 0, kMost);
    for (int i = Count(); i < count; i++) {
        uint32_t record = Record(i);
        // one chosen by hand comes back as it was
        bool kept = g_by_hand[size_t(i)] && G<uint8_t>(record + kEdited) && (!IsBond(G<uint8_t>(record + kWho)) || BondFree(i));
        if (kept) Name(ctx, i);
        else Become(ctx, i, Newcomer(ctx, i), g_new_level == Level::Other ? Level(Roll(kLevels)) : g_new_level);
        G<uint8_t>(record + kPlays) = 1;
    }
    for (int i = count; i < int(slots::kComputers); i++) G<uint8_t>(Record(i) + kPlays) = 0;
    G<uint8_t>(kSetUp) = 1;
    G<uint8_t>(kCount) = uint8_t(count);
    kernel::W32(slots::kComputerCount, uint32_t(count));
    ShareBond();
    Settle(ctx);
}

void Remove(X86Context& ctx, int bot) {
    int count = Count();
    if (bot < 0 || bot >= count) return;
    uint8_t gone[slots::kSetupSize];
    std::memcpy(gone, &G<uint8_t>(Record(bot)), sizeof gone);
    for (int i = bot; i + 1 < count; i++) std::memcpy(&G<uint8_t>(Record(i)), &G<uint8_t>(Record(i + 1)), sizeof gone);
    std::memcpy(&G<uint8_t>(Record(count - 1)), gone, sizeof gone);
    std::rotate(g_mi6.begin() + bot, g_mi6.begin() + bot + 1, g_mi6.begin() + count);  // and their sides
    std::rotate(g_mixed.begin() + bot, g_mixed.begin() + bot + 1, g_mixed.begin() + count);
    std::rotate(g_own.begin() + bot, g_own.begin() + bot + 1, g_own.begin() + count);
    std::rotate(g_by_hand.begin() + bot, g_by_hand.begin() + bot + 1, g_by_hand.begin() + count);
    g_by_hand[size_t(count - 1)] = false;
    SetCount(ctx, count - 1);
    for (int i = bot; i < count - 1; i++) Name(ctx, i);
}

uint32_t Character(int bot) { return G<uint8_t>(Record(bot) + kWho); }

bool Fixed(X86Context& ctx, int bot) { return !G<uint8_t>(Traits(ctx, Character(bot)) + kOpenAt); }

void ChangeCharacter(X86Context& ctx, int bot, int step) {
    std::vector<uint32_t> all = Offered(ctx, bot);
    if (all.empty()) return;
    auto now = std::ranges::find(all, Character(bot));
    int at = now == all.end() ? 0 : int(now - all.begin()) + step, count = int(all.size());
    Become(ctx, bot, all[size_t((at % count + count) % count)], KeptLevel(ctx, bot));
    g_by_hand[size_t(bot)] = true;
    Settle(ctx);
}

void Shuffle(X86Context& ctx) {
    std::vector<uint32_t> pools[2];  // MI6's second; without teams all are in the first
    auto fill = [&](int side) {
        for (uint32_t c : Offered(ctx, -1))
            if (!IsBond(c) && (!TeamGame() || OwnSideMi6(ctx, c) == (side == 1))) pools[side].push_back(c);
        std::ranges::shuffle(pools[side], Dice());
    };
    for (int i = 0; i < kMost; i++) {  // and those taken out, not to come back as one of these
        if (!G<uint8_t>(Record(i) + kEdited)) continue;
        int side = TeamGame() && g_mi6[size_t(i)];
        if (pools[side].empty()) fill(side);
        if (pools[side].empty()) continue;
        uint32_t character = pools[side].back();
        pools[side].pop_back();
        Become(ctx, i, character, KeptLevel(ctx, i));
    }
}

Level LevelOf(X86Context& ctx, int bot) {
    uint32_t traits = Traits(ctx, Character(bot));
    for (Level level : {Level::Default, Level::Easy, Level::Hard}) {
        bool same = true;
        for (int s = kAccuracy; s < kSkills; s++) same &= OwnStep(bot, kLadders[s]) == StepAt(traits, kLadders[s], level);
        if (same) return level;
    }
    return Level::Other;
}

void SetLevel(X86Context& ctx, int bot, Level level) {
    uint32_t traits = Traits(ctx, Character(bot)), record = Record(bot);
    ShowOwn(bot);
    for (int s = kAccuracy; s < kSkills; s++) Write(record, kLadders[s], StepAt(traits, kLadders[s], level));
    Fit();
}

Level LevelOfAll(X86Context& ctx) {
    int count = Count();
    if (!count) return g_new_level;
    for (int i = 0; i < count; i++)
        if (Mixed(i)) return Level::Other;
    Level first = LevelOf(ctx, 0);
    for (int i = 1; i < count; i++)
        if (LevelOf(ctx, i) != first) return Level::Other;
    return first;
}

bool AsPlayer() {
    if (g_as_player) return *g_as_player;
    const int count = Count();
    for (int i = 0; i < count; i++)
        if (Mixed(i)) return true;
    return !count && g_new_level == Level::Other;
}

void SetAsPlayer(bool as_player) {
    g_as_player = as_player;
    Fit();
}

// mixed, each level comes as often as the others; those taken out get it too, for when they are back
void SetLevelOfAll(X86Context& ctx, Level level) {
    g_new_level = level;
    int levels[kMost], first = Roll(kLevels);
    for (int i = 0; i < kMost; i++) levels[i] = level == Level::Other ? (first + i) % kLevels : int(level);
    if (level == Level::Other) std::ranges::shuffle(levels, levels + Count(), Dice());
    for (int i = 0; i < kMost; i++) {
        uint8_t& edited = G<uint8_t>(Record(i) + kEdited);
        if (!edited && i >= Count()) continue;
        edited = 1;  // those of the game's quick start are not
        g_mixed[size_t(i)] = level == Level::Other;
        SetLevel(ctx, i, Level(levels[i]));
    }
}

int SkillStep(int bot, Skill skill) { return StepIn(Record(bot), kLadders[skill]); }
int SkillSteps(Skill skill) { return kLadders[skill].count; }

void ChangeSkill(X86Context& ctx, int bot, Skill skill, int step) {
    if (Fixed(ctx, bot) || (AsPlayer() && OfBody(skill))) return;
    const Ladder& l = kLadders[skill];
    Write(Record(bot), l, (SkillStep(bot, skill) + step + l.count) % l.count);
}

void GiveSkillsToAll(X86Context& ctx, int bot) {
    for (int i = 0; i < Count(); i++) ShowOwn(i);
    for (int i = 0; i < Count(); i++) {
        if (i == bot || Fixed(ctx, i)) continue;
        for (int s = kAccuracy; s < kSkills; s++) Write(Record(i), kLadders[s], SkillStep(bot, Skill(s)));
    }
    Fit();
}

bool TeamGame() { return R32(kMode) & kTeamMode; }
bool OnMi6(int bot) { return g_mi6[size_t(bot)]; }
Sides SidesNow() { return g_sides; }

int PeopleOn(bool mi6) {
    int count = 0;
    for (uint32_t i = 0; i < slots::kPeople; i++) {
        uint32_t joined = kJoined + i * kJoinSize;
        count += G<uint8_t>(joined) && (R32(joined + kJoinTeam) != 0) == mi6;
    }
    return count;
}

void ChangeSide(X86Context& ctx, int bot) {
    g_sides = Sides::Other;
    g_mi6[size_t(bot)] = !g_mi6[size_t(bot)];
    Settle(ctx);
}

void PutOnSide(int bot, bool mi6) {
    if (bot < 0 || bot >= Count() || g_mi6[size_t(bot)] == mi6) return;
    g_sides = Sides::Other;
    g_mi6[size_t(bot)] = mi6;
    G<uint8_t>(Record(bot) + kTeam) = TeamGame() && mi6;
}

void SetSides(X86Context& ctx, Sides sides) {
    g_sides = sides;
    Settle(ctx);
}

// Even puts MI6's own characters on MI6 first. Without teams the game would refuse two of MI6's in a match, so no side
// is told then; all fight all either way.
void Settle(X86Context& ctx) {
    int count = Count();
    if (g_sides == Sides::Mi6 || g_sides == Sides::Phoenix) g_mi6.fill(g_sides == Sides::Mi6);
    if (g_sides == Sides::Even) {
        int lead = count + PeopleOn(false) - PeopleOn(true);
        int left = std::clamp(lead / 2, 0, count);
        g_mi6.fill(false);
        for (bool own : {true, false}) {
            for (int i = 0; i < count && left; i++) {
                if (g_mi6[size_t(i)] || OwnSideMi6(ctx, Character(i)) != own) continue;
                g_mi6[size_t(i)] = true;
                left--;
            }
        }
    }
    for (int i = 0; i < count; i++) G<uint8_t>(Record(i) + kTeam) = TeamGame() && g_mi6[size_t(i)];
    Fit();
}

std::string CharacterName(X86Context& ctx, uint32_t character) {
    uint32_t row = RowOf(ctx, character);
    uint32_t text = row ? kernel::CallGuest(ctx, kTextOf, {R32(row + kRowName), 0}) : 0;
    return text ? std::string(&G<char>(text), strnlen(&G<char>(text), 31)) : std::string();
}

uint32_t PersonCharacter(int place) { return R32(kJoined + uint32_t(place) * kJoinSize + kJoinCharacter); }

// as the bots' own: the next one unlocked, Bond only while nobody else is him
void ChangePersonCharacter(X86Context& ctx, int place, int step) {
    uint32_t me = uint32_t(place) + 1;
    std::vector<uint32_t> all = Offered(ctx, -1, me);
    if (all.empty()) return;
    auto now = std::ranges::find(all, PersonCharacter(place));
    int at = now == all.end() ? 0 : int(now - all.begin()) + step, count = int(all.size());
    uint32_t character = all[size_t((at % count + count) % count)];
    uint32_t joined = kJoined + uint32_t(place) * kJoinSize;
    kernel::W32(joined + kJoinCharacter, character);
    // as the character page does (0x888FF): without teams the side is the character's, and an MI6 one is noted
    if (!TeamGame()) {
        bool mi6 = kernel::CallGuest(ctx, kIsMi6, {character}) & 0xFF;
        kernel::W32(joined + kJoinTeam, mi6);
        uint8_t& taken = G<uint8_t>(kMi6Taken);
        if (mi6) taken = uint8_t(me);
        else if (taken == me) taken = 0;
    }
    uint8_t& owner = G<uint8_t>(kBondTaken);
    if (IsBond(character)) owner = uint8_t(me);
    else if (owner == me) owner = 0;
    Settle(ctx);
}

void SetPersonTeam(X86Context& ctx, int place, bool mi6) {
    kernel::W32(kJoined + uint32_t(place) * kJoinSize + kJoinTeam, mi6 ? 1 : 0);
    Settle(ctx);
}

bool PersonOnMi6(int place) { return R32(kJoined + uint32_t(place) * kJoinSize + kJoinTeam) != 0; }

OpenList::OpenList(X86Context& ctx, uint32_t args) : ctx_(ctx) {
    if (TeamGame()) return;
    args_ = args;
    uint32_t player = R32(args + 4);
    // Bond is taken by another player, or by a bot: the MI6 place stands for his here, the others are Phoenix's for now
    bool bond = false;
    for (uint32_t i = 0; i < kPlaces; i++) {
        uint32_t joined = kJoined + i * kJoinSize;
        bond |= i != player && G<uint8_t>(joined) && IsBond(R32(joined + kJoinCharacter));
    }
    for (int i = 0; i < Count(); i++) bond |= IsBond(Character(i));
    owner_ = G<uint8_t>(kMi6Taken);
    G<uint8_t>(kMi6Taken) = bond ? 0xFF : 0;
    barred_ = R32(args + 8);
    kernel::W32(args + 8, 0);
    for (uint32_t c = 0; c < kCharacters || game::PcFighterName(c); c++) {
        if (IsBond(c) || (c >= kCharacters && !game::PcFighterOffered(c))) continue;
        uint32_t traits = Traits(ctx, c);
        if (!traits || G<uint8_t>(traits + kPhoenixAt)) continue;
        G<uint8_t>(traits + kPhoenixAt) = 1;
        turned_.push_back(traits);
    }
}

OpenList::~OpenList() {
    if (!args_) return;
    for (uint32_t traits : turned_) G<uint8_t>(traits + kPhoenixAt) = 0;
    kernel::W32(args_ + 8, barred_);
    G<uint8_t>(kMi6Taken) = owner_;
}

}  // namespace game::bots

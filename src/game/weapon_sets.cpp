// PC Weapons and Custom among the multiplayer weapon sets. The game keeps either as Random, whose five weapons it picks
// anew for each match and which are ours instead. Custom's are picked on the Player Mods page itself: confirmed with
// Custom chosen, it opens again with a weapon in each of its five rows and in a sixth of ours. The sixth weapon is the
// word after the set's five, which the game leaves empty; it counts to five everywhere, so what it does with the others
// is done for it here. The action key (X on a controller) opens the set the page has chosen the same way, whichever it is.
// Each keeps what is changed in it until the game is closed, as Random to the game, and the reload key (Y) takes it back.
// While the page shows the mods, the sixth row and a seventh are ours: whether the match has the radar, and whether a
// better weapon picked up is taken out, for everyone in it whatever their own profile says.
#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/app.h"
#include "common/menu.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/gun_game.h"
#include "game/menu_widgets.h"
#include "game/pc_guns.h"
#include "game/pc_maps.h"
#include "game/weapon_places.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kLevel = 0x1F6588;
constexpr uint32_t kWeaponSet = 0x26004C;
constexpr uint32_t kRandomSet = 10;
constexpr uint32_t kSetWeapons = 0x17E5D8;     // 5 words each, Random's the last
constexpr uint32_t kRandomWeapons = 0x17E63C;  // 5 words: the starting weapon first; then an unused one
constexpr uint32_t kGamePlaces = 5, kPlaces = 6;
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C;
constexpr uint32_t kRecordBase = 0x02;  // word: the weapon it is a mode of
constexpr uint32_t kRecordName = 0x38;

constexpr uint32_t kText = 0x6D460;        // (id, 0)
constexpr uint32_t kTellWidget = 0x72820;  // (page, id, message, a, b)
constexpr uint32_t kTell = 0x72630;        // (widget, message, a, b)
constexpr uint32_t kTellMenus = 0x92C40;   // (a player's menus, message, a, b)
constexpr uint32_t kMenus = 0x25F1D0;
constexpr uint32_t kMenusSize = 0x1D8;

// messages
constexpr uint32_t kAddRow = 0x10;  // text, value
constexpr uint32_t kClearRows = 0x17;
constexpr uint32_t kSetText = 0x18;
constexpr uint32_t kSelect = 0x1E;  // value
constexpr uint32_t kFocus = 0x22;   // 0, widget
constexpr uint32_t kSelected = 0x35;
constexpr uint32_t kOpenPage = 0x44;  // id, 0 for a page to come back from
constexpr uint32_t kConfirmed = 0x4B;
constexpr uint32_t kOpened = 0x4C;
constexpr uint32_t kGoBack = 0x5F;

// the Player Mods page, its rows from the top and where the game keeps what they choose
constexpr uint32_t kModsPage = 0x40000017;
constexpr uint32_t kSetWidget = 0x10000084;
struct Row {
    uint32_t widget, value;
} constexpr kRows[kPlaces] = {{0x10000081, 0x260030},
                              {kSetWidget, kWeaponSet},
                              {0x10000080, 0x260054},
                              {0x1000008C, 0x260060},
                              {0x1000008D, 0x26005C},
                              {0x10000A60, 0}};  // ours: the radar among the mods
constexpr uint32_t kSwitchWidget = 0x10000A62;   // ours: the weapon auto switch, not there while weapons are picked
constexpr uint32_t kKeysWidget = 0x10000A61;     // the line below them: the keys to edit the set and to restore it
constexpr uint32_t kTitleId = 0x10000001;  // the first label with it; the next is the line of buttons

// widgets
constexpr uint32_t kParent = 0x0C;
constexpr uint32_t kId = 0x18;
constexpr uint32_t kClass = 0x7B;  // byte
constexpr uint8_t kLabel = 5, kSelector = 9;
constexpr uint32_t kLabelText = 0xBC;
constexpr uint32_t kFirstChild = 0x94, kChildLink = 0xA0;  // in a page
constexpr uint32_t kFocused = 0xAC;

enum Set : uint32_t { kRandom = kRandomSet, kPc, kCustom };  // the rows' values: the game's, then ours
uint32_t g_set = kRandom;                                    // while the game has Random: one of ours or an edited one
std::optional<game::MatchWeapons> g_given;                   // a LAN host's
bool g_picking = false;                                      // the page shows a set's weapons
std::map<uint32_t, game::MatchWeapons> g_edits;              // the sets changed here, by their rows' values
std::map<uint32_t, std::string> g_set_names;                 // as the page lists them
struct Editing {
    game::MatchWeapons from;
    uint32_t set;
};
std::optional<Editing> g_editing;                            // the set whose weapons the page shows, unless Custom
bool g_pick_next = false;                                    // the next time it opens
bool g_radar = true;                                         // the match has it
std::optional<bool> g_given_radar;                           // a LAN host's
bool g_switch = false;                                       // a better weapon picked up is taken out
std::optional<bool> g_given_switch;                          // a LAN host's
uint32_t g_focus_on = 0;                                     // the row it starts on, once drawn

constexpr uint32_t kRonin = 0x52;       // nobody starts with one
constexpr uint32_t kScopedSg552 = 0x19;  // named as the one without
constexpr uint32_t kP99 = 0x06, kTacticalSniper = 0x1E;
// The fully automatic twin of the Glock 17 is in no set: two were confusing, and the game has it in Random only.
constexpr uint32_t kAutoGlock = 0x0C;
// what Custom offers: the others Random draws from, which every match has loaded, and the PC's
constexpr uint32_t kChoices[] = {
    0x02, 0x06, 0x0A, 0x0E, 0x10, 0x42,        // pistols
    0x12, game::kPcGun + 1, 0x14, game::kPcGun,      // submachine guns
    game::kPcGun + game::kFamas, 0x16, kScopedSg552, 0x1A, 0x1C,  // rifles, the shotgun
    0x1E, 0x24, 0x11, game::kPcGun + 2, 0x33,        // sniper rifles, the crossbow, the heavy ones
    0x2A, 0x2C, 0x2E,                                // launchers
    0x34, 0x35, 0x36, 0x37, 0x3A, 0x3B, kRonin,      // thrown and placed
};

bool IsOffered(uint32_t weapon, uint32_t place) {
    if (std::ranges::find(kChoices, weapon) == std::end(kChoices)) return false;
    if (weapon >= game::kPcGun && !game::PcGunOffered(weapon - game::kPcGun)) return false;
    return weapon != kRonin || place;
}

uint32_t Choice(uint32_t place) {
    uint32_t weapon = game::Opt().custom_weapons[place];
    return IsOffered(weapon, place) ? weapon : game::Options{}.custom_weapons[place];
}

// a text in the game's language, kept for it
uint32_t Text(std::string_view english) {
    static std::map<std::string, uint32_t, std::less<>> texts;
    if (auto found = texts.find(english); found != texts.end()) return found->second;
    std::string text = game::GameText(english);
    uint32_t at = mem::AllocSystem(uint32_t(text.size()) + 1);
    std::memcpy(&G<char>(at), text.c_str(), text.size() + 1);
    return texts[std::string(english)] = at;
}

uint32_t NameOf(X86Context& ctx, uint32_t weapon) {
    if (weapon >= game::kPcGun) return game::PcGunName(weapon - game::kPcGun);
    uint32_t name = kernel::CallGuest(ctx, kText, {game::OwnWeaponWord(weapon, kRecordName), 0});
    if (weapon != kScopedSg552 || !name) return name;
    return Text(std::string(&G<char>(name)) + " Scoped");
}

bool IsEdited(uint32_t set) { return g_edits.contains(set); }

std::string Edited(std::string_view name) { return std::string(name) + " (" + &G<char>(Text("Edited")) + ")"; }

// as the page lists it
uint32_t SetName(uint32_t set) {
    uint32_t name = Text(set == kPc ? "PC Weapons" : set == kCustom ? "Custom" : g_set_names[set]);
    return IsEdited(set) ? Text(Edited(&G<char>(name))) : name;
}

// the choice a set's weapon shows as: some sets have a weapon by its second mode
uint32_t ChoiceLike(uint32_t weapon) {
    if (!weapon || weapon >= game::kPcGun || std::ranges::find(kChoices, weapon) != std::end(kChoices)) return weapon;
    return G<uint16_t>(kRecords + weapon * kRecordSize + kRecordBase);
}

template <class F>
void EachChild(uint32_t page, F each) {
    uint32_t first = R32(page + kFirstChild);
    for (uint32_t w = first ? first - R32(page + kChildLink) * 4 : 0; w; w = R32(w))
        if (!each(w)) return;
}

uint32_t Child(uint32_t page, uint32_t id, uint8_t kind) {
    uint32_t found = 0;
    EachChild(page, [&](uint32_t w) {
        if (R32(w + kId) == id && G<uint8_t>(w + kClass) == kind) found = w;
        return !found;
    });
    return found;
}

std::string g_keys;  // the line of keys as shown

// the page's labels: the title, then the rows'
std::array<uint32_t, kPlaces + 1> g_own_labels{};  // the game's own texts, 0 while they show

void Relabel(X86Context& ctx, uint32_t page, bool picking) {
    const std::string_view kOurs[] = {g_editing ? "Edit Weapons" : "Custom Weapons", "Starting Weapon", "Weapon 2",
                                          "Weapon 3",       "Weapon 4",        "Weapon 5",
                                          "Weapon 6"};
    static_assert(std::size(kOurs) == kPlaces + 1);
    for (uint32_t i = 0; i <= kPlaces; i++) {
        uint32_t label = Child(page, i ? kRows[i - 1].widget : kTitleId, kLabel);
        if (!label) continue;
        if (picking && !g_own_labels[i]) g_own_labels[i] = R32(label + kLabelText);
        uint32_t text = picking ? Text(kOurs[i]) : g_own_labels[i];
        if (text) kernel::CallGuest(ctx, kTell, {label, kSetText, text, 0});
        if (!picking) g_own_labels[i] = 0;
    }
}

void ShowOwnRow(X86Context& ctx, uint32_t page, uint32_t id, bool shown) {
    using namespace game::widgets;
    Post(ctx, Child(page, id, kLabel), kSetFlags, shown ? kStill : kAway);
    Post(ctx, Child(page, id, ::kSelector), kSetFlags, shown ? kSelectable : kAway);
}

void ShowOnOffRow(X86Context& ctx, uint32_t player, uint32_t page, uint32_t id, std::string_view label, bool chosen) {
    constexpr uint32_t kOn = 0x1B7, kOff = 0x1B6;  // the game's texts
    ShowOwnRow(ctx, page, id, true);
    kernel::CallGuest(ctx, kTell, {Child(page, id, kLabel), kSetText, Text(label), 0});
    kernel::CallGuest(ctx, kTellWidget, {player, id, kClearRows, 0, 0});
    for (bool on : {true, false}) {
        uint32_t text = kernel::CallGuest(ctx, kText, {on ? kOn : kOff, 0});
        kernel::CallGuest(ctx, kTellWidget, {player, id, kAddRow, text, on});
    }
    kernel::CallGuest(ctx, kTellWidget, {player, id, kSelect, chosen, 0});
}

void ShowModRows(X86Context& ctx, uint32_t player, uint32_t page) {
    ShowOnOffRow(ctx, player, page, kRows[kGamePlaces].widget, "Radar", g_radar);
    ShowOnOffRow(ctx, player, page, kSwitchWidget, "Weapon Auto Switch", g_switch);
}

void KeepModRows(X86Context& ctx, uint32_t player) {
    g_radar = kernel::CallGuest(ctx, kTellWidget, {player, kRows[kGamePlaces].widget, kSelected, 0, 0}) != 0;
    g_switch = kernel::CallGuest(ctx, kTellWidget, {player, kSwitchWidget, kSelected, 0, 0}) != 0;
}

// the keys below the rows, while the set's is the one selected
void ShowKeys(X86Context& ctx, uint32_t page, bool shown, bool edited) {
    using namespace game::widgets;
    uint32_t line = Child(page, kKeysWidget, kLabel);
    if (!line) return;
    if (shown) {
        std::string keys = "~X " + game::GameText("Edit Weapons");
        if (edited) keys += "  ~Y " + game::GameText("Restore Original");
        g_keys = keys;
        Post(ctx, line, kSetLabel, Text(keys));
    }
    Post(ctx, line, kSetFlags, shown ? kStill : kAway);
}

void ShowPicks(X86Context& ctx, uint32_t player, uint32_t page) {
    ShowOwnRow(ctx, page, kRows[kGamePlaces].widget, true);
    ShowOwnRow(ctx, page, kSwitchWidget, false);
    ShowKeys(ctx, page, false, false);
    for (uint32_t place = 0; place < kPlaces; place++) {
        uint32_t widget = kRows[place].widget;
        kernel::CallGuest(ctx, kTellWidget, {player, widget, kClearRows, 0, 0});
        if (g_editing && place == kGamePlaces)  // the game's sets have five
            kernel::CallGuest(ctx, kTellWidget, {player, widget, kAddRow, Text("None"), 0});
        for (uint32_t weapon : kChoices)
            if (IsOffered(weapon, place))
                kernel::CallGuest(ctx, kTellWidget, {player, widget, kAddRow, NameOf(ctx, weapon), weapon});
        kernel::CallGuest(ctx, kTellWidget, {player, widget, kSelect, g_editing ? ChoiceLike(g_editing->from[place]) : Choice(place), 0});
    }
    Relabel(ctx, page, true);
}

// one of the game's sets or the PC's, unchanged
game::MatchWeapons PresetWeapons(uint32_t set) {
    if (set == kPc) return {kP99, game::kPcGun, game::kPcGun + 1, game::kPcGun + 2, kTacticalSniper, 0};
    game::MatchWeapons weapons{};
    for (uint32_t place = 0; place < kGamePlaces; place++)
        weapons[place] = G<uint16_t>(kSetWeapons + (set * kGamePlaces + place) * 2);
    return weapons;
}

void Restore(uint32_t set) {
    g_edits.erase(set);
    if (set >= kRandom || g_set != set) return;
    g_set = kRandom;
    if (R32(kWeaponSet) == kRandomSet) W32(kWeaponSet, set);
}

void KeepPicks(X86Context& ctx, uint32_t player) {
    game::MatchWeapons picks{};
    for (uint32_t place = 0; place < kPlaces; place++)
        picks[place] = kernel::CallGuest(ctx, kTellWidget, {player, kRows[place].widget, kSelected, 0, 0});
    if (!g_editing) {
        std::ranges::copy(picks, std::begin(game::Opt().custom_weapons));
        return app::Save();
    }
    uint32_t set = g_editing->set;
    if (set != kRandom) {  // which keeps those it showed, changed or not
        game::MatchWeapons preset = PresetWeapons(set);
        if (std::ranges::equal(picks, preset, {}, {}, ChoiceLike)) return Restore(set);
    }
    for (uint32_t place = 0; place < kPlaces; place++)
        if (picks[place] == ChoiceLike(g_editing->from[place])) picks[place] = g_editing->from[place];
    g_edits[set] = picks;
    g_set = set;
    W32(kWeaponSet, kRandomSet);
}

// of an edited set or one of ours
game::MatchWeapons OwnWeapons() {
    if (auto edit = g_edits.find(g_set); edit != g_edits.end()) return edit->second;
    if (g_set != kCustom) return PresetWeapons(kPc);
    game::MatchWeapons weapons{};
    for (uint32_t place = 0; place < kPlaces; place++) weapons[place] = Choice(place);
    return weapons;
}

// the match's, by its record; 0 for a set without
uint32_t SixthWeapon() {
    if (!R32(kMultiplayer) || R32(kWeaponSet) != kRandomSet) return 0;
    return G<uint16_t>(kRandomWeapons + kGamePlaces * 2);
}

// a level's things are records one after the other: kind, position, then pairs of a trait and its value
constexpr uint32_t kThingKind = 0x08, kThingAt = 0x0C, kThingTraits = 0x48, kThingSize = 0x4C;
constexpr uint32_t kPickup = 0xF0;
// what lies there, a pickup's trait 0: a place of the set, the starting weapon's first. The sixth is ours.
constexpr uint32_t kWhat = 0, kFirstPlace = 7, kSixthPlace = kFirstPlace + kGamePlaces;
constexpr uint32_t kOtherPlace = kFirstPlace + 1;  // any the game knows
constexpr uint32_t kLayOfSet = 0xA80B0;  // (where, turned, what)
bool g_laying_sixth = false;

struct Spot {
    uint32_t what;  // where its trait is, 0 for one the level does not have
    uint32_t was;
    std::array<float, 3> at;
    uint32_t place;  // of the set, from 0
    bool walk;       // one can walk there
};
std::vector<Spot> g_changed;
std::vector<Spot> g_added;

std::vector<Spot> Spots(uint32_t list, uint32_t size) {
    std::vector<Spot> spots;
    for (uint32_t r = list, end = list + size; r + kThingSize <= end; r += kThingSize + R32(r + kThingTraits) * 8) {
        for (uint32_t i = 0; G<uint16_t>(r + kThingKind) == kPickup && i < R32(r + kThingTraits); i++) {
            uint32_t pair = r + kThingSize + i * 8, what = R32(pair + 4);
            if (R32(pair) != kWhat || what < kFirstPlace || what >= kSixthPlace) continue;
            spots.push_back({pair + 4, what, {G<float>(r + kThingAt), G<float>(r + kThingAt + 4), G<float>(r + kThingAt + 8)}, what - kFirstPlace, true});
        }
    }
    return spots;
}

std::array<uint32_t, kPlaces> Count(const std::vector<Spot>& spots) {
    std::array<uint32_t, kPlaces> count{};
    for (const Spot& s : spots) count[s.place] += s.walk;
    return count;
}

// One more spot to walk to for a weapon, from the one with the most, which keeps as many as it is to have: the spot
// farthest from those the weapon has. The same on every copy of a LAN match.
bool TakeSpot(std::vector<Spot>& spots, uint32_t place, uint32_t keeps) {
    std::array<uint32_t, kPlaces> count = Count(spots);
    uint32_t from = kPlaces;
    for (uint32_t p = 0; p < kPlaces; p++)
        if (p != place && count[p] > (p ? keeps : 0) && (from == kPlaces || count[p] > count[from])) from = p;
    if (from == kPlaces) return false;
    Spot* best = nullptr;
    float farthest = -1;
    for (Spot& s : spots) {
        if (s.place != from || !s.walk) continue;
        float nearest = 1e12f;
        for (const Spot& other : spots) {
            if (other.place != place) continue;
            float square = 0;
            for (size_t a = 0; a < 3; a++) square += (s.at[a] - other.at[a]) * (s.at[a] - other.at[a]);
            nearest = (std::min)(nearest, square);
        }
        if (nearest > farthest) best = &s, farthest = nearest;
    }
    best->place = place;
    return true;
}

// what a player or a computer player carries, 12 bytes a weapon: the rounds in it, a word, then whether he has it
constexpr uint32_t kType = 0xDB, kComputer = 2, kPlayer = 3;
constexpr uint32_t kHandWeapon = 0xB8, kOwn = 0xBC;
uint32_t Carried(uint32_t who, uint32_t weapon) {
    uint32_t own = R32(who + kOwn), base = G<uint16_t>(kRecords + weapon * kRecordSize + kRecordBase);
    return (G<uint8_t>(who + kType) == kPlayer ? own + 0x15C : R32(own + 0x974) + 0x138) + base * 12;
}
bool Has(uint32_t who, uint32_t weapon) { return G<uint8_t>(Carried(who, weapon) + 2); }

// the weapons to find he has, a bit each
uint32_t Found(uint32_t who) {
    uint32_t found = 0;
    for (uint32_t place = 1; place < kGamePlaces; place++)
        if (Has(who, G<uint16_t>(kRandomWeapons + place * 2))) found |= 1u << place;
    return found;
}

void GiveSixth(X86Context& ctx, uint32_t who, uint32_t sixth) {
    constexpr uint32_t kOneAtATime = 0x260054;  // the mod: a weapon found takes the last one's place
    constexpr uint32_t kGive = 0xBA5E0, kGiveComputer = 0x1E6F0;  // (its own, weapon, rounds)
    constexpr uint32_t kTakeOut = 0x1E470;                        // (its own, weapon, 0, 0)
    constexpr uint32_t kRounds = 999, kInHand = 0x52, kWanted = 0x53;
    bool player = G<uint8_t>(who + kType) == kPlayer;
    uint32_t own = R32(who + kOwn), last = G<uint16_t>(kRandomWeapons + (kGamePlaces - 1) * 2);
    if (!(kernel::CallGuest(ctx, player ? kGive : kGiveComputer, {own, sixth, kRounds}) & 0xFF)) return;
    if (R32(kOneAtATime) && Has(who, last)) {
        uint32_t carried = Carried(who, last), hand = R32(who + kHandWeapon);
        G<uint16_t>(carried) = 0;
        G<uint8_t>(carried + 2) = 0;
        if (player && G<uint8_t>(hand + kInHand) == last) G<uint8_t>(hand + kWanted) = uint8_t(sixth);
    }
    if (!player) kernel::CallGuest(ctx, kTakeOut, {own, sixth, 0, 0});
}

}  // namespace

constexpr int kRowPitch = 32;  // the page's

// the game's five rows go up by one, for our two below them to end where the line of keys starts
uint32_t game::ModsRowDefinition(uint32_t record, uint32_t def) {
    constexpr uint32_t kRecordPage = 0x1BC, kSize = 0x24, kTop = 0x1A;  // the top a short
    uint32_t page = R32(record + kRecordPage);
    if (!page || R32(page + kId) != kModsPage) return def;
    bool row = std::any_of(kRows, kRows + kGamePlaces, [&](const Row& r) { return r.widget == R32(def); });
    if (!row) return def;
    static const uint32_t lifted = mem::AllocSystem(kSize);
    std::memcpy(&G<char>(lifted), &G<char>(def), kSize);
    G<int16_t>(lifted + kTop) = int16_t(G<int16_t>(lifted + kTop) - kRowPitch);
    return lifted;
}

void game::AddSixthRow(X86Context& ctx, uint32_t record, uint32_t finished) {
    using namespace game::widgets;
    constexpr uint32_t kRecordPage = 0x1BC;
    constexpr uint32_t kChosen = 0x73330FC0;  // the colour of the row that is
    // a font, and a selector's are centered
    static constexpr char kRowStyle[] = "\xFF\x03", kChoiceStyle[] = "\xFF\x03\xFE\x03";
    constexpr Place kLabelAt = {54, 271, 227, 16, 26}, kChoiceAt = {321, 271, 246, 16, 25}, kKeysAt = {54, 335, 513, 21, 26};
    constexpr uint32_t kMoves = 3;  // left and right change it
    const Row& sixth = kRows[kGamePlaces];
    if (R32(finished + kId) != kRows[kGamePlaces - 1].widget || G<uint8_t>(finished + kClass) != ::kSelector) return;
    uint32_t page = R32(record + kRecordPage);
    if (!page || R32(page + kId) != kModsPage || Child(page, sixth.widget, ::kSelector)) return;
    static const uint32_t styles = [] {
        uint32_t at = mem::AllocSystem(sizeof kRowStyle + sizeof kChoiceStyle);
        std::memcpy(&G<char>(at), kRowStyle, sizeof kRowStyle);
        std::memcpy(&G<char>(at + sizeof kRowStyle), kChoiceStyle, sizeof kChoiceStyle);
        return at;
    }();
    for (uint32_t id : {sixth.widget, kSwitchWidget}) {
        for (bool choice : {false, true}) {
            Place place = choice ? kChoiceAt : kLabelAt;
            if (id == kSwitchWidget) place.y += kRowPitch;
            uint32_t widget = Make(ctx, record, id, choice ? Type::kSelector : Type::kText, place, choice ? kMoves : 0);
            Post(ctx, widget, kSetStyle, choice ? styles + uint32_t(sizeof kRowStyle) : styles);
            Post(ctx, widget, kTextColour, kSand);
            Post(ctx, widget, kSelectedColour, kChosen);
            Post(ctx, widget, kSetFlags, kAway);
            Finish(ctx, record, widget);
        }
    }
    if (uint32_t keys = MakeText(ctx, record, kKeysWidget, kKeysAt, Text(" "), true)) Post(ctx, keys, kSetFlags, kAway);
}

// Custom's sixth weapon gets its share of the spots the level has for the others. Some levels, the PC version's most of
// all, have a weapon only on roofs and ledges one needs the grapple for, or nowhere: each of the six gets spots to walk
// to, up to three, from those with more. A level with too few has some of ours as well. The game's sets stay as they are.
void game::ShareWeaponPlaces(uint32_t list, uint32_t size) {
    constexpr uint32_t kEnough = 3;
    g_added.clear();
    if (!SixthWeapon()) return;
    std::vector<Spot> spots = Spots(list, size);
    size_t own = spots.size();
    if (!own) return;
    if (const LevelPlaces* level = PlacesOf(R32(kLevel), PcMapNumber()); level && level->count == own) {
        for (size_t i = 0; i < own; i++) spots[i].walk = level->walk >> i & 1;
        for (const std::array<float, 3>& at : level->more) spots.push_back({0, 0, at, 0, true});
    }
    for (uint32_t least = 1; least <= kEnough; least++)
        for (uint32_t place = 1; place < kPlaces; place++)
            if (Count(spots)[place] < least) TakeSpot(spots, place, least);
    uint32_t share = uint32_t(own + kPlaces / 2) / kPlaces;
    while (Count(spots)[kGamePlaces] < share && TakeSpot(spots, kGamePlaces, kEnough)) {}
    for (const Spot& s : spots) {
        if (!s.what) {
            if (s.place) g_added.push_back(s);  // everyone has the starting weapon
        } else if (s.place + kFirstPlace != s.was) {
            W32(s.what, s.place + kFirstPlace);
            g_changed.push_back(s);
        }
    }
    std::array<uint32_t, kPlaces> walk = Count(spots);
    LOGR("weapon sets: places to walk to for each weapon %u %u %u %u %u %u, %zu of them ours", walk[0], walk[1], walk[2], walk[3], walk[4], walk[5], g_added.size());
}

void game::LayMoreWeapons(X86Context& ctx) {
    if (g_added.empty()) return;
    static const uint32_t at = mem::AllocSystem(sizeof(float) * 6);
    const X86Context before = ctx;
    for (const Spot& s : g_added) {
        for (uint32_t i = 0; i < 3; i++) {
            G<float>(at + i * 4) = s.at[i];
            G<float>(at + 12 + i * 4) = i == 1 ? -0.698f : 0.0f;  // as the PC version's maps have them
        }
        kernel::CallGuest(ctx, kLayOfSet, {at, at + 12, s.place + kFirstPlace});
    }
    ctx = before;
    g_added.clear();
}

void game::PutBackWeaponPlaces() {
    for (const Spot& s : g_changed) W32(s.what, s.was);
    g_changed.clear();
}

// In a match the game draws what lies about at full brightness, whatever the light there, so a gun shone beside the one
// in hand. Guns and their rounds take the light of their room and have a lit and a dark side, as the gun in hand does. In
// a dark room they are raised to be found by: the darker, the more, and not at all where it is light.
void game::LightPickup(uint32_t pickup, uint32_t own) {
    constexpr uint32_t kWhatItIs = 0x1A, kRounds = 1;  // 0 for a weapon
    constexpr uint32_t kDrawing = 0xCC, kRoomLight = 0x800, kColour = 0xDC;
    constexpr uint32_t kShading = 0xDA;  // a byte of flags
    constexpr uint8_t kFromAside = 4;    // the light has a direction, from half of it on the dark side
    constexpr uint32_t kMost = 120, kDark = 60, kLight = 110, kLeast = 48;  // percent more, then of 255
    uint32_t drawing = R32(pickup + kDrawing);
    if (!R32(kMultiplayer) || (drawing & kRoomLight) || G<uint16_t>(own + kWhatItIs) > kRounds) return;
    W32(pickup + kDrawing, drawing | kRoomLight);
    G<uint8_t>(pickup + kShading) |= kFromAside;
    uint32_t sum = 0;
    for (uint32_t i = 0; i < 3; i++) sum += G<uint8_t>(pickup + kColour + i);
    uint32_t percent = 100 + kMost * (kLight - std::clamp(sum / 3, kDark, kLight)) / (kLight - kDark);
    for (uint32_t i = 0; i < 3; i++) {
        uint8_t& light = G<uint8_t>(pickup + kColour + i);
        light = uint8_t(std::clamp(light * percent / 100, kLeast, 255u));
    }
}

// lays a pickup, cdecl (where, turned, 0, mesh, what, weapon, rounds, ...): the sixth goes the way of the others
X86_EXTERN_FUNC(__imp__sub_000A7380);
X86_FUNC(sub_000A7380) {
    uint32_t what = ctx.esp + 0x14;
    constexpr uint32_t kAmmo = 1;
    if (game::GunGame() && R32(kMultiplayer) && (R32(what) == kAmmo || (R32(what) >= kFirstPlace && R32(what) <= kSixthPlace)))
        return kernel::Return(ctx, 0, 0);
    g_laying_sixth = SixthWeapon() && R32(what) == kSixthPlace;
    if (g_laying_sixth) W32(what, kOtherPlace);
    __imp__sub_000A7380(ctx, base);
    g_laying_sixth = false;
}

// and one of the set's, cdecl (matrix, where, its place in the set from 7), which looks it up among the set's words
X86_EXTERN_FUNC(__imp__sub_000A80B0);
X86_FUNC(sub_000A80B0) {
    if (g_laying_sixth) W32(ctx.esp + 0x0C, kSixthPlace);
    __imp__sub_000A80B0(ctx, base);
}

// a team scores, cdecl (what with, the score, ...): who did it gets the set's next weapon, the sixth after the others
X86_EXTERN_FUNC(__imp__sub_000A0EC0);
X86_FUNC(sub_000A0EC0) {
    constexpr uint32_t kScorer = 0x08, kState = 0xD0, kUp = 1;
    constexpr uint32_t kIsDown = 0x1A190;  // (a computer player)
    uint32_t who = R32(R32(ctx.esp + 8) + kScorer), sixth = SixthWeapon();
    uint8_t type = who ? G<uint8_t>(who + kType) : 0;
    if (!sixth || (type != kPlayer && type != kComputer)) return __imp__sub_000A0EC0(ctx, base);
    uint32_t found = Found(who);
    __imp__sub_000A0EC0(ctx, base);
    if (Found(who) != found || Has(who, sixth)) return;
    const X86Context after = ctx;
    bool up = type == kPlayer ? G<uint16_t>(who + kState) == kUp : !(kernel::CallGuest(ctx, kIsDown, {who}) & 0xFF);
    if (up) GiveSixth(ctx, who, sixth);
    ctx = after;
}

void game::TellWeaponSets(X86Context& ctx, uint8_t* base, void (*tell)(X86Context&, uint8_t*)) {
    uint32_t page = R32(ctx.esp + 4), message = R32(ctx.esp + 12), value = R32(ctx.esp + 20);
    if (R32(ctx.esp + 8) != kSetWidget || g_picking) return tell(ctx, base);
    if (message == kAddRow && value <= kRandomSet) {
        if (uint32_t name = R32(ctx.esp + 16)) g_set_names[value] = &G<char>(name);
        if (IsEdited(value)) W32(ctx.esp + 16, SetName(value));
    }
    if (message == kAddRow && value == kRandomSet) {
        const X86Context before = ctx;
        if (PcGunsOffered()) kernel::CallGuest(ctx, kTellWidget, {page, kSetWidget, kAddRow, SetName(kPc), kPc});
        kernel::CallGuest(ctx, kTellWidget, {page, kSetWidget, kAddRow, SetName(kCustom), kCustom});
        ctx = before;
    }
    if (message == kSelect && R32(ctx.esp + 16) == kRandomSet) W32(ctx.esp + 16, g_set);
    tell(ctx, base);
    if (message != kSelected) return;
    bool own = ctx.eax <= kCustom && (ctx.eax > kRandomSet || IsEdited(ctx.eax));
    g_set = own ? ctx.eax : kRandom;
    if (own || ctx.eax > kRandomSet) ctx.eax = kRandomSet;
}

bool game::ExplainWeaponSet(X86Context& ctx, uint32_t page) {
    constexpr uint32_t kLine = 0x25FC18;
    uint32_t line = R32(kLine), widget = line && page ? R32(page + kFocused) : 0;
    if (!widget || R32(page + kId) != kModsPage) return false;
    const X86Context before = ctx;
    if (g_focus_on) {
        kernel::CallGuest(ctx, kTellMenus, {R32(page + kParent), kFocus, 0, Child(page, g_focus_on, kSelector)});
        g_focus_on = 0;
    }
    uint32_t id = R32(widget + kId);
    uint32_t text = 0;
    if (GunGame() && (id == kSetWidget || g_picking)) {
        text = Text("Gun Game has its own weapons.");
    } else if (g_picking) {
        text = Text(id == kRows[0].widget ? "The weapon everyone starts with." : "A weapon to find in the level.");
    } else if (id == kSetWidget) {
        uint32_t chosen = kernel::CallGuest(ctx, kTell, {widget, kSelected, 0, 0});
        if (chosen == kPc) text = Text("Fight with guns from the PC version.");
        if (chosen == kCustom) text = Text("Six weapons of your choice.");
        if (IsEdited(chosen)) text = Text("The set you changed, kept until you close the game.");
    }
    if (id == kRows[kGamePlaces].widget && !g_picking) text = Text("Choose whether the players have a radar in the match.");
    if (id == kSwitchWidget) text = Text("Choose whether a better weapon is drawn when picked up.");
    if (text) kernel::CallGuest(ctx, kTell, {line, kSetText, text, 0});
    ctx = before;
    return text != 0;
}

uint32_t game::WeaponSetText(uint32_t id, uint32_t from) {
    constexpr uint32_t kRandomText = 0x1B2, kMatchPage = 0x89587;
    if (from == kMatchPage && GunGame()) return Text("Gun Game");
    if (id != kRandomText || from != kMatchPage || (g_set == kRandom && !IsEdited(kRandom))) return 0;
    return SetName(g_set);
}

uint32_t game::MatchWeaponName(X86Context& ctx, uint32_t weapon) { return NameOf(ctx, weapon); }

bool game::MatchRadar() { return g_radar; }
void game::SetMatchRadar(std::optional<bool> on) { g_given_radar = on; }
bool game::RadarShown() { return g_given_radar.value_or(g_radar); }

bool game::OwnMatchAutoSwitch() { return g_switch; }
void game::SetMatchAutoSwitch(std::optional<bool> on) { g_given_switch = on; }
bool game::MatchAutoSwitch() { return g_given_switch.value_or(g_switch); }

// an edited set is marked: Custom to those without it, who have its weapons from the host
constexpr uint32_t kEditedMark = 0x100;
uint32_t game::MatchWeaponSet() { return IsEdited(g_set) ? kEditedMark | g_set : g_set; }
void game::SetMatchWeaponSet(uint32_t set) {
    uint32_t edited = set & ~kEditedMark;
    g_set = (set & kEditedMark) && IsEdited(edited) ? edited : std::clamp<uint32_t>(set, kRandom, kCustom);
}

void game::DropPcWeaponSet() {
    if (g_set == kPc) g_set = kRandom;
}

game::MatchWeapons game::PickMatchWeapons(X86Context& ctx) {
    constexpr uint32_t kFillRandom = 0xA8030;
    uint32_t multiplayer = R32(kMultiplayer);
    const X86Context before = ctx;
    g_given.reset();
    W32(kMultiplayer, 1);
    kernel::CallGuest(ctx, kFillRandom, {});
    W32(kMultiplayer, multiplayer);
    ctx = before;
    // the PC guns by their own numbers, not the records lent to them
    if (IsEdited(g_set) || g_set == kCustom || (g_set == kPc && game::PcGunsOffered())) return OwnWeapons();
    MatchWeapons weapons{};
    for (uint32_t place = 0; place < kGamePlaces; place++) weapons[place] = G<uint16_t>(kRandomWeapons + place * 2);
    return weapons;
}

void game::GiveMatchWeapons(const MatchWeapons* weapons) {
    g_given.reset();
    if (weapons) g_given = *weapons;
}

namespace {

// the player's Player Mods page again, with the weapons of the set it has chosen
void OpenPicks(X86Context& ctx, uint32_t player) {
    uint32_t set = kernel::CallGuest(ctx, kTellWidget, {player, kSetWidget, kSelected, 0, 0});
    KeepModRows(ctx, player);
    for (const Row& row : kRows)
        if (row.value) W32(row.value, kernel::CallGuest(ctx, kTellWidget, {player, row.widget, kSelected, 0, 0}));
    if (set == kRandomSet) set = g_set;
    g_editing.reset();
    if (IsEdited(set)) g_editing = Editing{g_edits[set], set};
    else if (set == kRandom) g_editing = Editing{game::PickMatchWeapons(ctx), set};
    else if (set != kCustom) g_editing = Editing{PresetWeapons(set), set};
    g_pick_next = true;
    kernel::CallGuest(ctx, kTellMenus, {kMenus + (player & 0xFF) * kMenusSize, kOpenPage, kModsPage, 0});
    g_focus_on = kRows[0].widget;
}

// the sets' rows again, for their names
void ListSets(X86Context& ctx, uint32_t player, uint32_t page, uint32_t chosen) {
    kernel::CallGuest(ctx, kTellWidget, {player, kSetWidget, kClearRows, 0, 0});
    for (uint32_t set = 0; set <= kRandomSet; set++)
        kernel::CallGuest(ctx, kTellWidget, {player, kSetWidget, kAddRow, Text(g_set_names[set]), set});
    kernel::CallGuest(ctx, kTell, {Child(page, kSetWidget, kSelector), kSelect, chosen, 0});
}

bool Pressed(X86Context& ctx, uint32_t record, uint32_t button) {
    constexpr uint32_t kReadAction = 0x72E20, kRecordPort = 0x1CC, kPressedNow = 4;  // (port, button, state bits)
    return kernel::CallGuest(ctx, kReadAction, {G<uint16_t>(record + kRecordPort), button, kPressedNow}) & 0xFFFF;
}

}  // namespace

void game::UpdateWeaponSetKeys(X86Context& ctx, uint32_t record, uint32_t page, bool input) {
    constexpr uint32_t kMenuY = 32, kMenuX = 33;
    static bool edit_held = false, restore_held = false;
    bool edit = input::Held("action"), restore = input::Held("reload");
    bool edit_now = !std::exchange(edit_held, edit) && edit, restore_now = !std::exchange(restore_held, restore) && restore;
    if (R32(page + kId) != kModsPage || g_picking) return;
    const X86Context before = ctx;
    uint32_t focused = R32(page + kFocused), player = (record - kMenus) / kMenusSize;
    bool on_set = focused && R32(focused + kId) == kSetWidget && !GunGame();
    uint32_t chosen = on_set ? kernel::CallGuest(ctx, kTell, {focused, kSelected, 0, 0}) : 0;
    bool edited = on_set && IsEdited(chosen);
    ShowKeys(ctx, page, on_set, edited);
    if (on_set && input && !app::MenuOpen()) {
        if (edit_now || Pressed(ctx, record, kMenuX)) {
            OpenPicks(ctx, player);
        } else if (edited && (restore_now || Pressed(ctx, record, kMenuY))) {
            Restore(chosen);
            ListSets(ctx, player, page, chosen);
        }
    }
    ctx = before;
}

bool game::IsWeaponSetKeys(std::string_view text) { return !text.empty() && text == g_keys; }

// the Player Mods page's handler, cdecl (player, page, page id, message, a, b)
X86_EXTERN_FUNC(__imp__sub_0008A3F0);
X86_FUNC(sub_0008A3F0) {
    uint32_t player = R32(ctx.esp + 4), page = R32(ctx.esp + 8), message = R32(ctx.esp + 16);
    uint32_t menus = kMenus + (player & 0xFF) * kMenusSize;
    const X86Context before = ctx;
    if (message == kOpened) {
        if (g_picking && !g_pick_next) g_focus_on = kSetWidget;  // back from the weapons
        g_picking = g_pick_next;
        g_pick_next = false;
        if (g_picking) {
            ShowPicks(ctx, player, page);
            ctx = before;
            return kernel::Return(ctx, 1, 0);
        }
        Relabel(ctx, page, false);
        ShowModRows(ctx, player, page);
        ctx = before;
    } else if (message == kConfirmed && g_picking) {
        KeepPicks(ctx, player);
        kernel::CallGuest(ctx, kTellMenus, {menus, kGoBack, 0, 0});
        ctx = before;
        return kernel::Return(ctx, 1, 0);
    } else if (message == kConfirmed) {
        KeepModRows(ctx, player);
        ctx = before;
    }
    __imp__sub_0008A3F0(ctx, base);
}

// the Random set filled for a match
X86_EXTERN_FUNC(__imp__sub_000A8030);
X86_FUNC(sub_000A8030) {
    const X86Context before = ctx;
    auto has_twin = [] {
        for (uint32_t place = 0; place < kGamePlaces; place++)
            if (G<uint16_t>(kRandomWeapons + place * 2) == kAutoGlock) return true;
        return false;
    };
    do {  // drawn again until it is not among them
        ctx = before;
        __imp__sub_000A8030(ctx, base);
    } while (has_twin());
    G<uint16_t>(kRandomWeapons + kGamePlaces * 2) = 0;
    if (!R32(kMultiplayer) && game::MissionGuns()) return;
    game::TakeBackPcGuns();
    if (R32(kMultiplayer) && game::GunGame()) return game::ArmGunGame();
    if (!R32(kMultiplayer) || R32(kWeaponSet) != kRandomSet || (g_set == kRandom && !IsEdited(g_set) && !g_given)) return;
    if (g_set == kPc && !IsEdited(g_set) && !g_given && !game::PcGunsOffered()) return;
    game::MatchWeapons weapons = g_given ? *g_given : OwnWeapons();
    for (uint32_t& weapon : weapons)
        if (weapon >= game::kPcGun && !game::PcGunOffered(weapon - game::kPcGun)) weapon = kP99;
    game::LendPcGuns(weapons);
    for (uint32_t place = 0; place < kPlaces; place++) G<uint16_t>(kRandomWeapons + place * 2) = uint16_t(weapons[place]);
}

// PC Weapons and Custom among the multiplayer weapon sets. The game keeps either as Random, whose five weapons it picks
// anew for each match and which are ours instead. Custom's are picked on the Player Mods page itself: confirmed with
// Custom chosen, it opens again with a weapon in each of its five rows and in a sixth of ours. The sixth weapon is the
// word after the set's five, which the game leaves empty; it counts to five everywhere, so what it does with the others
// is done for it here. The action key (X on a controller) opens the set the page has chosen the same way, whichever it is.
// Each keeps what is changed in it until the game is closed, as Random to the game, and the reload key (Y) takes it back.
// The page is named Weapons and Loadout. While it shows the mods it has two parts: the map's weapons (whether they lie
// about, the set, and the set's weapons as cards, each changed with left and right once opened) and the loadouts
// (loadouts.cpp: whether they are on, Professional Mode, a bar for each loadout and a button for one more). The game's
// other three rows stay there, hidden, for the weapons to be picked in: a loadout's two are picked on the page again. Those three, Friendly Fire, Location Damage and
// Team ID, are on the Game Rules page instead, as rows of ours, with three more: whether the match has the radar, and
// whether a better weapon picked up is taken out, for everyone in it whatever their own profile says.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <iterator>
#include <map>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/app.h"
#include "common/loadouts_ui.h"
#include "common/menu.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "common/translations.h"
#include "common/ui_atlas.h"
#include "core/log.h"
#include "game/bomb_guns.h"
#include "game/exploding_arrows.h"
#include "game/gun_game.h"
#include "game/spawn_weapons.h"
#include "game/knife.h"
#include "game/lan_match.h"
#include "game/loadouts.h"
#include "game/medic_box.h"
#include "game/menu_widgets.h"
#include "game/mp9_silencer.h"
#include "game/pc_guns.h"
#include "game/random_weapons.h"
#include "game/pc_maps.h"
#include "game/round_modes.h"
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
constexpr uint32_t kProWidget = 0x10000080;  // Professional Mode, the other row the mods show
constexpr int kModsTop = 111, kModsPitch = 32;  // where the page's rows begin, as they are lifted below
// ours: the map's weapons on or off, the set's weapons as cards, loadouts on or off, a bar for each loadout and a button
// for one more. loadouts_ui draws the cards and the bars; their widgets are blank texts, there to be chosen.
constexpr uint32_t kSpawnsWidget = 0x10000A90, kLoadoutsWidget = 0x10000A91, kCardsWidget = 0x10000A92;
constexpr uint32_t kBarWidgets = 0x10000A93, kAddWidget = 0x10000A98;  // a bar each, five
// where the mods' rows are, page units: the headings, then each row's top
constexpr int kMapHeading = 99, kSpawnsY = 106, kSetY = 128, kCardsY = 151, kCardsHigh = 40;
constexpr int kLoadoutsHeading = 201, kLoadoutsY = 208, kProY = 230, kBarsY = 254, kBarPitch = 20, kBarHigh = 17;
constexpr int kPartLeft = 54, kPartRight = 567;
constexpr int kLockedY = 135, kLockedHigh = 64;  // a locked page's notice
constexpr int kBarsRight = 400;  // the selected bar's keys after it

// the Game Rules page: the game's two rows, Duration and Points, then ours
constexpr uint32_t kRulesPage = 0x40000014;
constexpr uint32_t kDurationWidget = 0x10000008, kPointsWidget = 0x100000F6;
constexpr int kRulesLift = 80;  // the game's two rows go up to where the mods' begin
// closer than the game's 32: its two, our six and match music's two (match_music.cpp, below the lowest) fit above the
// line that says what the row does
constexpr int kRulesPitch = 25;
struct RuleRow {
    uint32_t widget;
    std::string_view label;
    uint32_t name;             // the game's text for it, 0 for ours
    uint32_t value;            // where the game keeps it, 0 for ours
    uint32_t said_on, said_off;  // the game's texts for what it does
};
enum RuleRows { kFriendlyFire, kLocationDamage, kTeamId, kRadarRule, kSwitchRule, kSuppliesRule, kRuleCount };
constexpr RuleRow kRules[kRuleCount] = {
    {0x10000A63, "Friendly Fire", 0x1AE, 0x260030, 0x409, 0x40A},
    {0x10000A64, "Location Damage", 0x24E, 0x260060, 0x414, 0x413},
    {0x10000A65, "Team ID", 0x1E5, 0x26005C, 0x415, 0x416},
    {0x10000A66, "Radar", 0, 0, 0, 0},
    {0x10000A67, "Weapon Auto Switch", 0, 0, 0, 0},
    {0x10000A68, "Health and Armor", 0, 0, 0, 0},
};

// widgets
constexpr uint32_t kParent = 0x0C;
constexpr uint32_t kId = 0x18;
constexpr uint32_t kClass = 0x7B;  // byte
constexpr uint8_t kLabel = 5, kSelector = 9;
constexpr uint32_t kLabelText = 0xBC;
constexpr uint32_t kFirstChild = 0x94, kChildLink = 0xA0;  // in a page
constexpr uint32_t kFocused = 0xAC;

enum Set : uint32_t { kRandom = kRandomSet, kPc, kCustom, kRetro, kLastSet = kRetro + 3 };  // the rows' values: the game's, then ours
uint32_t g_set = kRandom;                                    // while the game has Random: one of ours or an edited one
std::optional<game::MatchWeapons> g_given;                   // a LAN host's
uint32_t g_random_places = 0;  // the match's with Randomize, a bit each
bool RandomPlace(uint32_t place) { return g_random_places >> place & 1; }
std::optional<game::MatchWeapons> g_drawn;                   // Random's last, the PC guns by their own numbers
bool g_picking = false;                                      // the page shows a set's weapons
std::map<uint32_t, game::MatchWeapons> g_edits;              // the sets changed here, by their rows' values
std::map<uint32_t, std::string> g_set_names;                 // as the page lists them
struct Editing {
    game::MatchWeapons from;
    uint32_t set;
};
std::optional<Editing> g_editing;                            // the set whose weapons the page shows, unless Custom
bool g_pick_next = false;                                    // the next time it opens
game::RadarMode g_radar = game::RadarMode::Gunfire;          // the match's
std::optional<game::RadarMode> g_given_radar;                // a LAN host's
bool g_switch = false;                                       // a better weapon picked up is taken out
std::optional<bool> g_given_switch;                          // a LAN host's
uint32_t g_last_row = 0;  // of the two Weapons and Loadout shows, the one chosen last
uint32_t g_focus_on = 0;                                     // the row it starts on, once drawn
// the cards of the set's weapons: the one chosen, whether it is open to be changed and what it had then
int g_card = 0;
bool g_card_open = false;
uint32_t g_card_was = 0;
int g_card_hovered = -1;  // by the mouse
std::optional<size_t> g_loadout;  // the loadout whose two weapons the page shows
bool g_reading = false;           // our own read of the menu's keys, which the page's hold lets through

constexpr uint32_t kRonin = 0x52;       // nobody starts with one
constexpr uint32_t kScopedSg552 = 0x19;  // named as the one without
constexpr uint32_t kP99 = 0x06, kTacticalSniper = 0x1E;
// The fully automatic twin of the Glock 17 is in no set: two were confusing, and the game has it in Random only.
constexpr uint32_t kAutoGlock = 0x0C, kTwoGlocks = 0x0D;
constexpr uint32_t kRetroGun = game::kPcGun + uint32_t(game::kPcGuns);  // in the order of g_guns (pc_guns.cpp)
// RetroWars's sets, from kRetro on: 13 to 16, the same on every PC, a new one after them
struct RetroSet {
    std::string_view name, about;
    game::MatchWeapons weapons;
} constexpr kRetroSets[] = {
    // a pistol to start with, then from the weakest to the strongest
    {"RetroWars Set 1", "Colt, MP5, M4A1, AUG, M249, RPG-7",
     {kRetroGun + 7, kRetroGun + 3, kRetroGun + 1, kRetroGun + 9, kRetroGun + 8, kRetroGun + 14}},
    {"RetroWars Set 2", "Colt, TMP9, Winchester 1300, AK-47, L85A1, AW50F",
     {kRetroGun + 7, kRetroGun + 5, kRetroGun + 6, kRetroGun, kRetroGun + 10, kRetroGun + 13}},
    {"RetroWars Set 3", "Colt, MP7, G36C, TAR-21, Frag Grenade, Dragunov SVD",
     {kRetroGun + 7, kRetroGun + 4, kRetroGun + 2, kRetroGun + 11, 0x34, kRetroGun + 12}},
    // with those that WEAPON MODELS shows as RetroWars's
    {"RetroWars Set 4", "Desert Eagle .50, P90, FAMAS, M249, Stun Grenade, Tactical Sniper Rifle",
     {0x10, game::kPcGun, game::kPcGun + game::kFamas, kRetroGun + 8, 0x35, kTacticalSniper}},
};
static_assert(std::size(kRetroSets) == kLastSet - kRetro + 1);
constexpr bool IsRetroSet(uint32_t set) { return set >= kRetro && set <= kLastSet; }
constexpr uint32_t kRandomizeSet = kLastSet + 1;  // every weapon another each time (random_weapons.h)
// what Custom offers: the others Random draws from, which every match has loaded, and the PC's
constexpr uint32_t kChoices[] = {
    game::kRandomize,
    0x02, 0x06, 0x0A, 0x0E, 0x10, 0x42, kRetroGun + 7,  // pistols, RetroWars's Colt
    0x12, game::kPcGun + 1, 0x14, game::kPcGun,      // submachine guns
    game::kPcGun + game::kFamas, 0x16, kScopedSg552, 0x1A, 0x1C,  // rifles, the shotgun
    kRetroGun, kRetroGun + 1, kRetroGun + 2, kRetroGun + 3, kRetroGun + 4, kRetroGun + 5, kRetroGun + 6,  // RetroWars's
    kRetroGun + 8, kRetroGun + 9, kRetroGun + 10, kRetroGun + 11, kRetroGun + 12, kRetroGun + 13, kRetroGun + 14, kRetroGun + 15,
    0x1E, 0x24, 0x11, game::kExpBow, game::kPcGun + 2, 0x33,  // sniper rifles, the crossbow, its exploding arrows, the heavy ones
    0x2A, 0x2C, 0x2E,                                // launchers
    0x34, 0x35, 0x36, 0x37, 0x3A, 0x3B, kRonin,      // thrown and placed
    game::kKnife,                                    // ours
};

bool IsOffered(uint32_t weapon, uint32_t place) {
    if (std::ranges::find(kChoices, weapon) == std::end(kChoices)) return false;
    if (weapon == game::kRandomize) return true;
    if (weapon >= game::kPcGun && !game::PcGunOffered(weapon - game::kPcGun)) return false;
    if (weapon == game::kKnife && !game::KnifeOffered()) return false;
    return weapon != kRonin || place;
}

bool RetroSetOffered(uint32_t set) {
    return IsRetroSet(set) && game::RetroGunsOffered() &&
           std::ranges::all_of(kRetroSets[set - kRetro].weapons, [](uint32_t weapon) { return IsOffered(weapon, 1); });
}

uint32_t Choice(uint32_t place) {
    uint32_t weapon = game::WithoutPcMp9(game::Opt().custom_weapons[place]);
    if (!weapon && place == kGamePlaces) return 0;  // the sixth may be none (it fell back to the frag grenade)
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
    if (weapon == game::kRandomize) return Text("Randomize");
    if (weapon >= game::kPcGun) return game::PcGunName(weapon - game::kPcGun);
    if (weapon == game::kKnife) return game::KnifeText(game::KnifeName());
    if (weapon == game::kExpBow) return game::ExpBowText(game::ExpBowName());
    if (weapon == kTwoGlocks) return Text("Dual Glock 17");
    uint32_t name = kernel::CallGuest(ctx, kText, {game::OwnWeaponWord(weapon, kRecordName), 0});
    if (weapon != kScopedSg552 || !name) return name;
    return Text(std::string(&G<char>(name)) + " Scoped");
}

bool IsEdited(uint32_t set) { return g_edits.contains(set); }

std::string Edited(std::string_view name) { return std::string(name) + " (" + &G<char>(Text("Edited")) + ")"; }

// as the page lists it
uint32_t SetName(uint32_t set) {
    uint32_t name = IsRetroSet(set) ? Text(kRetroSets[set - kRetro].name)
                    : Text(set == kRandomizeSet ? "Random (rotate)" : set == kRandom ? "Random (static)" : set == kPc ? "PC Weapons" : set == kCustom ? "Custom" : g_set_names[set]);
    return IsEdited(set) ? Text(Edited(&G<char>(name))) : name;
}

// the choice a set's weapon shows as: some sets have a weapon by its second mode
uint32_t ChoiceLike(uint32_t weapon) {
    weapon = game::WithoutPcMp9(weapon);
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
    std::string loadout = g_loadout ? game::GameText("Loadout") + " " + std::to_string(*g_loadout + 1) : "";
    for (uint32_t i = 0; i <= kPlaces; i++) {
        uint32_t label = Child(page, i ? kRows[i - 1].widget : kTitleId, kLabel);
        if (!label) continue;
        if (picking && !g_own_labels[i]) g_own_labels[i] = R32(label + kLabelText);
        uint32_t text = picking ? Text(kOurs[i]) : g_own_labels[i];
        if (picking && g_loadout && i <= 2) text = i == 0 ? Text(loadout) : Text(i == 1 ? "Weapon 1" : "Weapon 2");
        if (text) kernel::CallGuest(ctx, kTell, {label, kSetText, text, 0});
        if (!picking) g_own_labels[i] = 0;
    }
}

void ShowOwnRow(X86Context& ctx, uint32_t page, uint32_t id, bool shown) {
    using namespace game::widgets;
    Post(ctx, Child(page, id, kLabel), kSetFlags, shown ? kStill : kAway);
    Post(ctx, Child(page, id, ::kSelector), kSetFlags, shown ? kSelectable : kAway);
}

void ShowOnOffRow(X86Context& ctx, uint32_t player, uint32_t page, uint32_t id, uint32_t label, bool chosen) {
    constexpr uint32_t kOn = 0x1B7, kOff = 0x1B6;  // the game's texts
    ShowOwnRow(ctx, page, id, true);
    kernel::CallGuest(ctx, kTell, {Child(page, id, kLabel), kSetText, label, 0});
    kernel::CallGuest(ctx, kTellWidget, {player, id, kClearRows, 0, 0});
    for (bool on : {true, false}) {
        uint32_t text = kernel::CallGuest(ctx, kText, {on ? kOn : kOff, 0});
        kernel::CallGuest(ctx, kTellWidget, {player, id, kAddRow, text, on});
    }
    kernel::CallGuest(ctx, kTellWidget, {player, id, kSelect, chosen, 0});
}

// a row's label and choice at this height
void PlaceRow(uint32_t page, uint32_t id, int y) {
    constexpr uint32_t kRect = 0x70, kTop = 2;  // the widget's x, y, width, height, shorts
    for (uint8_t kind : {kLabel, ::kSelector})
        if (uint32_t w = Child(page, id, kind)) G<int16_t>(w + kRect + kTop) = int16_t(y);
}

// what is chosen on the page by its blank texts: a widget of one of ours
uint32_t Chosen(uint32_t page, uint32_t id) {
    uint32_t w = Child(page, id, ::kSelector);
    return w ? w : Child(page, id, kLabel);
}

// one of our blank texts, to be chosen or not there at all
void ShowBlank(X86Context& ctx, uint32_t page, uint32_t id, bool shown, int y, int x, int w, int h) {
    using namespace game::widgets;
    uint32_t widget = Chosen(page, id);
    if (!widget) return;
    constexpr uint32_t kRect = 0x70;
    G<int16_t>(widget + kRect) = int16_t(x);
    G<int16_t>(widget + kRect + 2) = int16_t(y);
    G<int16_t>(widget + kRect + 4) = int16_t(w);
    G<int16_t>(widget + kRect + 6) = int16_t(h);
    Post(ctx, widget, kSetFlags, shown ? kSelectable : kAway);
}

// the bars to choose: none while loadouts are off, when the page shows the set's starting weapon alone
size_t LoadoutCount() { return game::OwnLoadoutsOn() ? game::OwnLoadouts().size() : 0; }
bool AddShown() { return game::OwnLoadoutsOn() && game::OwnLoadouts().size() < game::kMostLoadouts; }

// the rows in the menus' body letters, as the description below them, not the large ones: they sit with the cards and
// the bars (a font, and a choice's centered)
void SmallRows(X86Context& ctx, uint32_t page) {
    using namespace game::widgets;
    static constexpr char kLabelStyle[] = "\xFF\x02", kChoiceStyle[] = "\xFF\x02\xFE\x03";
    static const uint32_t styles = [] {
        uint32_t at = mem::AllocSystem(sizeof kLabelStyle + sizeof kChoiceStyle);
        std::memcpy(&G<char>(at), kLabelStyle, sizeof kLabelStyle);
        std::memcpy(&G<char>(at + sizeof kLabelStyle), kChoiceStyle, sizeof kChoiceStyle);
        return at;
    }();
    auto small = [&](uint32_t id) {
        if (uint32_t w = Child(page, id, kLabel)) Post(ctx, w, kSetStyle, styles);
        if (uint32_t w = Child(page, id, ::kSelector)) Post(ctx, w, kSetStyle, styles + uint32_t(sizeof kLabelStyle));
    };
    for (const Row& row : kRows) small(row.widget);
    small(kSpawnsWidget);
    small(kLoadoutsWidget);
}

// a mode with its own weapons (spawn_weapons.cpp): the page shows only that, nothing to choose
bool Locked() { return game::ModeSpawnWeapons(); }

// but which weapons Gun Game and Sharpshooter go through, where the match may have RetroWars's: the row the map's weapons have otherwise
bool PicksGunGame() { return (game::GunGame() || game::Sharpshooter()) && game::GunGameRetroOffered(); }

// and below it how long Sharpshooter has each for, in the loadouts' switch's row
bool PicksTurn() { return game::Sharpshooter(); }
bool PicksOfMode() { return PicksGunGame() || PicksTurn(); }
constexpr int kModeRowsPitch = kSetY - kSpawnsY;
int LockedY() { return kLockedY + (PicksGunGame() && PicksTurn() ? kModeRowsPitch : 0); }

// With loadouts on, everyone starts with a loadout's first weapon (loadouts.cpp), the first loadout's unless chosen
// otherwise: the set's START card shows that one and is changed only through the loadout, not among the set's.
bool StartFromLoadout() { return game::OwnLoadoutsOn() && !Locked(); }

// The weapon set and its cards are for the weapons about the map: gone while those are off, the loadouts up in their
// room. The START card stays, in the set's row, while loadouts are off too: everyone still starts with that weapon.
bool SetShownOnPage() { return game::OwnMapWeapons(); }
uint32_t CardsShown() { return SetShownOnPage() ? kPlaces : game::OwnLoadoutsOn() ? 0 : 1; }
int CardsY() { return SetShownOnPage() ? kCardsY : kSetY; }
constexpr float kCardGap = 4, kCardWide = (kPartRight - kPartLeft - kCardGap * (kPlaces - 1)) / float(kPlaces);
int CardsWide() { return CardsShown() == 1 ? int(kCardWide) : kPartRight - kPartLeft; }
int Up() { return SetShownOnPage() ? 0 : CardsShown() ? kCardsY - kSetY : kLoadoutsHeading - (kSetY + 13); }

// the page's rows where they are: a set's weapons or a loadout's two to pick, or the two parts of the mods
void LayModRows(X86Context& ctx, uint32_t page, bool picking) {
    SmallRows(ctx, page);
    for (uint32_t place = 0; place < kGamePlaces; place++) {
        uint32_t id = kRows[place].widget;
        bool mod = id == kSetWidget || id == kProWidget;
        if (picking) {
            ShowOwnRow(ctx, page, id, !g_loadout || place < 2);
            PlaceRow(page, id, kModsTop + int(place) * kModsPitch);
        } else {
            // the set's and Professional Mode's again after a loadout's picks
            ShowOwnRow(ctx, page, id, mod && !Locked() && (id != kSetWidget || SetShownOnPage()));
            PlaceRow(page, id, id == kSetWidget ? kSetY : id == kProWidget ? kProY - Up() : kModsTop + int(place) * kModsPitch);
        }
    }
    size_t count = Locked() ? 0 : LoadoutCount();
    bool rows = !picking && !Locked();
    ShowOwnRow(ctx, page, kSpawnsWidget, rows || (!picking && PicksGunGame()));
    ShowOwnRow(ctx, page, kLoadoutsWidget, rows || (!picking && PicksTurn()));
    PlaceRow(page, kSpawnsWidget, kSpawnsY);
    PlaceRow(page, kLoadoutsWidget, !Locked() ? kLoadoutsY - Up() : PicksGunGame() ? kSpawnsY + kModeRowsPitch : kSpawnsY);
    // the cards' blank, or under a locked page's notice the one thing to have the focus
    if (Locked()) ShowBlank(ctx, page, kCardsWidget, !picking && !PicksOfMode(), kLockedY, kPartLeft + 70, kPartRight - kPartLeft - 140, kLockedHigh);
    else ShowBlank(ctx, page, kCardsWidget, !picking && CardsShown(), CardsY(), kPartLeft, CardsWide(), kCardsHigh);
    for (uint32_t i = 0; i < game::kMostLoadouts; i++)
        ShowBlank(ctx, page, kBarWidgets + i, !picking && i < count, kBarsY - Up() + int(i) * kBarPitch, kPartLeft - 4, kBarsRight - kPartLeft + 4, kBarHigh);
    ShowBlank(ctx, page, kAddWidget, rows && AddShown(), kBarsY - Up() + int(count) * kBarPitch, kPartLeft - 4, 120, kBarHigh);
}

void ShowGunGameRow(X86Context& ctx, uint32_t player, uint32_t page) {
    ShowOwnRow(ctx, page, kSpawnsWidget, true);
    kernel::CallGuest(ctx, kTell, {Child(page, kSpawnsWidget, kLabel), kSetText, Text(game::Sharpshooter() ? "Sharpshooter Weapons" : "Gun Game Weapons"), 0});
    kernel::CallGuest(ctx, kTellWidget, {player, kSpawnsWidget, kClearRows, 0, 0});
    constexpr const char* kSets[] = {"Nightfire", "RetroWars", "Mixed"};  // GunGameSet's
    for (uint32_t set = 0; set < std::size(kSets); set++)
        kernel::CallGuest(ctx, kTellWidget, {player, kSpawnsWidget, kAddRow, Text(kSets[set]), set});
    kernel::CallGuest(ctx, kTellWidget, {player, kSpawnsWidget, kSelect, uint32_t(game::GunGameGuns()), 0});
}

void ShowTurnRow(X86Context& ctx, uint32_t player, uint32_t page) {
    ShowOwnRow(ctx, page, kLoadoutsWidget, true);
    kernel::CallGuest(ctx, kTell, {Child(page, kLoadoutsWidget, kLabel), kSetText, Text("Change Weapon Every"), 0});
    kernel::CallGuest(ctx, kTellWidget, {player, kLoadoutsWidget, kClearRows, 0, 0});
    for (uint32_t seconds = game::kLeastTurn; seconds <= game::kMostTurn; seconds += 10) {
        char line[64];
        std::snprintf(line, sizeof line, game::GameText("%d seconds").c_str(), int(seconds));
        kernel::CallGuest(ctx, kTellWidget, {player, kLoadoutsWidget, kAddRow, Text(line), seconds});
    }
    kernel::CallGuest(ctx, kTellWidget, {player, kLoadoutsWidget, kSelect, game::SharpshooterTurn(), 0});
}

void ShowModRows(X86Context& ctx, uint32_t player, uint32_t page) {
    LayModRows(ctx, page, false);
    ShowOwnRow(ctx, page, kRows[kGamePlaces].widget, false);
    ShowOwnRow(ctx, page, kSwitchWidget, false);
    kernel::CallGuest(ctx, kTell, {Child(page, kTitleId, kLabel), kSetText, Text("Weapons and Loadout"), 0});
    ShowOnOffRow(ctx, player, page, kSpawnsWidget, Text("Map Weapon Spawns"), game::OwnMapWeapons());
    ShowOnOffRow(ctx, player, page, kLoadoutsWidget, Text("Loadouts"), game::OwnLoadoutsOn());
    if (Locked()) {  // the switches showed themselves
        ShowOwnRow(ctx, page, kSpawnsWidget, false);
        ShowOwnRow(ctx, page, kLoadoutsWidget, false);
        if (PicksGunGame()) ShowGunGameRow(ctx, player, page);
        if (PicksTurn()) ShowTurnRow(ctx, player, page);
    }
}

bool RuleOn(const RuleRow& row) { return row.value ? R32(row.value) != 0 : g_switch; }

void ShowRadarRow(X86Context& ctx, uint32_t player, uint32_t page) {
    constexpr uint32_t kOn = 0x1B7, kOff = 0x1B6;  // the game's texts
    const uint32_t id = kRules[kRadarRule].widget;
    ShowOwnRow(ctx, page, id, true);
    kernel::CallGuest(ctx, kTell, {Child(page, id, kLabel), kSetText, Text(kRules[kRadarRule].label), 0});
    kernel::CallGuest(ctx, kTellWidget, {player, id, kClearRows, 0, 0});
    for (game::RadarMode mode : {game::RadarMode::Off, game::RadarMode::Gunfire, game::RadarMode::On}) {
        uint32_t text = mode == game::RadarMode::Gunfire ? Text("Gunfire")
                                                         : kernel::CallGuest(ctx, kText, {mode == game::RadarMode::On ? kOn : kOff, 0});
        kernel::CallGuest(ctx, kTellWidget, {player, id, kAddRow, text, uint32_t(mode)});
    }
    kernel::CallGuest(ctx, kTellWidget, {player, id, kSelect, uint32_t(g_radar), 0});
}

std::string_view RadarSays(uint32_t mode) {
    return mode == uint32_t(game::RadarMode::Gunfire) ? "Enemies show as they fire, or when near and in sight."
           : mode == uint32_t(game::RadarMode::On)    ? "The radar always shows everyone."
                                                      : "Nobody has a radar in the match.";
}

void ShowSuppliesRow(X86Context& ctx, uint32_t player, uint32_t page) {
    const uint32_t id = kRules[kSuppliesRule].widget;
    ShowOwnRow(ctx, page, id, true);
    kernel::CallGuest(ctx, kTell, {Child(page, id, kLabel), kSetText, Text(kRules[kSuppliesRule].label), 0});
    kernel::CallGuest(ctx, kTellWidget, {player, id, kClearRows, 0, 0});
    constexpr const char* kSupplies[] = {"Armor", "Health", "Both"};  // game::Supplies's
    for (uint32_t i = 0; i < std::size(kSupplies); i++) kernel::CallGuest(ctx, kTellWidget, {player, id, kAddRow, Text(kSupplies[i]), i});
    kernel::CallGuest(ctx, kTellWidget, {player, id, kSelect, uint32_t(game::OwnMatchSupplies()), 0});
}

std::string_view SuppliesSays(uint32_t supplies) {
    return supplies == uint32_t(game::Supplies::Health) ? "One or two medic boxes, no armor. Each gives half your health back."
           : supplies == uint32_t(game::Supplies::Both) ? "Armor or a medic box at random, two medic boxes at most."
                                                        : "Armor lies about the map.";
}

// Bomb Defusal has a radar by gunfire and nothing lying about: those two are not for the host to choose there
bool RuleShown(const RuleRow& row) {
    return !game::BombDefusal() || (&row != &kRules[kRadarRule] && &row != &kRules[kSuppliesRule]);
}

// Bomb Defusal's rounds in place of the points, whose list has no 12: even, as the sides change after half of them
void ListRounds(X86Context& ctx, uint32_t player) {
    constexpr uint32_t kPoints = 0x260034;
    constexpr uint32_t kChoices[] = {2, 4, 6, 8, 10, game::kBombRounds, 14, 16, 20, 24, 30};
    if (std::ranges::find(kChoices, R32(kPoints)) == std::end(kChoices)) W32(kPoints, game::kBombRounds);
    kernel::CallGuest(ctx, kTellWidget, {player, kPointsWidget, kClearRows, 0, 0});
    for (uint32_t rounds : kChoices) kernel::CallGuest(ctx, kTellWidget, {player, kPointsWidget, kAddRow, Text(std::to_string(rounds)), rounds});
    kernel::CallGuest(ctx, kTellWidget, {player, kPointsWidget, kSelect, R32(kPoints), 0});
}

void ShowRuleRows(X86Context& ctx, uint32_t player, uint32_t page) {
    if (game::BombDefusal()) ListRounds(ctx, player);
    int y = kModsTop + 2 * kRulesPitch;
    for (const RuleRow& row : kRules) {
        if (!RuleShown(row)) {
            ShowOwnRow(ctx, page, row.widget, false);
            continue;
        }
        PlaceRow(page, row.widget, y);
        y += kRulesPitch;
    }
    for (uint32_t music : {0x10000A70u, 0x10000A71u}) {  // match_music.cpp's, below them
        PlaceRow(page, music, y);
        y += kRulesPitch;
    }
    for (const RuleRow& row : kRules) {
        if (!RuleShown(row)) continue;
        if (&row == &kRules[kRadarRule]) {
            ShowRadarRow(ctx, player, page);
            continue;
        }
        if (&row == &kRules[kSuppliesRule]) {
            ShowSuppliesRow(ctx, player, page);
            continue;
        }
        uint32_t label = row.name ? kernel::CallGuest(ctx, kText, {row.name, 0}) : Text(row.label);
        ShowOnOffRow(ctx, player, page, row.widget, label, RuleOn(row));
    }
}

void KeepRuleRows(X86Context& ctx, uint32_t player) {
    for (const RuleRow& row : kRules) {
        if (!RuleShown(row)) continue;
        uint32_t chosen = kernel::CallGuest(ctx, kTellWidget, {player, row.widget, kSelected, 0, 0});
        if (row.value) W32(row.value, chosen != 0);
        else if (&row == &kRules[kRadarRule]) g_radar = game::RadarMode(chosen);
        else if (&row == &kRules[kSuppliesRule]) game::SetOwnMatchSupplies(game::Supplies(chosen));
        else g_switch = chosen != 0;
    }
}

// the keys below the rows for the one selected, none for an empty line
void ShowKeysText(X86Context& ctx, uint32_t page, const std::string& keys) {
    using namespace game::widgets;
    uint32_t line = Child(page, kKeysWidget, kLabel);
    if (!line) return;
    if (!keys.empty() && keys != g_keys) Post(ctx, line, kSetLabel, Text(keys));
    if (!keys.empty()) g_keys = keys;
    Post(ctx, line, kSetFlags, keys.empty() ? kAway : kStill);
}

void ShowKeys(X86Context& ctx, uint32_t page, bool shown, bool edited) {
    ShowKeysText(ctx, page, shown && edited ? "~Y " + game::GameText("Restore Original") : "");
}

// the set's weapons as the page shows them: a set's, or none for Random as the game draws it
game::MatchWeapons PresetWeapons(uint32_t set);
game::MatchWeapons SetShown(uint32_t set) {
    if (auto edit = g_edits.find(set); edit != g_edits.end()) return edit->second;
    if (set == kCustom) {
        game::MatchWeapons weapons{};
        for (uint32_t place = 0; place < kPlaces; place++) weapons[place] = Choice(place);
        return weapons;
    }
    if (set == kRandom) return {};
    return PresetWeapons(set);
}

// a loadout's weapons, the first's taken from the set while it is the set's
game::Loadout LoadoutWeapons(const game::Loadout& l, const game::MatchWeapons& set) {
    if (l.first) return l;
    return {set[0] ? set[0] : kP99, 0};  // the set's starting weapon alone
}

uint32_t g_shown_set = ~0u;  // the set whose weapons the page shows now

uint32_t ChosenSet(X86Context& ctx, uint32_t player) {
    uint32_t set = kernel::CallGuest(ctx, kTellWidget, {player, kSetWidget, kSelected, 0, 0});
    return set == kRandomSet ? g_set : set;
}

void ShowLoadoutPicks(X86Context& ctx, uint32_t player, uint32_t page) {
    std::vector<game::Loadout> loadouts = game::OwnLoadouts();
    size_t i = std::min(*g_loadout, loadouts.size() - 1);
    game::Loadout l = LoadoutWeapons(loadouts[i], SetShown(g_shown_set == ~0u ? g_set : g_shown_set));
    for (uint32_t place = 0; place < 2; place++) {
        uint32_t widget = kRows[place].widget;
        kernel::CallGuest(ctx, kTellWidget, {player, widget, kClearRows, 0, 0});
        if (place == 1) kernel::CallGuest(ctx, kTellWidget, {player, widget, kAddRow, Text("None"), 0});
        for (uint32_t weapon : kChoices)
            if (IsOffered(weapon, place))
                kernel::CallGuest(ctx, kTellWidget, {player, widget, kAddRow, NameOf(ctx, weapon), weapon});
        kernel::CallGuest(ctx, kTellWidget, {player, widget, kSelect, ChoiceLike(place ? l.second : l.first), 0});
    }
    Relabel(ctx, page, true);
}

void ShowPicks(X86Context& ctx, uint32_t player, uint32_t page) {
    LayModRows(ctx, page, true);
    ShowOwnRow(ctx, page, kRows[kGamePlaces].widget, !g_loadout);
    ShowOwnRow(ctx, page, kSwitchWidget, false);
    ShowKeys(ctx, page, false, false);
    if (g_loadout) return ShowLoadoutPicks(ctx, player, page);
    for (uint32_t place = 0; place < kPlaces; place++) {
        uint32_t widget = kRows[place].widget;
        kernel::CallGuest(ctx, kTellWidget, {player, widget, kClearRows, 0, 0});
        if (place == kGamePlaces)  // the game's sets have five, and Custom's sixth may be none too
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
    if (set == kPc) return {kP99, game::kPcGun, game::WithoutPcMp9(game::kPcGun + game::kSilencedMp9Gun), game::kPcGun + 2, kTacticalSniper, 0};
    if (IsRetroSet(set)) return kRetroSets[set - kRetro].weapons;
    if (set == kRandomizeSet) {
        game::MatchWeapons weapons;
        weapons.fill(game::kRandomize);
        return weapons;
    }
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
    if (g_loadout) {
        std::vector<game::Loadout> loadouts = game::OwnLoadouts();
        size_t i = std::min(*g_loadout, loadouts.size() - 1);
        game::Loadout picked{kernel::CallGuest(ctx, kTellWidget, {player, kRows[0].widget, kSelected, 0, 0}),
                             kernel::CallGuest(ctx, kTellWidget, {player, kRows[1].widget, kSelected, 0, 0})};
        if (!picked.first) picked.first = kP99;
        game::Loadout from_set = LoadoutWeapons({}, SetShown(g_shown_set == ~0u ? g_set : g_shown_set));
        bool same = ChoiceLike(picked.first) == ChoiceLike(from_set.first) && ChoiceLike(picked.second) == ChoiceLike(from_set.second);
        loadouts[i] = i == 0 && !loadouts[0].first && same ? game::Loadout{} : picked;
        return game::SetOwnLoadouts(loadouts);
    }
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
    if (g_set != kCustom) return PresetWeapons(IsRetroSet(g_set) || g_set == kRandomizeSet ? g_set : kPc);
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
    constexpr uint32_t kInHand = 0x52, kWanted = 0x53, kClip = 0x92;
    const uint32_t rounds = game::IsExpBow(sixth) ? G<uint16_t>(kRecords + sixth * kRecordSize + kClip) + game::kExpBowSpare : 999;
    bool player = G<uint8_t>(who + kType) == kPlayer;
    uint32_t own = R32(who + kOwn), last = G<uint16_t>(kRandomWeapons + (kGamePlaces - 1) * 2);
    if (!(kernel::CallGuest(ctx, player ? kGive : kGiveComputer, {own, sixth, rounds}) & 0xFF)) return;
    const bool same = game::LikeBow(last) == game::LikeBow(sixth);  // the crossbow with its other arrows
    if (R32(kOneAtATime) && Has(who, last) && !same) {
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
    uint32_t page_id = page ? R32(page + kId) : 0;
    int by = 0;
    if (page_id == kModsPage && std::any_of(kRows, kRows + kGamePlaces, [&](const Row& r) { return r.widget == R32(def); }))
        by = kRowPitch;
    if (page_id == kRulesPage && R32(def) == kDurationWidget) by = kRulesLift;
    if (page_id == kRulesPage && R32(def) == kPointsWidget) by = kRulesLift + (kRowPitch - kRulesPitch);
    if (!by) return def;
    static const uint32_t lifted = mem::AllocSystem(kSize);
    std::memcpy(&G<char>(lifted), &G<char>(def), kSize);
    G<int16_t>(lifted + kTop) = int16_t(G<int16_t>(lifted + kTop) - by);
    return lifted;
}

void game::AddSixthRow(X86Context& ctx, uint32_t record, uint32_t finished) {
    using namespace game::widgets;
    constexpr uint32_t kRecordPage = 0x1BC;
    constexpr uint32_t kChosen = 0x73330FC0;  // the colour of the row that is
    // a font, and a selector's are centered
    static constexpr char kRowStyle[] = "\xFF\x03", kChoiceStyle[] = "\xFF\x03\xFE\x03";
    constexpr Place kLabelAt = {54, 271, 227, 16, 26}, kChoiceAt = {321, 271, 246, 16, 25}, kKeysAt = {54, 357, 513, 21, 26};
    constexpr uint32_t kMoves = 3;  // left and right change it
    const Row& sixth = kRows[kGamePlaces];
    if (G<uint8_t>(finished + kClass) != ::kSelector) return;
    uint32_t page = R32(record + kRecordPage);
    if (!page) return;
    uint32_t page_id = R32(page + kId);
    bool mods = page_id == kModsPage && R32(finished + kId) == kRows[kGamePlaces - 1].widget && !Child(page, sixth.widget, ::kSelector);
    bool rules = page_id == kRulesPage && R32(finished + kId) == kPointsWidget && !Child(page, kRules[0].widget, ::kSelector);
    if (!mods && !rules) return;
    static const uint32_t styles = [] {
        uint32_t at = mem::AllocSystem(sizeof kRowStyle + sizeof kChoiceStyle);
        std::memcpy(&G<char>(at), kRowStyle, sizeof kRowStyle);
        std::memcpy(&G<char>(at + sizeof kRowStyle), kChoiceStyle, sizeof kChoiceStyle);
        return at;
    }();
    auto make = [&](uint32_t id, Place label, Place choice_at) {
        for (bool choice : {false, true}) {
            uint32_t widget = Make(ctx, record, id, choice ? Type::kSelector : Type::kText, choice ? choice_at : label, choice ? kMoves : 0);
            Post(ctx, widget, kSetStyle, choice ? styles + uint32_t(sizeof kRowStyle) : styles);
            Post(ctx, widget, kTextColour, kSand);
            Post(ctx, widget, kSelectedColour, kChosen);
            Post(ctx, widget, kSetFlags, kAway);
            Finish(ctx, record, widget);
        }
    };
    if (rules) {
        // under the game's two, its selectors' width
        constexpr int kFirst = kModsTop + 2 * kRulesPitch;
        for (int i = 0; i < kRuleCount; i++) {
            int y = kFirst + i * kRulesPitch;
            make(kRules[i].widget, {kLabelAt.x, y, kLabelAt.w, kLabelAt.h, kLabelAt.z}, {348, y, 219, kChoiceAt.h, kChoiceAt.z});
        }
        return;
    }
    for (uint32_t id : {sixth.widget, kSwitchWidget}) {
        Place label = kLabelAt, choice = kChoiceAt;
        if (id == kSwitchWidget) label.y += kRowPitch, choice.y += kRowPitch;
        make(id, label, choice);
    }
    for (uint32_t id : {kSpawnsWidget, kLoadoutsWidget}) make(id, kLabelAt, kChoiceAt);
    // the cards, the bars and the button: choices with nothing to show, which loadouts_ui draws over
    auto blank = [&](uint32_t id, Place at) {
        uint32_t widget = Make(ctx, record, id, Type::kSelector, at, kMoves);
        Post(ctx, widget, kSetStyle, styles + uint32_t(sizeof kRowStyle));
        Post(ctx, widget, kTextColour, 0);
        Post(ctx, widget, kSelectedColour, 0);
        Post(ctx, widget, kSetFlags, kAway);
        Finish(ctx, record, widget);
    };
    blank(kCardsWidget, {kPartLeft, kCardsY, kPartRight - kPartLeft, kCardsHigh, 25});
    for (uint32_t i = 0; i < game::kMostLoadouts; i++) blank(kBarWidgets + i, {kPartLeft - 4, kBarsY + int(i) * kBarPitch, kBarsRight - kPartLeft + 4, kBarHigh, 25});
    blank(kAddWidget, {kPartLeft - 4, kBarsY + kBarPitch, 120, kBarHigh, 25});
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
    if (!game::MatchMapWeapons() && R32(kMultiplayer)) return g_added.clear();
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
// in hand. Guns, their rounds and medic boxes take the light of their room and have a lit and a dark side, as the gun in hand does. In
// a dark room they are raised to be found by: the darker, the more, and not at all where it is light. A medic box shines all
// over instead, brighter and dimmer in turn, to be found by from afar.
void game::LightPickup(uint32_t pickup, uint32_t own) {
    constexpr uint32_t kWhatItIs = 0x1A, kRounds = 1;  // 0 for a weapon
    constexpr uint32_t kDrawing = 0xCC, kRoomLight = 0x800, kColour = 0xDC;
    constexpr uint32_t kShading = 0xDA;  // a byte of flags
    constexpr uint8_t kFromAside = 4;    // the light has a direction, from half of it on the dark side
    constexpr uint32_t kMost = 120, kDark = 60, kLight = 110, kLeast = 48;  // percent more, then of 255
    uint32_t drawing = R32(pickup + kDrawing);
    if (IsMedicBox(pickup)) {
        W32(pickup + kDrawing, drawing | kRoomLight);
        G<uint8_t>(pickup + kShading) &= uint8_t(~kFromAside);
        const auto light = uint8_t(255 * MedicBoxGlow());
        for (uint32_t i = 0; i < 3; i++) G<uint8_t>(pickup + kColour + i) = light;
        return;
    }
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
    // nothing lies about there, no rounds, armor or medic box either, but the guns of the dead
    if (game::BombDefusal() && R32(kMultiplayer) && !game::LayingBombGun()) {
        static uint32_t told = 0;
        if (!(told & 1u << (R32(what) & 31))) LOGR("bomb: pickups of kind %u are left out", R32(what));
        told |= 1u << (R32(what) & 31);
        return kernel::Return(ctx, 0, 0);
    }
    if (game::ModeSpawnWeapons() && R32(kMultiplayer) && (R32(what) == kAmmo || (R32(what) >= kFirstPlace && R32(what) <= kSixthPlace)))
        return kernel::Return(ctx, 0, 0);
    // with the map's weapons off the rounds still lie about
    if (!game::MatchMapWeapons() && R32(kMultiplayer) && R32(what) >= kFirstPlace && R32(what) <= kSixthPlace)
        return kernel::Return(ctx, 0, 0);
    const uint32_t lies = R32(what), where = R32(ctx.esp + 4);
    if (!game::MayLaySupplies(lies, where)) return kernel::Return(ctx, 0, 0);
    g_laying_sixth = SixthWeapon() && lies == kSixthPlace;
    if (g_laying_sixth) W32(what, kOtherPlace);
    __imp__sub_000A7380(ctx, base);
    g_laying_sixth = false;
    game::LaidSupplies(lies, where, ctx.eax);
}

// and one of the set's, cdecl (matrix, where, its place in the set from 7), which looks it up among the set's words
X86_EXTERN_FUNC(__imp__sub_000A80B0);
// With loadouts on, the starting weapon's places have the first loadout's first weapon, as the page's START card shows.
X86_FUNC(sub_000A80B0) {
    if (g_laying_sixth) W32(ctx.esp + 0x0C, kSixthPlace);
    const uint32_t place = R32(ctx.esp + 0x0C) - kFirstPlace;
    uint32_t start = R32(kMultiplayer) && !place ? game::LoadoutStartWeapon() : 0;
    // one of Randomize's: another each time it is there
    const bool random = R32(kMultiplayer) && place < kPlaces && (start ? start == game::kRandomize : RandomPlace(place));
    if (random) {
        start = game::NextRandomPickup();
        uint32_t set = R32(kWeaponSet), word = kRandomWeapons + place * 2;
        uint16_t own = G<uint16_t>(word);
        W32(kWeaponSet, kRandomSet);
        G<uint16_t>(word) = uint16_t(start);
        __imp__sub_000A80B0(ctx, base);
        W32(kWeaponSet, set);
        G<uint16_t>(word) = own;
        return game::RandomPickup(ctx.eax);
    }
    if (!start) return __imp__sub_000A80B0(ctx, base);
    LOGR("weapon sets: a starting weapon's place has the first loadout's %X", start);
    uint32_t set = R32(kWeaponSet);
    uint16_t first = G<uint16_t>(kRandomWeapons);
    W32(kWeaponSet, kRandomSet);
    G<uint16_t>(kRandomWeapons) = uint16_t(start);
    __imp__sub_000A80B0(ctx, base);
    W32(kWeaponSet, set);
    G<uint16_t>(kRandomWeapons) = first;
}

// a team scores, cdecl (what with, the score, ...): who did it gets the set's next weapon, the sixth after the others
X86_EXTERN_FUNC(__imp__sub_000A0EC0);
X86_FUNC(sub_000A0EC0) {
    constexpr uint32_t kScorer = 0x08, kState = 0xD0, kUp = 1;
    constexpr uint32_t kIsDown = 0x1A190;  // (a computer player)
    if (!game::LanMayScore(R32(ctx.esp + 4))) return kernel::Return(ctx, 0, 0);  // the host's, over the network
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

// Whether the page's sets are listed: they are as it opens. As the menus' level loads its pages are made, and this one is
// asked for its choice with no row in it yet; that answer, the first set, took the place of the one played with.
static bool g_listed = false;
void game::NewMatchWeaponSets() { g_listed = false; }

void game::TellWeaponSets(X86Context& ctx, uint8_t* base, void (*tell)(X86Context&, uint8_t*)) {
    uint32_t page = R32(ctx.esp + 4), message = R32(ctx.esp + 12), value = R32(ctx.esp + 20);
    if (R32(ctx.esp + 8) != kSetWidget || g_picking) return tell(ctx, base);
    if (message == kAddRow) g_listed = true;
    if (message == kAddRow && value <= kRandomSet) {
        if (uint32_t name = R32(ctx.esp + 16)) g_set_names[value] = &G<char>(name);
        if (IsEdited(value) || value == kRandomSet) W32(ctx.esp + 16, SetName(value));
    }
    if (message == kAddRow && value == kRandomSet) {
        const X86Context before = ctx;
        if (PcGunsOffered()) kernel::CallGuest(ctx, kTellWidget, {page, kSetWidget, kAddRow, SetName(kPc), kPc});
        for (uint32_t set = kRetro; set <= kLastSet; set++)
            if (RetroSetOffered(set)) kernel::CallGuest(ctx, kTellWidget, {page, kSetWidget, kAddRow, SetName(set), set});
        kernel::CallGuest(ctx, kTellWidget, {page, kSetWidget, kAddRow, SetName(kCustom), kCustom});
        kernel::CallGuest(ctx, kTellWidget, {page, kSetWidget, kAddRow, SetName(kRandomizeSet), kRandomizeSet});
        // and the game's own Random, beside it
        ctx = before;
    }
    if (message == kSelect && R32(ctx.esp + 16) == kRandomSet) W32(ctx.esp + 16, g_set);
    tell(ctx, base);
    if (message != kSelected) return;
    if (!g_listed) {  // the page's closing keeps the answer (0x8A78F): after an online match the set was Default again
        ctx.eax = R32(kWeaponSet);
        return;
    }
    bool own = ctx.eax <= kRandomizeSet && (ctx.eax > kRandomSet || IsEdited(ctx.eax));
    g_set = own ? ctx.eax : kRandom;
    if (own || ctx.eax > kRandomSet) ctx.eax = kRandomSet;
}

bool game::ExplainWeaponSet(X86Context& ctx, uint32_t page) {
    constexpr uint32_t kLine = 0x25FC18;
    uint32_t line = R32(kLine), widget = line && page ? R32(page + kFocused) : 0;
    if (widget && R32(page + kId) == kRulesPage) {
        for (const RuleRow& row : kRules) {
            if (R32(widget + kId) != row.widget) continue;
            const X86Context before = ctx;
            uint32_t chosen = kernel::CallGuest(ctx, kTell, {widget, kSelected, 0, 0});
            uint32_t text = row.said_on ? kernel::CallGuest(ctx, kText, {chosen ? row.said_on : row.said_off, 0})
                            : Text(&row == &kRules[kRadarRule]      ? RadarSays(chosen)
                                   : &row == &kRules[kSuppliesRule] ? SuppliesSays(chosen)
                                                                    : "Choose whether a better weapon is drawn when picked up.");
            if (text) kernel::CallGuest(ctx, kTell, {line, kSetText, text, 0});
            ctx = before;
            return text != 0;
        }
        return false;
    }
    if (!widget || R32(page + kId) != kModsPage) return false;
    const X86Context before = ctx;
    if (g_focus_on) {
        kernel::CallGuest(ctx, kTellMenus, {R32(page + kParent), kFocus, 0, Chosen(page, g_focus_on)});
        g_focus_on = 0;
    }
    uint32_t id = R32(widget + kId);
    uint32_t text = 0;
    if (g_picking && g_loadout) {
        text = Text(id == kRows[0].widget ? "The weapon this loadout starts with in hand." : "A second weapon to start with, or none.");
    } else if (PicksTurn() && id == kLoadoutsWidget) {
        text = Text("How long everyone has a weapon before the next one.");
    } else if (PicksGunGame()) {
        text = Text(game::GunGameGuns() == game::GunGameSet::Mixed ? "The best of Nightfire, its PC version and RetroWars."
                    : game::GunGameGuns() == game::GunGameSet::RetroWars ? game::Sharpshooter() ? "RetroWars's guns, one after another at random." : "From the Colt to the AW50F. Win with the knife."
                    : game::Sharpshooter() ? "Nightfire's guns, one after another at random."
                                         : "Nightfire's weapons from the P99 to the Golden Gun.");
    } else if (Locked()) {
        text = Text(std::string(game::ModeWithWeapons()->name) + " has its own weapons.");
    } else if (id == kSpawnsWidget) {
        text = Text("Choose whether weapons lie about the map. Ammo stays.");
    } else if (id == kCardsWidget) {
        text = Text(!SetShownOnPage()    ? "The weapon everyone starts with."
                    : g_card_open        ? "Left and right change the weapon. Keep it, or cancel."
                    : StartFromLoadout() ? "The set's weapons. The starting weapon is Loadout 1's first."
                                         : "The set's weapons. Choose one to change it.");
    } else if (id == kLoadoutsWidget) {
        text = Text("Choose whether players pick the weapons they spawn with.");
    } else if (id >= kBarWidgets && id < kBarWidgets + game::kMostLoadouts) {
        text = Text("Two weapons to spawn with. Choose to change them.");
    } else if (id == kAddWidget) {
        text = Text("Add a loadout, up to five.");
    } else if (g_picking) {
        text = Text(id == kRows[0].widget ? "The weapon everyone starts with." : "A weapon to find in the level.");
    } else if (id == kSetWidget) {
        uint32_t chosen = kernel::CallGuest(ctx, kTell, {widget, kSelected, 0, 0});
        if (chosen == kRandomSet) chosen = g_set;
        if (chosen == kPc) text = Text("Fight with guns from the PC version.");
        if (chosen == kCustom) text = Text("Six weapons of your choice.");
        if (chosen == kRandom) text = Text("Weapons at random, the same ones for the whole match.");
        if (chosen == kRandomizeSet) text = Text("Every weapon is another one each time it appears.");
        if (IsRetroSet(chosen)) text = Text(kRetroSets[chosen - kRetro].about);
        if (IsEdited(chosen)) text = Text("The set you changed, kept until you close the game.");
    }
    if (text) kernel::CallGuest(ctx, kTell, {line, kSetText, text, 0});
    ctx = before;
    return text != 0;
}

uint32_t game::WeaponSetText(uint32_t id, uint32_t from) {
    constexpr uint32_t kRandomText = 0x1B2, kMatchPage = 0x89587;
    if (from == kMatchPage && game::GunGame() && game::GunGameGuns() != game::GunGameSet::Nightfire)
        return Text(game::GunGameGuns() == game::GunGameSet::Mixed ? "Mixed Gun Game" : "RetroWars Gun Game");
    if (from == kMatchPage && game::ModeSpawnWeapons()) return Text(game::ModeWithWeapons()->name);
    if (id != kRandomText || from != kMatchPage) return 0;
    return SetName(g_set);
}

uint32_t game::MatchWeaponName(X86Context& ctx, uint32_t weapon) { return NameOf(ctx, weapon); }

game::RadarMode game::OwnMatchRadar() { return BombDefusal() ? RadarMode::Gunfire : g_radar; }
void game::SetMatchRadar(std::optional<RadarMode> mode) { g_given_radar = mode; }
game::RadarMode game::MatchRadar() { return BombDefusal() ? RadarMode::Gunfire : g_given_radar.value_or(g_radar); }

bool game::OwnMatchAutoSwitch() { return g_switch; }
void game::SetMatchAutoSwitch(std::optional<bool> on) { g_given_switch = on; }
bool game::MatchAutoSwitch() { return g_given_switch.value_or(g_switch); }

// an edited set is marked: Custom to those without it, who have its weapons from the host
constexpr uint32_t kEditedMark = 0x100;
uint32_t game::MatchWeaponSet() { return IsEdited(g_set) ? kEditedMark | g_set : g_set; }
void game::SetMatchWeaponSet(uint32_t set) {
    uint32_t edited = set & ~kEditedMark;
    g_set = (set & kEditedMark) ? (IsEdited(edited) ? edited : uint32_t(kCustom)) : std::clamp<uint32_t>(set, kRandom, kRandomizeSet);
}

void game::DropPcWeaponSet() {
    if (g_set == kPc) g_set = kRandom;
}

void game::DropRetroWeaponSet() {
    if (IsRetroSet(g_set) && !RetroSetOffered(g_set)) g_set = kRandom;  // one has the PC's guns too
}

game::MatchWeapons game::PickMatchWeapons(X86Context& ctx) {
    constexpr uint32_t kFillRandom = 0xA8030;
    uint32_t multiplayer = R32(kMultiplayer);
    const X86Context before = ctx;
    g_given.reset();
    g_drawn.reset();
    W32(kMultiplayer, 1);
    kernel::CallGuest(ctx, kFillRandom, {});
    W32(kMultiplayer, multiplayer);
    ctx = before;
    // the PC guns by their own numbers, not the records lent to them
    if (IsEdited(g_set) || g_set == kCustom || g_set == kRandomizeSet || (g_set == kPc && game::PcGunsOffered()) || RetroSetOffered(g_set)) return OwnWeapons();
    if (g_drawn) return *g_drawn;
    MatchWeapons weapons{};
    for (uint32_t place = 0; place < kGamePlaces; place++) weapons[place] = G<uint16_t>(kRandomWeapons + place * 2);
    return weapons;
}

void game::GiveMatchWeapons(const MatchWeapons* weapons) {
    g_given.reset();
    if (weapons) g_given = *weapons;
}

namespace {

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

namespace {

constexpr uint32_t kMenuUp = 26, kMenuDown = 27, kMenuAccept = 31, kMenuY = 32, kMenuBack = 34;

uint64_t NowMs() {
    using namespace std::chrono;
    return uint64_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

// the menu keys the page takes for itself, to the game's page nothing: Up and Down always, between our stops; Enter on
// the cards, the bars and the button; Back while a card is open
struct Holds {
    bool up_down = false, accept = false, back = false;
    uint64_t at = 0;
} g_holds;

// the stops Up and Down go through, top to bottom
std::vector<uint32_t> Stops() {
    if (Locked()) {
        std::vector<uint32_t> rows;
        if (PicksGunGame()) rows.push_back(kSpawnsWidget);
        if (PicksTurn()) rows.push_back(kLoadoutsWidget);
        if (rows.empty()) rows.push_back(kCardsWidget);
        return rows;
    }
    std::vector<uint32_t> stops = {kSpawnsWidget, kSetWidget, kCardsWidget, kLoadoutsWidget, kProWidget};
    if (!SetShownOnPage()) {
        stops = {kSpawnsWidget, kLoadoutsWidget, kProWidget};
        if (CardsShown()) stops.insert(stops.begin() + 1, kCardsWidget);
    }
    size_t count = LoadoutCount();
    for (uint32_t i = 0; i < count; i++) stops.push_back(kBarWidgets + i);
    if (AddShown()) stops.push_back(kAddWidget);
    return stops;
}

void Focus(X86Context& ctx, uint32_t record, uint32_t page, uint32_t id) {
    uint32_t to = Chosen(page, id);
    if (!to) return;
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kTellMenus, {record, kFocus, 0, to});
    ctx = before;
    if (R32(page + kFocused) != to) W32(page + kFocused, to);
    g_last_row = id;
}

// the weapons a card can be, for its place in the set
std::vector<uint32_t> CardChoices(int card) {
    std::vector<uint32_t> choices;
    if (card == int(kGamePlaces)) choices.push_back(0);
    for (uint32_t weapon : kChoices)
        if (IsOffered(weapon, uint32_t(card))) choices.push_back(weapon);
    return choices;
}

game::MatchWeapons g_open_from{};  // the set as it was when a card was opened, Random's drawn then

// the cards' choice: a card each while none is open, the open one's weapons while it is
void FillCards(X86Context& ctx, uint32_t player) {
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kTellWidget, {player, kCardsWidget, kClearRows, 0, 0});
    if (g_card_open) {
        for (uint32_t weapon : CardChoices(g_card)) kernel::CallGuest(ctx, kTellWidget, {player, kCardsWidget, kAddRow, Text(" "), weapon});
        kernel::CallGuest(ctx, kTellWidget, {player, kCardsWidget, kSelect, ChoiceLike(g_card_was), 0});
    } else {
        uint32_t first = StartFromLoadout() ? 1 : 0;  // the START card is the loadout's, not to be chosen
        uint32_t end = CardsShown() == 1 ? 1 : kPlaces;
        g_card = std::clamp(g_card, int(first), int(end) - 1);
        for (uint32_t i = first; i < end; i++) kernel::CallGuest(ctx, kTellWidget, {player, kCardsWidget, kAddRow, Text(" "), i});
        kernel::CallGuest(ctx, kTellWidget, {player, kCardsWidget, kSelect, uint32_t(g_card), 0});
    }
    ctx = before;
}

game::MatchWeapons SetNow(X86Context& ctx, uint32_t set) {
    if (set == kRandom && !IsEdited(set)) return game::PickMatchWeapons(ctx);
    return SetShown(set);
}

// a card's weapon kept: Custom's choice, or the set edited
void KeepCard(X86Context& ctx, uint32_t player, uint32_t page, uint32_t set, uint32_t weapon) {
    const X86Context before = ctx;
    uint32_t place = uint32_t(g_card);
    if (set == kCustom) {
        game::Opt().custom_weapons[place] = weapon;
        app::Save();
    } else {
        game::MatchWeapons weapons = g_open_from;
        if (ChoiceLike(weapons[place]) != weapon) weapons[place] = weapon;
        if (set != kRandom && std::ranges::equal(weapons, PresetWeapons(set), {}, {}, ChoiceLike)) {
            Restore(set);
        } else {
            g_edits[set] = weapons;
            g_set = set;
            W32(kWeaponSet, kRandomSet);
        }
        ListSets(ctx, player, page, set);
    }
    ctx = before;
}

void OpenCard(X86Context& ctx, uint32_t player, uint32_t set) {
    if (g_card == 0 && StartFromLoadout()) return;
    g_open_from = SetNow(ctx, set);
    g_card_was = g_open_from[size_t(g_card)];
    g_card_open = true;
    FillCards(ctx, player);
}

void CloseCard(X86Context& ctx, uint32_t player) {
    g_card_open = false;
    FillCards(ctx, player);
}

// the mouse's arrows and wheel: the card's weapon goes to the one before or after it at once
void StepCard(X86Context& ctx, uint32_t player, uint32_t page, uint32_t set, int card, int by) {
    if (game::ModeSpawnWeapons() || (card == 0 && StartFromLoadout())) return;
    if (g_card_open && card != g_card) CloseCard(ctx, player);
    g_card = card;
    std::vector<uint32_t> choices = CardChoices(card);
    if (g_card_open) {
        uint32_t now = kernel::CallGuest(ctx, kTellWidget, {player, kCardsWidget, kSelected, 0, 0});
        auto at = std::ranges::find(choices, now);
        size_t i = at == choices.end() ? 0 : size_t(at - choices.begin());
        uint32_t next = choices[(i + choices.size() + by) % choices.size()];
        kernel::CallGuest(ctx, kTellWidget, {player, kCardsWidget, kSelect, next, 0});
        return;
    }
    g_open_from = SetNow(ctx, set);
    auto at = std::ranges::find(choices, ChoiceLike(g_open_from[size_t(card)]));
    size_t i = at == choices.end() ? 0 : size_t(at - choices.begin());
    KeepCard(ctx, player, page, set, choices[(i + choices.size() + by) % choices.size()]);
    FillCards(ctx, player);
}

wheel::Item PageItem(X86Context& ctx, uint32_t weapon) {
    constexpr uint32_t kRecordMode = 0x30, kSilencedMode = 0x500000F;
    wheel::Item item;
    if (!weapon) return item;
    const X86Context before = ctx;
    uint32_t name = NameOf(ctx, weapon);
    ctx = before;
    if (name) item.name = ui::Utf8({&G<char>(name), strnlen(&G<char>(name), 40)});
    item.record = int(weapon);
    item.random = weapon == game::kRandomize;
    if (item.random) return item;
    item.knife = weapon == game::kKnife && game::KnifeOffered();
    item.pc_gun = game::GunPictureOf(weapon);
    if (weapon < game::kPcGun) {
        item.silenced = game::OwnWeaponWord(weapon, kRecordMode) == kSilencedMode;
        item.pair = weapon == uint32_t(wheel::kPairOfGlocks);
        item.scoped = G<uint16_t>(kRecords + weapon * kRecordSize + kRecordBase) == kScopedSg552 || weapon == kScopedSg552;
    }
    return item;
}

// what Random draws once the match starts, as Randomize shows
wheel::Item DiceItem() {
    wheel::Item item;
    item.name = game::GameText("Random");
    item.record = int(game::kRandomize);
    item.random = true;
    return item;
}

uint64_t g_hovered_at = 0;

// what the overlay draws over the page
bool g_by_keys = true;  // the page's player is on this keyboard and used it last

void ShowOverlay(X86Context& ctx, uint32_t page, uint32_t set, uint32_t focus_id) {
    using loadouts_ui::Page;
    constexpr uint32_t kRect = 0x70;
    Page p;
    p.x = G<int16_t>(page + kRect);
    p.y = G<int16_t>(page + kRect + 2);
    p.left = kPartLeft;
    p.right = kPartRight;
    p.none_text = game::GameText("None");
    if (g_picking) {
        if (!g_loadout) return loadouts_ui::HidePage();
        p.editing = true;
        for (uint32_t i = 0; i < 2; i++) {
            const X86Context before = ctx;
            uint32_t w = kernel::CallGuest(ctx, kTellWidget, {(R32(page + kParent) - kMenus) / kMenusSize, kRows[i].widget, kSelected, 0, 0});
            ctx = before;
            p.edit[i] = PageItem(ctx, w);
            if (focus_id == kRows[i].widget) p.edit_focus = int(i);
        }
        p.edit_top = float(kModsTop + 2 * kModsPitch + 8);
        return loadouts_ui::ShowPage(std::move(p));
    }
    p.map_heading = kMapHeading;
    if (Locked()) {
        p.locked = true;
        p.locked_heading = game::GameText("WEAPONS");
        p.locked_title = game::GameText("Controlled by the game mode");
        char how[256];
        std::snprintf(how, sizeof how, game::GameText(game::ModeWithWeapons()->how).c_str(), int(game::SharpshooterTurn()));
        p.locked_text = how;
        p.locked_top = float(LockedY());
        p.locked_high = float(kLockedHigh);
        return loadouts_ui::ShowPage(std::move(p));
    }
    p.loadouts_heading = float(kLoadoutsHeading - Up());
    p.map_title = game::GameText("MAP WEAPONS");
    p.loadouts_title = game::GameText("LOADOUTS");
    p.cards_top = float(CardsY());
    p.card_wide = kCardWide;
    p.card_gap = kCardGap;
    p.cards_high = kCardsHigh;
    game::MatchWeapons weapons = SetShown(set);
    bool random = set == kRandom && !IsEdited(set);
    if (g_card_open) {
        weapons = g_open_from;
        const X86Context before = ctx;
        weapons[size_t(g_card)] = kernel::CallGuest(ctx, kTell, {Chosen(page, kCardsWidget), kSelected, 0, 0});
        ctx = before;
        random = false;
    }
    if (!game::ModeSpawnWeapons()) {
        for (uint32_t place = 0; place < CardsShown(); place++) {
            wheel::Item item = PageItem(ctx, weapons[place]);
            if (random) item = DiceItem();
            p.cards.push_back(item);
        }
    }
    std::vector<game::Loadout> loadouts = game::OwnLoadouts();
    game::MatchWeapons now = SetShown(set);
    if (StartFromLoadout() && !p.cards.empty()) {
        // the first loadout's first weapon, the set's own while the loadout has the set's
        bool random_start = !loadouts[0].first && set == kRandom && !IsEdited(set);
        p.cards[0] = PageItem(ctx, LoadoutWeapons(loadouts[0], now).first);
        if (random_start) p.cards[0] = DiceItem();
        p.start_locked = true;
    }
    p.start_text = game::GameText("START");
    bool on_cards = focus_id == kCardsWidget;
    if (on_cards) {
        const X86Context before = ctx;
        if (!g_card_open) g_card = int(std::min<uint32_t>(kernel::CallGuest(ctx, kTell, {Chosen(page, kCardsWidget), kSelected, 0, 0}), kPlaces - 1));
        ctx = before;
        p.card_focus = g_card;
    }
    p.card_open = g_card_open;
    p.card_hovered = NowMs() - g_hovered_at < 200 ? g_card_hovered : -1;
    p.bars_top = float(kBarsY - Up());
    p.bar_pitch = kBarPitch;
    p.bar_high = kBarHigh;
    for (size_t i = 0; i < loadouts.size(); i++) {
        game::Loadout l = LoadoutWeapons(loadouts[i], now);
        loadouts_ui::Loadout shown{PageItem(ctx, l.first), PageItem(ctx, l.second)};
        if (!loadouts[i].first && random) shown = {DiceItem(), {}};
        p.loadouts.push_back(shown);
        if (focus_id == kBarWidgets + i) p.bar_focus = int(i);
    }
    p.loadout_text = game::GameText("Loadout");
    p.from_set_text = game::GameText("FROM THE SET");
    p.first_from_set = !loadouts[0].first;
    p.add = loadouts.size() < game::kMostLoadouts;
    if (!game::OwnLoadoutsOn()) {  // everyone starts with the set's starting weapon alone, as the game has it
        wheel::Item start = random ? DiceItem() : PageItem(ctx, now[0] ? now[0] : kP99);
        p.loadouts = {{start, {}}};
        p.bar_focus = -1;
        p.first_from_set = true;
        p.from_set_text = game::GameText("STARTING WEAPON");
        p.add = false;
    }
    p.add_focus = focus_id == kAddWidget;
    p.add_text = game::GameText("Add Loadout");
    p.dim = !game::OwnLoadoutsOn();
    p.bars_right = kBarsRight;
    p.keys_pad = !g_by_keys;
    // the keys for what is selected, in the keyboard's names or the controller's: the page's player's
    bool keyboard = g_by_keys;
    std::string accept = keyboard ? "ENTER" : "A", back = keyboard ? "ESC" : "B", restore = keyboard ? input::FirstKey("reload") : "Y";
    auto say = [](std::string_view what) { return game::GameText(what); };
    bool edited = IsEdited(set) && !game::ModeSpawnWeapons();
    if (focus_id == kCardsWidget && !game::ModeSpawnWeapons()) {
        if (g_card_open) p.map_keys = {{accept, say("Keep")}, {back, say("Cancel")}};
        else p.map_keys = {{accept, say("Change")}};
        if (!g_card_open && edited) p.map_keys.push_back({restore, say("Restore Original")});
    } else if (focus_id == kSetWidget && edited) {
        p.map_keys = {{restore, say("Restore Original")}};
    }
    if (p.bar_focus >= 0) {
        p.bar_keys = {{accept, say("Edit")}};
        if (p.bar_focus > 0) p.bar_keys.push_back({keyboard ? "DEL" : "Y", say("Remove")});
    }
    loadouts_ui::ShowPage(std::move(p));
}

}  // namespace

bool game::ShowsWeaponSets(uint32_t record) {
    constexpr uint32_t kRecordPage = 0x1BC;
    uint32_t page = R32(record + kRecordPage);
    return page && R32(page + kId) == kModsPage;
}

void game::LeaveWeaponSetPage() {
    g_holds = {};
    loadouts_ui::HidePage();
}

bool game::WeaponSetHolds(uint32_t action) {
    if (g_reading || NowMs() - g_holds.at > 250) return false;
    if (action == kMenuUp || action == kMenuDown) return g_holds.up_down;
    if (action == kMenuAccept) return g_holds.accept;
    if (action == kMenuBack) return g_holds.back;
    return false;
}

void game::UpdateWeaponSetKeys(X86Context& ctx, uint32_t record, uint32_t page, bool input) {
    static bool restore_held = false;
    bool restore = input::Held("reload");
    bool restore_now = !std::exchange(restore_held, restore) && restore;
    constexpr int kDelete = 0x2E;  // VK_DELETE: removes a loadout
    static bool delete_held = false;
    bool del = input::KeyHeld(kDelete), delete_now = !std::exchange(delete_held, del) && del;
    if (R32(page + kId) != kModsPage) {
        g_holds = {};
        return;
    }
    const X86Context before = ctx;
    uint32_t focused = R32(page + kFocused), player = (record - kMenus) / kMenusSize;
    uint32_t id = focused ? R32(focused + kId) : 0;
    int keyboard_player = input::KeyboardPlayer();  // -1 while the menus have no player on its port: then anyone's
    g_by_keys = (keyboard_player < 0 || int(player) == keyboard_player) && input::KeyboardActive();
    if (g_picking) {
        g_holds = {};
        ShowOverlay(ctx, page, g_shown_set == ~0u ? g_set : g_shown_set, id);
        ctx = before;
        return;
    }
    auto pressed = [&](uint32_t button) {
        g_reading = true;
        bool down = input && !app::MenuOpen() && Pressed(ctx, record, button);
        g_reading = false;
        ctx = before;
        return down;
    };
    std::vector<uint32_t> stops = Stops();
    auto stop_of = [&](uint32_t of) { return std::ranges::find(stops, of); };
    // the game's focus on a row it hides, or one gone: our last stop instead
    if (focused && stop_of(id) == stops.end()) {
        uint32_t to = stop_of(g_last_row) != stops.end() ? g_last_row : kSetWidget;
        if (id >= kBarWidgets && id <= kAddWidget) to = stops.back();
        Focus(ctx, record, page, to);
        id = to;
    }
    if (focused) g_last_row = id;
    uint32_t set = ChosenSet(ctx, player);
    ctx = before;
    if (set != g_shown_set) {
        g_shown_set = set;
        if (g_card_open) g_card_open = false;
        FillCards(ctx, player);
    }
    // Up and Down through the stops, but not out of an open card
    bool up = pressed(kMenuUp), down = pressed(kMenuDown);
    if ((up || down) && focused && !g_card_open) {
        auto at = stop_of(id);
        size_t i = size_t(at - stops.begin());
        size_t to = up ? (i + stops.size() - 1) % stops.size() : (i + 1) % stops.size();
        Focus(ctx, record, page, stops[to]);
        id = stops[to];
    }
    bool accept = pressed(kMenuAccept), back = pressed(kMenuBack);
    bool restore_pad = pressed(kMenuY);
    // Remove as the legend shows it: Delete from this menu's own keyboard while it is in use, else the controller's Y
    // (the keyboard's E reaches the game as Y too, and is not shown)
    bool remove = g_by_keys ? delete_now : restore_pad;
    size_t count = LoadoutCount();
    if (Locked()) {
        // nothing to choose
    } else if (id == kCardsWidget) {
        if (g_card_open && (back || accept)) {
            uint32_t chosen = kernel::CallGuest(ctx, kTell, {Chosen(page, kCardsWidget), kSelected, 0, 0});
            ctx = before;
            if (accept) KeepCard(ctx, player, page, set, chosen);
            CloseCard(ctx, player);
        } else if (accept) {
            g_card = int(std::min<uint32_t>(kernel::CallGuest(ctx, kTell, {Chosen(page, kCardsWidget), kSelected, 0, 0}), kPlaces - 1));
            ctx = before;
            OpenCard(ctx, player, set);
        } else if ((restore_now || restore_pad) && IsEdited(set)) {
            Restore(set);
            ListSets(ctx, player, page, set);
            FillCards(ctx, player);
        }
    } else if (id == kSetWidget && (restore_now || restore_pad) && IsEdited(set)) {
        Restore(set);
        ListSets(ctx, player, page, set);
        FillCards(ctx, player);
    } else if (id >= kBarWidgets && id < kBarWidgets + count) {
        size_t i = id - kBarWidgets;
        if (accept) {
            g_loadout = i;
            g_pick_next = true;
            g_editing.reset();
            kernel::CallGuest(ctx, kTellMenus, {record, kOpenPage, kModsPage, 0});
            ctx = before;
            g_focus_on = kRows[0].widget;
        } else if (remove && i > 0) {
            std::vector<game::Loadout> loadouts = game::OwnLoadouts();
            loadouts.erase(loadouts.begin() + ptrdiff_t(i));
            game::SetOwnLoadouts(loadouts);
            LayModRows(ctx, page, false);
            Focus(ctx, record, page, kBarWidgets + uint32_t(std::min(i, loadouts.size() - 1)));
            id = R32(R32(page + kFocused) + kId);
        }
    } else if (id == kAddWidget && accept && AddShown()) {
        std::vector<game::Loadout> loadouts = game::OwnLoadouts();
        game::MatchWeapons now = SetShown(set);
        loadouts.push_back({now[0] ? now[0] : kP99, 0});  // the set's starting pistol alone
        game::SetOwnLoadouts(loadouts);
        LayModRows(ctx, page, false);
        Focus(ctx, record, page, kBarWidgets + uint32_t(count));
        id = kBarWidgets + uint32_t(count);
    }
    // the switches
    if (id == kSpawnsWidget || id == kLoadoutsWidget) {
        const uint32_t value = kernel::CallGuest(ctx, kTell, {Chosen(page, id), kSelected, 0, 0});
        const bool on = value != 0;
        ctx = before;
        if (Locked() && id == kLoadoutsWidget) {
            game::SetSharpshooterTurn(value);
        } else if (Locked()) {
            game::SetGunGameGuns(game::GunGameSet((std::min)(value, uint32_t(game::GunGameSet::Mixed))));
        } else if (id == kSpawnsWidget) {
            if (on != game::OwnMapWeapons()) {
                game::SetOwnMapWeapons(on);
                LayModRows(ctx, page, false);
                g_card_open = false;
                FillCards(ctx, player);  // all the cards, or START alone
            }
        } else if (on != game::OwnLoadoutsOn()) {
            game::SetOwnLoadoutsOn(on);
            LayModRows(ctx, page, false);
            g_card_open = false;
            FillCards(ctx, player);  // the START card can be chosen again, or no longer
        }
    }
    count = LoadoutCount();
    bool mine = id == kCardsWidget || id == kAddWidget || (id >= kBarWidgets && id < kBarWidgets + count);
    g_holds = {true, mine, g_card_open && id == kCardsWidget, NowMs()};
    ShowKeysText(ctx, page, "");  // the keys are beside what is selected (ShowOverlay)
    ShowOverlay(ctx, page, set, id);
    ctx = before;
}

bool game::PointAtLoadouts(X86Context& ctx, uint32_t page, int x, int y, bool click) {
    if (!page || R32(page + kId) != kModsPage || g_picking || Locked() || !CardsShown()) return false;
    if (y < CardsY() || y >= CardsY() + kCardsHigh || x < kPartLeft || x >= kPartLeft + CardsWide()) {
        g_card_hovered = -1;
        return false;
    }
    constexpr float wide = kCardWide, kGap = kCardGap;
    int card = std::clamp(int(float(x - kPartLeft) / (wide + kGap)), 0, int(CardsShown()) - 1);
    if (card == 0 && StartFromLoadout()) {  // the loadout's: nothing to point at
        g_card_hovered = -1;
        return true;
    }
    float left = kPartLeft + float(card) * (wide + kGap), right = left + wide;
    g_card_hovered = card;
    g_hovered_at = NowMs();
    uint32_t record = R32(page + kParent), player = (record - kMenus) / kMenusSize;
    uint32_t set = g_shown_set == ~0u ? g_set : g_shown_set;
    const X86Context before = ctx;
    int wheel = input::TakeMenuWheel();
    int by = wheel > 0 ? -1 : wheel < 0 ? 1 : 0;
    if (click && float(x) < left + 8) by = -1;
    if (click && float(x) >= right - 8) by = 1;
    if (by) {
        LOGR("weapon sets: card %d by %d from the mouse", card, by);
        if (R32(page + kFocused) != Chosen(page, kCardsWidget)) Focus(ctx, record, page, kCardsWidget);
        StepCard(ctx, player, page, set, card, by);
        ctx = before;
        return true;
    }
    // over a closed card: the cards' choice is that one, for a click to open it
    if (!g_card_open && card != g_card) {
        g_card = card;
        kernel::CallGuest(ctx, kTellWidget, {player, kCardsWidget, kSelect, uint32_t(card), 0});
        ctx = before;
    }
    return false;
}

bool game::WeaponSetButton(uint32_t id) { return id >= kCardsWidget && id <= kAddWidget; }

bool game::IsWeaponSetKeys(std::string_view text) { return !text.empty() && text == g_keys; }

// the Player Mods page's handler, cdecl (player, page, page id, message, a, b)
X86_EXTERN_FUNC(__imp__sub_0008A3F0);
X86_FUNC(sub_0008A3F0) {
    uint32_t player = R32(ctx.esp + 4), page = R32(ctx.esp + 8), message = R32(ctx.esp + 16);
    uint32_t menus = kMenus + (player & 0xFF) * kMenusSize;
    const X86Context before = ctx;
    if (message == kOpened) {
        if (g_picking && !g_pick_next) g_focus_on = g_loadout ? kBarWidgets + uint32_t(*g_loadout) : kSetWidget;  // back from the weapons
        g_picking = g_pick_next;
        g_pick_next = false;
        if (g_picking) {
            ShowPicks(ctx, player, page);
            ctx = before;
            return kernel::Return(ctx, 1, 0);
        }
        g_loadout.reset();
        g_card_open = false;
        g_keys.clear();  // the page's line is made again
        g_shown_set = ~0u;  // the cards are filled again
        Relabel(ctx, page, false);
        ShowModRows(ctx, player, page);
        ctx = before;
        __imp__sub_0008A3F0(ctx, base);
        g_last_row = 0;
        // the game chooses Friendly Fire, now hidden: the set's row instead, now and once drawn (ExplainWeaponSet)
        if (!g_focus_on || g_focus_on == kRows[0].widget) g_focus_on = kSpawnsWidget;
        if (Locked()) g_focus_on = Stops().front();
        const X86Context after = ctx;
        kernel::CallGuest(ctx, kTellMenus, {menus, kFocus, 0, Chosen(page, g_focus_on)});
        g_last_row = g_focus_on;
        ctx = after;
        return;
    } else if (message == kConfirmed && g_picking) {
        KeepPicks(ctx, player);
        kernel::CallGuest(ctx, kTellMenus, {menus, kGoBack, 0, 0});
        ctx = before;
        return kernel::Return(ctx, 1, 0);
    }
    __imp__sub_0008A3F0(ctx, base);
}

// the Game Rules page's messages through its record (0x92C40, exit_menu.cpp): the page opened, with the game's rows
// filled, and gone back from by its own confirm (from 0x89B20), which keeps the game's rows
void game::RulesPageMessage(X86Context& ctx, uint32_t record, uint32_t message, uint32_t a, uint32_t from) {
    constexpr uint32_t kRecordPage = 0x1BC, kFromConfirm = 0x8A08F;
    constexpr uint32_t kRecordOpened = 0x4C;
    uint32_t page = R32(record + kRecordPage);
    if (!page) return;
    const X86Context before = ctx;
    if (R32(page + kId) != kRulesPage) return;
    uint32_t player = (record - kMenus) / kMenusSize;
    if (message == kGoBack && from == kFromConfirm) KeepRuleRows(ctx, player);
    if (message == kRecordOpened && a == page) ShowRuleRows(ctx, player, page);
    ctx = before;
}

// the multiplayer options' name for the Player Mods page, and what it says of it
uint32_t game::LoadoutText(uint32_t id) {
    constexpr uint32_t kModsName = 0x19D, kModsSays = 0x406;
    if (id == kModsName) return Text("Weapons and Loadout");
    if (id == kModsSays) return Text("Choose the map's weapons, the loadouts players spawn with and Professional Mode.");
    return 0;
}

// Random with the PC guns: the game draws its five from the console's weapons alone. While the PC guns are offered the
// starting weapon stays the game's and the other four are drawn again, each as likely as any other, from all that
// Custom offers but the small pistols, the PC guns among them.
constexpr uint32_t kPistols = 8;  // the first of the choices, after Randomize

void MixInPcGuns() {
    game::MatchWeapons weapons{};
    for (uint32_t place = 0; place < kGamePlaces; place++) weapons[place] = G<uint16_t>(kRandomWeapons + place * 2);
    g_drawn = weapons;
    if (!game::PcGunsOffered() && !game::FamasOffered() && !game::RetroGunsOffered()) return;
    static std::mt19937 random{std::random_device{}()};
    for (uint32_t place = 1; place < kGamePlaces; place++) {
        std::vector<uint32_t> pool;
        for (uint32_t weapon : std::span(kChoices).subspan(1))
            if ((std::ranges::find(kChoices, weapon) >= kChoices + kPistols || weapon == 0x0E || weapon == 0x10) && IsOffered(weapon, place) && std::ranges::find(weapons.begin(), weapons.begin() + place, weapon) == weapons.begin() + place)
                pool.push_back(weapon);
        if (!pool.empty()) weapons[place] = pool[std::uniform_int_distribution<size_t>(0, pool.size() - 1)(random)];
    }
    g_drawn = weapons;
    game::LendPcGuns(weapons);
    for (uint32_t place = 0; place < kPlaces; place++) G<uint16_t>(kRandomWeapons + place * 2) = uint16_t(weapons[place]);
}

// the Random set filled for a match
void FillMatchWeapons(X86Context& ctx, uint8_t* base);
X86_EXTERN_FUNC(__imp__sub_000A8030);
X86_FUNC(sub_000A8030) {
    game::TakeBackExpBow();
    FillMatchWeapons(ctx, base);
    // then the loadouts' weapons, the set's as the match has them
    if (!R32(kMultiplayer)) return game::NoRandomWeapons(), game::PrepareLoadouts({});
    const X86Context after = ctx;
    game::MatchWeapons set{};
    uint32_t chosen = R32(kWeaponSet);
    for (uint32_t place = 0; place < kPlaces; place++)
        set[place] = chosen == kRandomSet ? G<uint16_t>(kRandomWeapons + place * 2)
                     : place < kGamePlaces && chosen < kRandomSet ? G<uint16_t>(kSetWeapons + (chosen * kGamePlaces + place) * 2) : 0;
    for (uint32_t place = 0; place < kPlaces; place++)
        if (RandomPlace(place)) set[place] = game::kRandomize;
    game::PrepareLoadouts(set);
    if (!g_random_places && !game::LoadoutsRandomize()) {
        game::NoRandomWeapons();
    } else {
        std::vector<uint32_t> fixed = game::LoadoutConsoleWeapons();
        fixed.insert(fixed.end(), set.begin(), set.end());
        std::vector<uint32_t> choices;
        for (uint32_t weapon : std::span(kChoices).subspan(1))
            if (IsOffered(weapon, 1)) choices.push_back(weapon);
        game::PrepareRandomWeapons(choices, fixed);
        // what the game itself asks the set for has a weapon of its own
        for (uint32_t place = 0, last = 0; place < kPlaces; place++)
            if (RandomPlace(place)) G<uint16_t>(kRandomWeapons + place * 2) = uint16_t(last = game::RandomWeapon(!place, last));
    }
    ctx = after;
}

bool game::SetStartsRandom() { return RandomPlace(0); }

void FillMatchWeapons(X86Context& ctx, uint8_t* base) {
    g_random_places = 0;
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
    if (R32(kMultiplayer)) game::LendGrapple();
    if (R32(kMultiplayer) && (game::GunGame() || game::Sharpshooter())) return game::ArmGunGame();
    if (R32(kMultiplayer) && game::RoundModeOn()) return game::ArmRoundMode();
    if (!R32(kMultiplayer) || R32(kWeaponSet) != kRandomSet) return;
    if (g_set == kRandom && !IsEdited(g_set) && !g_given) return MixInPcGuns();
    if (g_set == kPc && !IsEdited(g_set) && !g_given && !game::PcGunsOffered()) return;
    if (IsRetroSet(g_set) && !IsEdited(g_set) && !g_given && !RetroSetOffered(g_set)) return;
    game::MatchWeapons weapons = g_given ? *g_given : OwnWeapons();
    std::ranges::transform(weapons, weapons.begin(), game::WithoutPcMp9);
    for (uint32_t& weapon : weapons)
        if (weapon >= game::kPcGun && weapon != game::kRandomize && !game::PcGunOffered(weapon - game::kPcGun)) weapon = kP99;
    game::LendPcGuns(weapons);
    for (uint32_t place = 0; place < kPlaces; place++) {
        if (weapons[place] != game::kRandomize) continue;
        g_random_places |= 1u << place;
        weapons[place] = kP99;  // until all that are the match's anyway have their records (sub_000A8030)
    }
    for (uint32_t place = 0; place < kPlaces; place++) G<uint16_t>(kRandomWeapons + place * 2) = uint16_t(weapons[place]);
}

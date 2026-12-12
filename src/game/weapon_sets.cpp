// PC Weapons and Custom among the multiplayer weapon sets. The game keeps either as Random, whose five weapons it picks
// anew for each match and which are ours instead. Custom's are picked on the Player Mods page itself: confirmed with
// Custom chosen, it opens again with a weapon in each of its five rows.
#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "app/app.h"
#include "common/options.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/pc_guns.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kWeaponSet = 0x26004C;
constexpr uint32_t kRandomSet = 10;
constexpr uint32_t kRandomWeapons = 0x17E63C;  // 5 words: the starting weapon first
constexpr uint32_t kPlaces = 5;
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
                              {0x1000008D, 0x26005C}};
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
uint32_t g_set = kRandom;                                    // while the game has Random
std::optional<game::MatchWeapons> g_given;                   // a LAN host's
bool g_picking = false;                                      // the page shows Custom's weapons
bool g_pick_next = false;                                    // the next time it opens
bool g_to_top = false;                                       // and starts on its first row, once drawn

constexpr uint32_t kRonin = 0x52;       // nobody starts with one
constexpr uint32_t kScopedSg552 = 0x19;  // named as the one without
// what Custom offers: those Random draws from, which every match has loaded, and the PC's
constexpr uint32_t kChoices[] = {
    0x02, 0x06, 0x0A, 0x0C, 0x0E, 0x10, 0x42,        // pistols
    0x12, game::kPcGun + 1, 0x14, game::kPcGun,      // submachine guns
    0x16, kScopedSg552, 0x1A, 0x1C,                  // rifles, the shotgun
    0x1E, 0x24, 0x11, game::kPcGun + 2, 0x33,        // sniper rifles, the crossbow, the heavy ones
    0x2A, 0x2C, 0x2E,                                // launchers
    0x34, 0x35, 0x36, 0x37, 0x3A, 0x3B, kRonin,      // thrown and placed
};

bool IsOffered(uint32_t weapon, uint32_t place) {
    if (std::ranges::find(kChoices, weapon) == std::end(kChoices)) return false;
    if (weapon >= game::kPcGun && !game::PcGunsOffered()) return false;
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

// the page's labels: the title, then the rows'
std::array<uint32_t, kPlaces + 1> g_own_labels{};  // the game's own texts, 0 while they show

void Relabel(X86Context& ctx, uint32_t page, bool picking) {
    constexpr std::string_view kOurs[] = {"Custom Weapons", "Starting Weapon", "Weapon 2",
                                          "Weapon 3",       "Weapon 4",        "Weapon 5"};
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

void ShowPicks(X86Context& ctx, uint32_t player, uint32_t page) {
    for (uint32_t place = 0; place < kPlaces; place++) {
        uint32_t widget = kRows[place].widget;
        kernel::CallGuest(ctx, kTellWidget, {player, widget, kClearRows, 0, 0});
        for (uint32_t weapon : kChoices)
            if (IsOffered(weapon, place))
                kernel::CallGuest(ctx, kTellWidget, {player, widget, kAddRow, NameOf(ctx, weapon), weapon});
        kernel::CallGuest(ctx, kTellWidget, {player, widget, kSelect, Choice(place), 0});
    }
    Relabel(ctx, page, true);
}

void KeepPicks(X86Context& ctx, uint32_t player) {
    auto& picks = game::Opt().custom_weapons;
    for (uint32_t place = 0; place < kPlaces; place++)
        picks[place] = kernel::CallGuest(ctx, kTellWidget, {player, kRows[place].widget, kSelected, 0, 0});
    app::Save();
}

}  // namespace

void game::TellWeaponSets(X86Context& ctx, uint8_t* base, void (*tell)(X86Context&, uint8_t*)) {
    uint32_t page = R32(ctx.esp + 4), message = R32(ctx.esp + 12), value = R32(ctx.esp + 20);
    if (R32(ctx.esp + 8) != kSetWidget || g_picking) return tell(ctx, base);
    if (message == kAddRow && value == kRandomSet) {
        const X86Context before = ctx;
        if (PcGunsOffered()) kernel::CallGuest(ctx, kTellWidget, {page, kSetWidget, kAddRow, Text("PC Weapons"), kPc});
        kernel::CallGuest(ctx, kTellWidget, {page, kSetWidget, kAddRow, Text("Custom"), kCustom});
        ctx = before;
    }
    if (message == kSelect && R32(ctx.esp + 16) == kRandomSet) W32(ctx.esp + 16, g_set);
    tell(ctx, base);
    if (message != kSelected) return;
    g_set = std::clamp<uint32_t>(ctx.eax, kRandom, kCustom);
    if (ctx.eax > kRandomSet) ctx.eax = kRandomSet;
}

bool game::ExplainWeaponSet(X86Context& ctx, uint32_t page) {
    constexpr uint32_t kLine = 0x25FC18;
    uint32_t line = R32(kLine), widget = line && page ? R32(page + kFocused) : 0;
    if (!widget || R32(page + kId) != kModsPage) return false;
    const X86Context before = ctx;
    if (g_picking && g_to_top) {
        kernel::CallGuest(ctx, kTellMenus, {R32(page + kParent), kFocus, 0, Child(page, kRows[0].widget, kSelector)});
        g_to_top = false;
    }
    uint32_t id = R32(widget + kId);
    uint32_t text = 0;
    if (g_picking) {
        text = Text(id == kRows[0].widget ? "The weapon everyone starts with." : "A weapon to find in the level.");
    } else if (id == kSetWidget) {
        uint32_t chosen = kernel::CallGuest(ctx, kTell, {widget, kSelected, 0, 0});
        if (chosen == kPc) text = Text("Fight with guns from the PC version.");
        if (chosen == kCustom) text = Text("Five weapons of your choice. Confirm to pick them.");
    }
    if (text) kernel::CallGuest(ctx, kTell, {line, kSetText, text, 0});
    ctx = before;
    return text != 0;
}

uint32_t game::WeaponSetText(uint32_t id, uint32_t from) {
    constexpr uint32_t kRandomText = 0x1B2, kMatchPage = 0x89587;
    if (id != kRandomText || from != kMatchPage || g_set == kRandom) return 0;
    return Text(g_set == kPc ? "PC Weapons" : "Custom");
}

uint32_t game::MatchWeaponSet() { return g_set; }
void game::SetMatchWeaponSet(uint32_t set) { g_set = std::clamp<uint32_t>(set, kRandom, kCustom); }

game::MatchWeapons game::PickMatchWeapons(X86Context& ctx) {
    constexpr uint32_t kFillRandom = 0xA8030;
    uint32_t multiplayer = R32(kMultiplayer);
    const X86Context before = ctx;
    g_given.reset();
    W32(kMultiplayer, 1);
    kernel::CallGuest(ctx, kFillRandom, {});
    W32(kMultiplayer, multiplayer);
    ctx = before;
    MatchWeapons weapons;
    for (uint32_t place = 0; place < kPlaces; place++) weapons[place] = G<uint16_t>(kRandomWeapons + place * 2);
    return weapons;
}

void game::GiveMatchWeapons(const MatchWeapons* weapons) {
    g_given.reset();
    if (weapons) g_given = *weapons;
}

// the Player Mods page's handler, cdecl (player, page, page id, message, a, b)
X86_EXTERN_FUNC(__imp__sub_0008A3F0);
X86_FUNC(sub_0008A3F0) {
    uint32_t player = R32(ctx.esp + 4), page = R32(ctx.esp + 8), message = R32(ctx.esp + 16);
    uint32_t menus = kMenus + (player & 0xFF) * kMenusSize;
    const X86Context before = ctx;
    if (message == kOpened) {
        g_picking = g_pick_next;
        g_pick_next = false;
        if (g_picking) {
            ShowPicks(ctx, player, page);
            ctx = before;
            return kernel::Return(ctx, 1, 0);
        }
        Relabel(ctx, page, false);
        ctx = before;
    } else if (message == kConfirmed && g_picking) {
        KeepPicks(ctx, player);
        for (int i = 0; i < 2; i++) kernel::CallGuest(ctx, kTellMenus, {menus, kGoBack, 0, 0});  // past Player Mods
        ctx = before;
        return kernel::Return(ctx, 1, 0);
    } else if (message == kConfirmed) {
        uint32_t set = kernel::CallGuest(ctx, kTellWidget, {player, kSetWidget, kSelected, 0, 0});
        if (set == kRandomSet && g_set == kCustom) {
            for (const Row& row : kRows)
                W32(row.value, kernel::CallGuest(ctx, kTellWidget, {player, row.widget, kSelected, 0, 0}));
            g_pick_next = true;
            kernel::CallGuest(ctx, kTellMenus, {menus, kOpenPage, kModsPage, 0});
            g_to_top = true;
            ctx = before;
            return kernel::Return(ctx, 1, 0);
        }
        ctx = before;
    }
    __imp__sub_0008A3F0(ctx, base);
}

// the Random set filled for a match
X86_EXTERN_FUNC(__imp__sub_000A8030);
X86_FUNC(sub_000A8030) {
    __imp__sub_000A8030(ctx, base);
    if (!R32(kMultiplayer) && game::MissionGunLender()) return;
    game::TakeBackPcGuns();
    if (!R32(kMultiplayer) || R32(kWeaponSet) != kRandomSet || (g_set == kRandom && !g_given)) return;
    constexpr uint32_t kP99 = 0x06, kTacticalSniper = 0x1E;
    std::array<uint32_t, kPlaces> weapons = {kP99, game::kPcGun, game::kPcGun + 1, game::kPcGun + 2, kTacticalSniper};
    if (g_set == kPc && !g_given && !game::PcGunsOffered()) return;
    if (g_set == kCustom)
        for (uint32_t place = 0; place < kPlaces; place++) weapons[place] = Choice(place);
    if (g_given) weapons = *g_given;
    for (uint32_t& weapon : weapons)
        if (weapon >= game::kPcGun && !game::PcGunsOffered()) weapon = kP99;
    game::LendPcGuns(weapons);
    for (uint32_t place = 0; place < kPlaces; place++) G<uint16_t>(kRandomWeapons + place * 2) = uint16_t(weapons[place]);
}

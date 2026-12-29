// Gun Game, Infection and One in the Chamber are played without the maps' remote controlled tanks and helicopters.
// The setup's Mini Vehicles row (0x10000228, on the page whose handler is 0x8A0A0) is not there while one of them is
// chosen; the choice the player made stays kept for the other modes. It showed Off and could not be reached, which looked
// broken. Bomb Defusal sells the grapple gun, so the page's row for it (0x10000227) is not there either.
// The page's Fixed Gun Emplacements row (0x1000009F), Off and On in the game, gets a row for each gun. The game picks the
// gun by the weapon set, and at random with Random, which every set of ours is to it: each copy of a match over the
// network then drew its own, as it did for Mini Vehicles' Random. There both are drawn from the match's seed and the
// place, the same on every copy.

#include <cstring>
#include <iterator>
#include <random>
#include <string>

#include "common/guest_call.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/gun_game.h"
#include "game/lan_match.h"
#include "game/menu_widgets.h"
#include "game/round_modes.h"
#include "kernel/memory.h"

namespace {

using kernel::R32;
using kernel::W32;

constexpr uint32_t kMiniVehicles = 0x260064;  // 0 Off, 1 tanks, 2 helicopters, 3 random
constexpr uint32_t kRow = 0x10000228;
constexpr uint32_t kTellWidget = 0x72820;  // (player, id, message, a, b)
constexpr uint32_t kGrappleRow = 0x10000227;
constexpr uint32_t kSelect = 0x1E;         // value
constexpr uint32_t kConfirmed = 0x4B, kOpened = 0x4C;

// Fixed Gun Emplacements: 0 Off, 1 the weapon set's, 2 any, then one of these. By their rows of the game's table (0x163A30).
constexpr uint32_t kFixedGuns = 0x260050, kWeaponSet = 0x26004C, kFixedGunsRow = 0x1000009F;
constexpr uint32_t kClearRows = 0x17, kAddRow = 0x10;  // (text, value)
constexpr uint32_t kAnyGun = 2, kFirstGun = 3, kGunRows = 10;
struct FixedGun {
    const char* name;
    uint32_t row;
};
constexpr FixedGun kGuns[] = {{"Rocket Launcher", 0}, {"Machine Gun", 1}, {"Minigun", 2}, {"FAMAS", 3},
                              {"Grenade Launcher", 5}, {"Flak", 7}, {"Laser", 9}};

// guest memory for a text that stays
uint32_t Text(const char* english) {
    const std::string text = game::GameText(english);
    const uint32_t at = mem::AllocSystem(uint32_t(text.size()) + 1);
    std::memcpy(&kernel::G<char>(at), text.c_str(), text.size() + 1);
    return at;
}

void ListFixedGuns(X86Context& ctx, uint32_t player) {
    static const uint32_t off = Text("Off"), by_set = Text("By Weapon Set"), any = Text("Random");
    static uint32_t names[std::size(kGuns)];
    const X86Context keep = ctx;
    auto tell = [&](uint32_t message, uint32_t a, uint32_t b) { kernel::CallGuest(ctx, kTellWidget, {player, kFixedGunsRow, message, a, b}); };
    tell(kClearRows, 0, 0);
    tell(kAddRow, off, 0);
    tell(kAddRow, by_set, 1);
    tell(kAddRow, any, kAnyGun);
    for (size_t i = 0; i < std::size(kGuns); i++) {
        if (!names[i]) names[i] = Text(kGuns[i].name);
        tell(kAddRow, names[i], kFirstGun + uint32_t(i));
    }
    const uint32_t chosen = R32(kFixedGuns);
    tell(kSelect, chosen < kFirstGun + std::size(kGuns) ? chosen : 1, 0);
    ctx = keep;
}

// below a number, by the match and the place of what is drawn for; the runtime's own without a match over the network
uint32_t Draw(uint32_t place, uint32_t kind, uint32_t below) {
    static std::mt19937 own{std::random_device{}()};
    const uint32_t seed = game::LanSeed();
    if (!seed) return own() % below;
    std::seed_seq which{seed, kind, R32(place), R32(place + 4), R32(place + 8)};
    return std::mt19937(which)() % below;
}

// a row of the page, its label and its choice, there or not
void ShowRow(X86Context& ctx, uint32_t page, uint32_t id, bool shown) {
    using namespace game::widgets;
    constexpr uint32_t kFirstChild = 0x94, kChildLink = 0xA0, kId = 0x18, kClass = 0x7B;
    const uint32_t first = R32(page + kFirstChild);
    for (uint32_t w = first ? first - R32(page + kChildLink) * 4 : 0; w; w = R32(w)) {
        if (R32(w + kId) != id) continue;
        const uint8_t kind = kernel::G<uint8_t>(w + kClass);
        if (kind == Type::kText) Post(ctx, w, kSetFlags, shown ? kStill : kAway);
        if (kind == Type::kSelector) Post(ctx, w, kSetFlags, shown ? kSelectable : kAway);
    }
}

bool NoVehicles() { return game::GunGame() || game::Sharpshooter() || game::RoundModeOn(); }

}  // namespace

// the setup page with Mini Vehicles, cdecl (player, ..., message at the fourth)
X86_EXTERN_FUNC(__imp__sub_0008A0A0);
X86_FUNC(sub_0008A0A0) {
    const uint32_t player = R32(ctx.esp + 4), page = R32(ctx.esp + 8), message = R32(ctx.esp + 0x10);
    const uint32_t kept = R32(kMiniVehicles);
    __imp__sub_0008A0A0(ctx, base);
    if (message == kConfirmed && NoVehicles()) W32(kMiniVehicles, kept);
    if (message != kOpened) return;
    ListFixedGuns(ctx, player);
    const X86Context keep = ctx;
    ShowRow(ctx, page, kRow, !NoVehicles());
    ShowRow(ctx, page, kGrappleRow, !game::BombDefusal());
    ctx = keep;
}

// places a remote controlled vehicle of a match's level, cdecl (place, ...); none when the setting is 0
X86_EXTERN_FUNC(__imp__sub_000266F0);
X86_FUNC(sub_000266F0) {
    constexpr uint32_t kMultiplayer = 0x260018, kRandom = 3, kTank = 1;
    const uint32_t kept = R32(kMiniVehicles);
    if (NoVehicles()) W32(kMiniVehicles, 0);
    else if (kept == kRandom && R32(kMultiplayer)) W32(kMiniVehicles, kTank + Draw(R32(ctx.esp + 4), 1, 2));
    if (kept && R32(kMultiplayer)) LOGR("vehicles: %u placed for %u", R32(kMiniVehicles), kept);
    __imp__sub_000266F0(ctx, base);
    W32(kMiniVehicles, kept);
}

// places a fixed gun, cdecl (place, turn, ...): a match's by its weapon set, whose own is in the table's row of its number
X86_EXTERN_FUNC(__imp__sub_00026BA0);
X86_FUNC(sub_00026BA0) {
    constexpr uint32_t kMultiplayer = 0x260018, kRandomSet = 10;
    const uint32_t chosen = R32(kFixedGuns), set = R32(kWeaponSet);
    if (!R32(kMultiplayer) || !chosen) return __imp__sub_00026BA0(ctx, base);
    uint32_t row = set;
    if (chosen >= kFirstGun && chosen < kFirstGun + std::size(kGuns)) row = kGuns[chosen - kFirstGun].row;
    else if (chosen == kAnyGun || set >= kRandomSet) row = Draw(R32(ctx.esp + 4), 2, kGunRows);
    LOGR("fixed guns: row %u of the game's, for %u", row, chosen);
    W32(kWeaponSet, row);
    __imp__sub_00026BA0(ctx, base);
    W32(kWeaponSet, set);
}

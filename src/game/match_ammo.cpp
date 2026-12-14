// Two players' ammo panel has three items, all of them text, so there is no item to stand for a picture. What to draw is
// taken from the number as the game wrote it, rounds-carried for a gun and a percentage for what has a bar, and from the
// record of the weapon in hand.
#include "game/match_ammo.h"

#include <algorithm>
#include <cstdlib>
#include <string>

#include "common/options.h"
#include "game/ammo_rounds.h"
#include "game/energy_bar.h"
#include "game/hud_marks.h"
#include "game/sharp_hud.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kPlayers = 4, kPlayerObjects = 0x1F6654;
constexpr uint32_t kObjectType = 0xDB, kObjectData = 0xBC, kObjectHands = 0xB8, kObjectState = 0xD2;
constexpr uint8_t kAlive = 3;
constexpr uint16_t kMissileView = 0x0B;  // its two texts are the missile's own
constexpr uint32_t kInHand = 0x52;
constexpr uint32_t kPlayerHud = 0x770, kAmmoSlot = 0x08, kSlotItems = 0x08, kSlotShown = 0x1C;
constexpr uint32_t kAmmoPanel = 0x180FBC;
constexpr uint32_t kRadarSlot = kAmmoSlot + 14 * 0x20, kRadarPanel = 0x1806D8;
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C, kKind = 0x90, kClip = 0x92;
constexpr uint8_t kBlueBar = 0x14;
constexpr int kMostRounds = 60;  // a longer column has no room
// 2D item
constexpr uint32_t kText = 0x18, kTextLength = 0x20, kItemY = 0x26, kItemH = 0x2E, kItemLayer = 0x38;
constexpr uint8_t kHidden = 0xFF;

struct Shown {
    uint32_t item = 0, hud = 0;
    bool bar = false, blue = false;
    int kind = -1, left = 0, clip = 0;  // left: of a hundred for a bar
};

Shown ShownFor(uint32_t player) {
    Shown none;
    if (!game::Opt().ammo_counter_multiplayer || !R32(kMultiplayer) || player >= kPlayers) return none;
    uint32_t object = R32(kPlayerObjects + player * 4);
    // a level that ends leaves its freed player there for a moment
    if (!object || G<uint8_t>(object + kObjectType) != kAlive || G<uint16_t>(object + kObjectState) == kMissileView) return none;
    uint32_t controller = R32(object + kObjectData), hands = R32(object + kObjectHands);
    uint32_t hud = controller ? R32(controller + kPlayerHud) : 0;
    if (!hud || !hands) return none;
    uint32_t slot = hud + kAmmoSlot, items = R32(slot + kSlotItems);
    if (R32(slot) != kAmmoPanel || !G<uint8_t>(slot + kSlotShown) || !items) return none;
    Shown shown;
    shown.hud = hud;
    shown.item = R32(items);
    uint32_t text = shown.item ? R32(shown.item + kText) : 0;
    if (!text || !G<uint16_t>(shown.item + kTextLength) || G<uint8_t>(shown.item + kItemLayer) == kHidden) return none;
    std::string number;
    for (uint32_t i = 0; i < 16 && G<char>(text + i); i++) number += G<char>(text + i);
    if (number.empty() || number[0] < '0' || number[0] > '9') return none;
    shown.left = std::atoi(number.c_str());

    int weapon = G<int8_t>(hands + kInHand);
    if (weapon <= 0) return none;
    uint32_t record = kRecords + uint32_t(weapon) * kRecordSize;
    uint8_t kind = G<uint8_t>(record + kKind);
    if (number.find('-') == std::string::npos) {
        shown.bar = true, shown.blue = kind == kBlueBar;
        return shown;
    }
    shown.kind = game::RoundsOf(kind), shown.clip = G<uint16_t>(record + kClip);
    return shown.kind < 0 || shown.clip <= 0 || shown.clip > kMostRounds ? none : shown;
}

// where the column must end: below the radar, in the same corner, or at the top of the view
float TopFor(uint32_t hud, uint32_t view) {
    constexpr float kFromEdge = 12, kFromRadar = 6;
    float top = G<float>(view + game::hud::kViewTop) + kFromEdge;
    uint32_t slot = hud + kRadarSlot, items = R32(slot) == kRadarPanel ? R32(slot + kSlotItems) : 0;
    uint32_t radar = items && game::RadarShown() ? R32(items) : 0;
    if (!radar) return top;
    return std::max(top, float(G<int16_t>(radar + kItemY) + G<int16_t>(radar + kItemH)) + kFromRadar);
}

}  // namespace

uint32_t game::MatchAmmoText(uint32_t player) { return ShownFor(player).item; }

void game::DrawMatchAmmo(X86Context& ctx, uint32_t player, float right) {
    constexpr float kOverText = 18, kBarHigh = 88;  // as in a mission
    constexpr float kLeast = 24;                    // however little room a low view has
    Shown shown = ShownFor(player);
    uint32_t view = R32(hud::kViews + player * 4), like = shown.item && view ? hud::AnyTexture() : 0;
    if (!like) return;
    float foot = float(G<int16_t>(shown.item + kItemY)) - kOverText;
    float most = std::max(foot - TopFor(shown.hud, view), kLeast);
    X86Context before = ctx;
    if (shown.bar) {
        PaintEnergyBar(ctx, like, view, {right, foot, std::min(kBarHigh, most)},
                       std::clamp(float(shown.left) / 100, 0.0f, 1.0f), shown.blue);
    } else {
        PaintAmmoRounds(ctx, like, view, {right, foot, most}, shown.kind, std::min(shown.left, shown.clip), shown.clip,
                        Opt().ammo_counter_multiplayer > 1);
    }
    EndSharp();
    ctx = before;
}

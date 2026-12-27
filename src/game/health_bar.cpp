// A player's HUD has 22 panel slots, filled from one table in single player and another in multiplayer. The single
// player's leaves slot 14 empty, so the multiplayer's health panel goes there. It keeps the player's health and armour
// by itself; its place, which its own init works out in multiplayer alone (0xB2750), is given here, and its art, which
// single player levels do not have, is read from a multiplayer one's (bar_art.cpp). The wheel's panel stays, as it
// also shows the actions' icons, what was picked up and the red flashes of damage.
#include "game/spectate.h"
#include "game/health_bar.h"

#include <algorithm>
#include <mutex>
#include <set>

#include "common/match_slots.h"
#include "common/options.h"
#include "game/bar_art.h"
#include "game/breath_bar.h"
#include "game/sharp_hud.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kSinglePanels = 0x180EE0;  // the single player's table of descriptors
constexpr uint32_t kBarPanel = 0x181138;
constexpr uint32_t kWheelPanel = 0x17FDE8;
constexpr uint32_t kWheelSlot = 1;
constexpr uint32_t kBarSlot = 14;

// HUD: its slots; a slot: descriptor, items and whether it is shown
constexpr uint32_t kSlots = 0x08;
constexpr uint32_t kSlotSize = 0x20;
constexpr uint32_t kSlotItems = 0x08;
constexpr uint32_t kSlotShown = 0x1C;  // byte
// the bar's items
constexpr uint32_t kFrame = 0, kHealth = 2, kArmour = 3, kFlash = 4;
constexpr uint32_t kWheelPieces = 16;  // the wheel's first items: armour and health, eight of each

// 2D item, frame pixels
constexpr uint32_t kItemTexture = 0x0C;
constexpr uint32_t kItemColour = 0x10;  // RGBA, 0x80 whole
constexpr uint32_t kItemX = 0x24;  // shorts
constexpr uint32_t kItemY = 0x26;
constexpr uint32_t kItemTextureSize = 0x28;
constexpr uint32_t kItemW = 0x2C;
constexpr uint32_t kItemH = 0x2E;
constexpr uint32_t kItemUw = 0x34;
constexpr uint32_t kItemVh = 0x36;
constexpr uint32_t kItemLayer = 0x38;  // byte
constexpr uint8_t kHidden = 0xFF;
// as in multiplayer, from the left and the bottom of the screen
constexpr int kLeft = 50;
constexpr int kBottom = 440;
constexpr int kWidth = game::kBarArtWidth, kHeight = game::kBarArtHeight;

constexpr uint32_t kPlayerHud = 0x770;   // controller: its HUD
constexpr uint32_t kDamageFlash = 0x8F8;  // controller: a byte, what is left of it

constexpr uint32_t kPlayer = 0x8DE;       // a signed byte
constexpr uint32_t kHealthLeft = 0x824;   // float, of 100 and the player's handicap
constexpr uint32_t kArmourLeft = 0x840;   // float, of 50
constexpr uint32_t kHandicaps = match_slots::kHandicaps;  // by player, an int
constexpr uint32_t kProfileSize = match_slots::kSize;

bool Single() { return R32(kMultiplayer) == 0; }
bool Modern() { return Single() ? game::Opt().health_bar >= 2 : game::Opt().health_bar_multiplayer >= 1; }
// in single player: in place of the wheel
bool LineChosen() { return game::Opt().health_bar != 0; }
uint32_t SlotAt(uint32_t hud, uint32_t index) { return hud + kSlots + index * kSlotSize; }
uint32_t Item(uint32_t slot, uint32_t index) {
    uint32_t items = R32(slot + kSlotItems);
    return items ? R32(items + index * 4) : 0;
}
// the wheels' panels seen, each kept while it is one
std::mutex g_wheels_lock;
std::set<uint32_t> g_wheels;
constexpr uint32_t kHealthPieces = 8;  // after the armour's eight, round the same middle as theirs

bool HasBar(uint32_t hud) { return Single() && R32(SlotAt(hud, kBarSlot)) == kBarPanel; }

}  // namespace

void game::OfferHealthBar() { kernel::W32(kSinglePanels + kBarSlot * 4, kBarPanel); }

void game::PlaceHealthBar(uint32_t hud) {
    if (!HasBar(hud)) return;
    uint32_t slot = SlotAt(hud, kBarSlot);
    uint32_t frame = Item(slot, kFrame), health = Item(slot, kHealth), armour = Item(slot, kArmour);
    uint32_t flash = Item(slot, kFlash);
    if (!frame || !health || !armour || !flash) return;
    auto place = [flash](uint32_t item, Sharp what, int x, int y) {
        // any texture that is there, for the 2D layer to draw the item at all
        kernel::W32(item + kItemTexture, R32(flash + kItemTexture));
        kernel::W32(item + kItemTextureSize, R32(flash + kItemTextureSize));
        G<int16_t>(item + kItemX) = int16_t(x);
        G<int16_t>(item + kItemY) = int16_t(y);
        G<int16_t>(item + kItemW) = int16_t(kWidth);
        G<int16_t>(item + kItemH) = int16_t(kHeight);
        G<int16_t>(item + kItemUw) = int16_t(kWidth);
        G<int16_t>(item + kItemVh) = int16_t(kHeight);
        MarkSharp(item, what);
    };
    constexpr int kTop = kBottom - kHeight;
    place(frame, Sharp::BarFrame, kLeft, kTop);
    place(health, Sharp::BarHealth, kLeft, kTop);
    place(armour, Sharp::BarArmour, kLeft + 8, kTop + 4);
}

// a frame of a player's panels, cdecl (controller, whether to): the setting may have changed since the last
X86_EXTERN_FUNC(__imp__sub_000B6190);
X86_FUNC(sub_000B6190) {
    uint32_t controller = R32(ctx.esp + 4);
    uint32_t hud = controller ? R32(controller + kPlayerHud) : 0;
    game::ShowBreathBar(controller);
    if (hud && HasBar(hud)) {
        bool on = LineChosen() && (Modern() || game::LoadBarArt(ctx));
        bool shown = on && G<uint8_t>(SlotAt(hud, kWheelSlot) + kSlotShown);
        G<uint8_t>(SlotAt(hud, kBarSlot) + kSlotShown) = shown;
    }
    __imp__sub_000B6190(ctx, base);
}

// a frame of the wheel's panel, cdecl (controller, slot)
X86_EXTERN_FUNC(__imp__sub_000B2B50);
X86_FUNC(sub_000B2B50) {
    uint32_t slot = R32(ctx.esp + 8);
    __imp__sub_000B2B50(ctx, base);
    // the 007 a Bond Move shows is one of its pieces: in the middle and below the objectives' box, not at the box's height
    constexpr uint32_t kBondMove = 16;
    constexpr int16_t kBondMoveY = 152;  // its middle, of 480
    if (uint32_t mark = Single() && R32(slot) == kWheelPanel ? Item(slot, kBondMove) : 0) {
        G<int16_t>(mark + kItemY) = kBondMoveY;
        game::CenterItem(mark);
    }
    bool on = LineChosen() && (Modern() || game::BarTexture(game::BarPart::Frame));
    if (Single() && R32(slot) == kWheelPanel) {
        std::lock_guard<std::mutex> lock(g_wheels_lock);
        g_wheels.insert(slot);
    }
    if (!on || !Single() || R32(slot) != kWheelPanel) return;
    for (uint32_t i = 0; i < kWheelPieces; i++) {
        if (uint32_t item = Item(slot, i)) G<uint8_t>(item + kItemLayer) = kHidden;
    }
}

std::vector<game::WheelRim> game::WheelRims() {
    std::vector<WheelRim> rims;
    if (!Single() || LineChosen()) return rims;
    std::lock_guard<std::mutex> lock(g_wheels_lock);
    for (auto it = g_wheels.begin(); it != g_wheels.end();) {
        uint32_t slot = *it;
        if (R32(slot) != kWheelPanel) {
            it = g_wheels.erase(it);
            continue;
        }
        ++it;
        if (!G<uint8_t>(slot + kSlotShown)) continue;
        // the health's pieces have their places when they are hidden too
        float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
        uint32_t first = 0, colour = 0, armour = 0;
        std::vector<uint32_t> pieces;
        for (uint32_t i = 0; i < kWheelPieces; i++) {
            uint32_t item = Item(slot, i);
            if (item) pieces.push_back(item);
            if (item && i < kHealthPieces && !armour && G<uint8_t>(item + kItemLayer) != kHidden) armour = R32(item + kItemColour);
            if (!item || i < kHealthPieces) continue;
            if (!colour) colour = R32(item + kItemColour);
            if (!first) first = item;
            float x = G<int16_t>(item + kItemX), y = G<int16_t>(item + kItemY);
            left = std::min(left, x), top = std::min(top, y);
            right = std::max(right, x + G<int16_t>(item + kItemW)), bottom = std::max(bottom, y + G<int16_t>(item + kItemH));
        }
        if (first && bottom > top) rims.push_back({first, std::move(pieces), (left + right) / 2, (top + bottom) / 2, (bottom - top) / 2, armour ? armour : colour});
    }
    return rims;
}

// The game makes the line as long as what the player has left, also past its picture, which then repeats across the screen
static void KeepInFrame(uint32_t item) {
    for (uint32_t size : {kItemW, kItemUw}) G<int16_t>(item + size) = std::min(G<int16_t>(item + size), int16_t(kWidth));
}

// The panel's frame stands for the whole of the modern bar, which is drawn with what the player has left; the game still
// decides when it shows.
static void ModernBar(uint32_t controller, uint32_t slot) {
    uint32_t frame = Item(slot, kFrame), health = Item(slot, kHealth), armour = Item(slot, kArmour);
    if (!frame || !health || !armour) return;
    KeepInFrame(health);
    KeepInFrame(armour);
    if (!Modern()) {
        if (game::SharpItem(frame) != game::Sharp::ModernBar) return;
        game::ForgetSharp(frame);
        if (Single()) game::MarkSharp(frame, game::Sharp::BarFrame);
        return;
    }
    int32_t handicap = G<int32_t>(kHandicaps + uint32_t(G<int8_t>(controller + kPlayer)) * kProfileSize);
    float most = std::max(float(handicap) + 100, 1.0f);
    game::MarkModernBar(frame, {G<float>(controller + kHealthLeft) / most, G<float>(controller + kArmourLeft) / 50});
    G<uint8_t>(health + kItemLayer) = kHidden;
    G<uint8_t>(armour + kItemLayer) = kHidden;
}

// and of the bar's: in single player the wheel's panel has the flashes of damage, and lets them fade
X86_EXTERN_FUNC(__imp__sub_000B2870);
X86_FUNC(sub_000B2870) {
    uint32_t controller = R32(ctx.esp + 4), slot = R32(ctx.esp + 8);
    if (!Single()) {
        // one who watches the others sees the health of the one watched
        const int8_t player = controller ? G<int8_t>(controller + kPlayer) : -1;
        const int32_t handicap = player >= 0 ? G<int32_t>(kHandicaps + uint32_t(player) * kProfileSize) : 0;
        float health = 0, armour = 0;
        const bool watching = player >= 0 && game::SpectatedHealth(uint32_t(player), std::max(float(handicap) + 100, 1.0f), health, armour);
        const float own_health = watching ? G<float>(controller + kHealthLeft) : 0, own_armour = watching ? G<float>(controller + kArmourLeft) : 0;
        if (watching) G<float>(controller + kHealthLeft) = health, G<float>(controller + kArmourLeft) = armour;
        __imp__sub_000B2870(ctx, base);
        ModernBar(controller, slot);
        if (watching) G<float>(controller + kHealthLeft) = own_health, G<float>(controller + kArmourLeft) = own_armour;
        return;
    }
    uint8_t flash = G<uint8_t>(controller + kDamageFlash);
    G<uint8_t>(controller + kDamageFlash) = 0;
    __imp__sub_000B2870(ctx, base);
    G<uint8_t>(controller + kDamageFlash) = flash;
    ModernBar(controller, slot);
}

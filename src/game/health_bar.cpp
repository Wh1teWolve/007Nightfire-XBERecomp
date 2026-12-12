// A player's HUD has 22 panel slots, filled from one table in single player and another in multiplayer. The single
// player's leaves slot 14 empty, so the multiplayer's health panel goes there. It keeps the player's health and armour
// by itself; its place, which its own init works out in multiplayer alone (0xB2750), is given here, and its art, which
// single player levels do not load, is drawn (sharp_hud.cpp). The wheel's panel stays, as it also shows the actions'
// icons, what was picked up and the red flashes of damage.
#include "game/health_bar.h"

#include <algorithm>
#include <cmath>

#include "common/options.h"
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
constexpr uint32_t kItemColour = 0x10;  // red, green, blue, alpha from the top; full at half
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
constexpr uint32_t kGold = 0x735638FF;

constexpr uint32_t kPlayerHud = 0x770;   // controller: its HUD
constexpr uint32_t kArmourLeft = 0x840;  // a float
constexpr float kFullArmour = 50;
constexpr uint32_t kDamageFlash = 0x8F8;  // controller: a byte, what is left of it

bool Single() { return R32(kMultiplayer) == 0; }
uint32_t SlotAt(uint32_t hud, uint32_t index) { return hud + kSlots + index * kSlotSize; }
uint32_t Item(uint32_t slot, uint32_t index) {
    uint32_t items = R32(slot + kSlotItems);
    return items ? R32(items + index * 4) : 0;
}
bool HasBar(uint32_t hud) { return Single() && R32(SlotAt(hud, kBarSlot)) == kBarPanel; }

}  // namespace

void game::OfferHealthBar() { kernel::W32(kSinglePanels + kBarSlot * 4, kBarPanel); }

void game::PlaceHealthBar(uint32_t hud) {
    if (!HasBar(hud)) return;
    uint32_t slot = SlotAt(hud, kBarSlot);
    uint32_t frame = Item(slot, kFrame), health = Item(slot, kHealth), armour = Item(slot, kArmour);
    uint32_t flash = Item(slot, kFlash);
    if (!frame || !health || !armour || !flash) return;
    auto place = [flash](uint32_t item, Sharp what, int x, int y, int w, int h) {
        // any texture that is there, for the 2D layer to draw the item at all
        kernel::W32(item + kItemTexture, R32(flash + kItemTexture));
        kernel::W32(item + kItemTextureSize, R32(flash + kItemTextureSize));
        G<int16_t>(item + kItemX) = int16_t(x);
        G<int16_t>(item + kItemY) = int16_t(y);
        G<int16_t>(item + kItemW) = int16_t(w);
        G<int16_t>(item + kItemH) = int16_t(h);
        G<int16_t>(item + kItemUw) = int16_t(w);
        G<int16_t>(item + kItemVh) = int16_t(h);
        MarkSharp(item, what);
    };
    constexpr int kTop = kBottom - kBarHeight;
    place(frame, Sharp::BarFrame, kLeft, kTop, kBarWidth, kBarHeight);
    place(health, Sharp::BarHealth, kLeft, kTop, kBarWidth, kBarHeight);
    place(armour, Sharp::BarArmour, kLeft + 8, kTop + 4, kArmourWidth, kArmourHeight);
    kernel::W32(armour + kItemColour, kGold);
}

// a frame of a player's panels, cdecl (controller, whether to): the setting may have changed since the last
X86_EXTERN_FUNC(__imp__sub_000B6190);
X86_FUNC(sub_000B6190) {
    uint32_t controller = R32(ctx.esp + 4);
    uint32_t hud = controller ? R32(controller + kPlayerHud) : 0;
    if (hud && HasBar(hud)) {
        bool shown = game::Opt().health_bar && G<uint8_t>(SlotAt(hud, kWheelSlot) + kSlotShown);
        G<uint8_t>(SlotAt(hud, kBarSlot) + kSlotShown) = shown;
    }
    __imp__sub_000B6190(ctx, base);
}

// a frame of the wheel's panel, cdecl (controller, slot)
X86_EXTERN_FUNC(__imp__sub_000B2B50);
X86_FUNC(sub_000B2B50) {
    uint32_t slot = R32(ctx.esp + 8);
    __imp__sub_000B2B50(ctx, base);
    if (!game::Opt().health_bar || !Single() || R32(slot) != kWheelPanel) return;
    for (uint32_t i = 0; i < kWheelPieces; i++) {
        if (uint32_t item = Item(slot, i)) G<uint8_t>(item + kItemLayer) = kHidden;
    }
}

// and of the bar's: in single player the wheel's panel has the flashes of damage, and lets them fade
X86_EXTERN_FUNC(__imp__sub_000B2870);
X86_FUNC(sub_000B2870) {
    uint32_t controller = R32(ctx.esp + 4);
    uint32_t slot = R32(ctx.esp + 8);
    if (!Single()) return __imp__sub_000B2870(ctx, base);
    uint8_t flash = G<uint8_t>(controller + kDamageFlash);
    G<uint8_t>(controller + kDamageFlash) = 0;
    __imp__sub_000B2870(ctx, base);
    G<uint8_t>(controller + kDamageFlash) = flash;
    // the game's own width is more than the whole rod's from 44 on
    uint32_t armour = Item(slot, kArmour);
    float left = std::clamp(G<float>(controller + kArmourLeft) / kFullArmour, 0.0f, 1.0f);
    if (armour) G<int16_t>(armour + kItemW) = int16_t(std::lround(left * float(game::kArmourWidth)));
}

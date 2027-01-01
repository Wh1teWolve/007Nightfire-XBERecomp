// The weapon wheel's game side (the wheel itself is src/common/weapon_wheel.cpp). Each frame of the keyboard
// player's look (0xB7610) the wheel's key opens it in place of the mouse look, and letting go switches to what it
// pointed at the way the game's own next weapon and next gadget do (0xBA280, (player, gadget, step)): the wanted
// record goes in the weapon's +0x53 and the game takes it out.
//
// The weapon records (0x18CFA0, 0x10C apart) run 1 to 0x47 for the weapons and 0x4A to 0x5E for the gadgets. A record
// whose +0x04 is 1 is one to step to; its +0x02 is the weapon it is a mode of. The player's controller keeps, 12
// bytes a record from +0x15C: the rounds in the clip (u16), whether he has it (byte, +2) and the mode in use (byte,
// +4, added to the record). Its ammo by kind is at +0x114 (u16 each, the kind the record's +0x90).
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "common/menu.h"
#include "common/mouse_keyboard.h"
#include "common/weapon_wheel.h"
#include "common/bomb_icons.h"
#include "common/translations.h"
#include "game/bomb_mode.h"
#include "game/exploding_arrows.h"
#include "game/knife.h"
#include "game/pc_guns.h"
#include "game/pc_maps.h"
#include "game/phone_gadget.h"
#include "game/reload_cancel.h"
#include "game/round_modes.h"
#include "game/weapon_wheel.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kRecords = 0x18CFA0;
constexpr uint32_t kRecordSize = 0x10C;
constexpr uint32_t kRecordBase = 0x02;   // byte: the record it is a mode of
constexpr uint32_t kRecordSteps = 0x04;  // byte: 1 when switching steps to it
constexpr uint32_t kRecordMode = 0x30;   // text id: "Semi", "Silenced"
constexpr uint32_t kRecordName = 0x38;   // text id, single player's
constexpr uint32_t kRecordAmmoKind = 0x90;
constexpr uint32_t kRecordAmmoMost = 0x92;  // u16
constexpr int kFirstWeapon = 1;
constexpr int kLastWeapon = 0x47;
constexpr int kFirstGadget = game::kPhoneRecord;  // then the game's own
constexpr int kLastGadget = 0x5E;
constexpr int kNoModes = 0x54;  // its mode byte is not added
constexpr int kScopedSg5 = 0x19;  // the SG5 with a sight, named as the one without
constexpr uint32_t kSilenced = 0x500000F;  // text id, the mode with the silencer on
// the ammo kinds the ammo panel shows as a percentage (0xB2203)
constexpr uint8_t kPercentKinds[] = {0x14, 0x1A, 0x1F};

constexpr uint32_t kPlayerState = 0xD2;  // u16
constexpr uint32_t kPlayerWeapon = 0xB8;
constexpr uint32_t kWeaponFlags = 0x50;  // bit 0 manual aim
constexpr uint32_t kWeaponInHand = 0x52;  // signed byte: the record
constexpr uint32_t kWeaponWanted = 0x53;
constexpr uint32_t kWeaponBefore = 0x54;
constexpr uint32_t kControllerAmmo = 0x114;
constexpr uint32_t kControllerSlots = 0x15C;
constexpr uint32_t kSlotSize = 12;
constexpr uint32_t kSlotHas = 2;
constexpr uint32_t kSlotMode = 4;
constexpr uint32_t kControllerLastWeapon = 0x8C0;  // u16, the gadget button's way back
constexpr uint32_t kControllerLastGadget = 0x8C2;
constexpr uint32_t kControllerAction = 0x778;  // an object whose +0xD0 is what the player is busy with
constexpr uint32_t kActionState = 0xD0;

constexpr uint32_t kText = 0x6D460;    // cdecl (id, 0): the text, or 0
constexpr uint32_t kUsable = 0xB9EB0;  // cdecl (controller, record): it has the ammo to be taken out

constexpr int kUnarmed = 1;

constexpr uint32_t kMultiplayer = 0x260018;  // nonzero in a multiplayer game
constexpr uint32_t kAgentsGrapple = 0x260068;  // its setup's grapple, the one gadget agents start with (0x9D635)

// views: one per player, their rectangle on the 640 by 480 frame
constexpr uint32_t kViews = 0x1F661C, kViewLeft = 0xDC, kViewRight = 0xE0, kViewTop = 0xE4, kViewBottom = 0xE8;
constexpr uint32_t kPlayerView = 0x8DE;  // signed byte of the controller: which is its
constexpr float kFrameWidth = 640, kFrameHeight = 480;

wheel::View ViewOf(uint32_t controller) {
    wheel::View v;
    int index = G<int8_t>(controller + kPlayerView);
    uint32_t view = R32(kMultiplayer) && index >= 0 && index < 4 ? R32(kViews + uint32_t(index) * 4) : 0;
    if (!view) return v;
    wheel::View own{G<float>(view + kViewLeft) / kFrameWidth, G<float>(view + kViewTop) / kFrameHeight,
                    G<float>(view + kViewRight) / kFrameWidth, G<float>(view + kViewBottom) / kFrameHeight};
    return own.right > own.left && own.bottom > own.top ? own : v;
}

uint32_t Record(int r) { return kRecords + uint32_t(r) * kRecordSize; }
uint32_t Slot(uint32_t controller, int r) { return controller + kControllerSlots + uint32_t(r) * kSlotSize; }

// the rules for a switch (0xBA280, and reload_cancel.cpp for a reload): not in the player's states 2, 10, 12, 13
// and 16, not while busy with most things, not with the weapons 0x47, 0x5D and 0x5E in hand, nor in manual aim
bool CanSwitch(uint32_t player, uint32_t controller) {
    uint16_t state = G<uint16_t>(player + kPlayerState);
    if (state == 2 || state == 10 || state == 12 || state == 13 || state == 16) return false;
    if (uint32_t action = R32(controller + kControllerAction)) {
        int16_t busy = G<int16_t>(action + kActionState);
        bool open = busy == 2 || busy == 4 || busy == 10 || busy == 12 || game::Reloading(busy);
        if (busy >= 1 && busy <= 16 && !open) return false;
    }
    uint32_t weapon = R32(player + kPlayerWeapon);
    if (!weapon) return false;
    int8_t in_hand = G<int8_t>(weapon + kWeaponInHand);
    if (in_hand == 0x47 || in_hand == 0x5D || in_hand == 0x5E) return false;
    return !(G<uint8_t>(weapon + kWeaponFlags) & 1);
}

// the game's text, its own 8 bit characters as UTF-8
std::string Text(X86Context& ctx, uint32_t id) {
    if (id == 0xFFFFFFFFu) return {};
    uint32_t at = kernel::CallGuest(ctx, kText, {id, 0});
    std::string out;
    for (uint32_t i = 0; at && i < 64; i++) {
        uint8_t c = G<uint8_t>(at + i);
        if (!c) break;
        if (c < 0x80) {
            out += char(c);
        } else {
            out += char(0xC0 | (c >> 6));
            out += char(0x80 | (c & 0x3F));
        }
    }
    return out;
}

// a multiplayer game without the grapple has no gadgets, unless the player has one all the same
bool ShowGadgets(const std::vector<wheel::Item>& items) {
    if (!R32(kMultiplayer) || R32(kAgentsGrapple)) return true;
    return std::any_of(items.begin(), items.end(), [](const wheel::Item& item) { return item.gadget; });
}

bool Usable(X86Context& ctx, uint32_t controller, int r) {
    return (kernel::CallGuest(ctx, kUsable, {controller, uint32_t(r)}) & 0xFF) != 0;
}

std::string Ammo(uint32_t controller, int base, int r) {
    if (r == int(game::kPhoneRecord)) return {};
    uint8_t kind = G<uint8_t>(Record(r) + kRecordAmmoKind);
    uint16_t clip = G<uint16_t>(Slot(controller, base));
    uint16_t spare = G<uint16_t>(controller + kControllerAmmo + kind * 2u);
    for (uint8_t percent : kPercentKinds) {
        if (kind != percent) continue;
        uint16_t most = G<uint16_t>(Record(r) + kRecordAmmoMost);
        return most ? std::to_string(clip * 100 / most) + "%" : std::string();
    }
    if (r >= kFirstGadget) return {};  // there is one of each, not worth a number
    if (!clip && !spare) return {};
    return std::to_string(clip) + " / " + std::to_string(spare);
}

void Add(X86Context& ctx, uint32_t controller, int in_hand, int first, int last, std::vector<wheel::Item>& items) {
    const int away = int(game::PutAwayBow(controller));  // the bow is one, whatever its arrows
    for (int base = first; base <= last; base++) {
        if (away && base == away) continue;
        if (G<uint8_t>(Record(base) + kRecordSteps) != 1) continue;
        if (G<uint8_t>(Record(base) + kRecordBase) != base) continue;  // a mode, which its weapon stands for
        if (!G<uint8_t>(Slot(controller, base) + kSlotHas)) continue;
        int8_t mode = G<int8_t>(Slot(controller, base) + kSlotMode);
        int r = base == kNoModes ? base : base + mode;
        bool usable = Usable(ctx, controller, r);
        if (!usable && r != base && Usable(ctx, controller, base)) {
            r = base;  // as the game does, back to the weapon's first mode
            usable = true;
        }
        wheel::Item item;
        item.record = r;
        item.gadget = first == kFirstGadget;
        item.phone = base == int(game::kPhoneRecord);
        item.usable = usable;
        item.current = in_hand == r || (in_hand > 0 && G<uint8_t>(Record(in_hand) + kRecordBase) == base);
        item.name = Text(ctx, R32(Record(r) + kRecordName));
        if (item.name.empty()) item.name = Text(ctx, R32(Record(base) + kRecordName));
        item.silenced = R32(Record(r) + kRecordMode) == kSilenced;
        item.pc_gun = game::GunPictureAt(uint32_t(base));
        item.knife = base == int(game::kKnifeRecord) && game::KnifeInPlay();
        item.pair = base == wheel::kPairOfGlocks;
        item.scoped = base == kScopedSg5 && item.pc_gun < 0;
        if (item.pair && item.pc_gun < 0) item.name = game::GameText("Dual Glock 17");  // the game names it as the one
        if (item.silenced) item.name += " Silenced";
        if (item.scoped) item.name += " Scoped";
        item.ammo = Ammo(controller, base, r);
        if (base == kUnarmed) {
            item.name = "Melee";  // the first record, which has no name
            item.ammo.clear();
        }
        if (item.knife) item.ammo.clear();
        if (item.name.empty()) item.name = "?";
        items.push_back(std::move(item));
    }
}

void Switch(uint32_t player, uint32_t controller, int r) {
    uint32_t weapon = R32(player + kPlayerWeapon);
    if (!weapon) return;
    int8_t in_hand = G<int8_t>(weapon + kWeaponInHand);
    if (in_hand >= kFirstWeapon && in_hand <= kLastWeapon) G<uint16_t>(controller + kControllerLastWeapon) = uint16_t(in_hand);
    if (in_hand >= kFirstGadget && in_hand <= kLastGadget) G<uint16_t>(controller + kControllerLastGadget) = uint16_t(in_hand);
    int base = G<uint8_t>(Record(r) + kRecordBase);
    if (r == base && base != kNoModes) G<int8_t>(Slot(controller, base) + kSlotMode) = 0;
    G<int8_t>(weapon + kWeaponBefore) = in_hand;
    G<int8_t>(weapon + kWeaponWanted) = int8_t(r);
}

}  // namespace

bool game::WeaponWheel(X86Context& ctx, uint32_t player, uint32_t controller) {
    constexpr int kBombItem = 0x7F00;  // no record: Bomb Defusal's bomb, for who carries it
    const uint32_t number = uint32_t(G<int8_t>(controller + kPlayerView));
    const bool bomb = BombDefusal() && BombCarriedBy(number);
    bool held = input::Held("weapon_wheel") && !app::MenuOpen() && !(BombDefusal() && BombChoosing()) && CanSwitch(player, controller);
    std::vector<wheel::Item> items;
    float dx = 0.0f;
    float dy = 0.0f;
    if (held) {
        uint32_t weapon = R32(player + kPlayerWeapon);
        int in_hand = G<int8_t>(weapon + kWeaponInHand);
        Add(ctx, controller, in_hand, kFirstWeapon, kLastWeapon, items);
        // the knife takes the melee slot, the first, at the top
        std::stable_partition(items.begin(), items.end(), [](const wheel::Item& i) { return i.knife; });
        if (bomb) {
            wheel::Item item;
            item.record = kBombItem;
            item.bomb = bomb_icons::kBomb;
            item.name = GameText("Bomb");
            item.usable = true;
            item.current = BombInHand(number);
            if (item.current)
                for (wheel::Item& other : items) other.current = false;
            items.push_back(std::move(item));
        }
        Add(ctx, controller, in_hand, kFirstGadget, kLastGadget, items);
        input::TakeMouse(dx, dy);
    }
    bool gadgets = ShowGadgets(items);
    wheel::Update(held, std::move(items), gadgets, dx, dy, ViewOf(controller));
    int pick = wheel::TakePick();
    if (pick == kBombItem) {
        if (bomb) TakeBombInHand(number, true);
    } else if (pick >= 0 && CanSwitch(player, controller)) {
        if (BombDefusal()) TakeBombInHand(number, false);
        Switch(player, controller, pick);
    }
    return held;
}

void game::GadgetKeys(X86Context& ctx, uint32_t player) {
    constexpr uint32_t kPlayerController = 0xBC, kZone = 0x8EF;
    constexpr uint8_t kGrappleZone = 2;  // the grapple's card shows (0xB2B50)
    constexpr int kGrapple = 0x50;
    constexpr uint32_t kReadAction = 0x6C9A0, kAction = 14, kIsHeld = 1;  // cdecl (player, action, state bits)
    constexpr auto kHold = std::chrono::seconds(1);
    using Clock = std::chrono::steady_clock;
    struct Hold {
        std::optional<Clock::time_point> since;  // the action button is held and the card shows
        bool taken = false;
    };
    static std::array<Hold, 4> holds;
    static bool key_was_down = false;
    static int before_phone = 0;

    const uint32_t controller = player ? R32(player + kPlayerController) : 0, weapon = player ? R32(player + kPlayerWeapon) : 0;
    if (!controller || !weapon || uint32_t(G<int8_t>(controller + kPlayerView)) >= holds.size()) return;
    const bool match = R32(kMultiplayer);
    auto& [since, taken] = holds[uint32_t(G<int8_t>(controller + kPlayerView))];
    const X86Context keep = ctx;
    const int in_hand = G<int8_t>(weapon + kWeaponInHand), wanted = G<int8_t>(weapon + kWeaponWanted);
    auto base_of = [](int r) { return r > 0 && r <= kLastGadget ? int(G<uint8_t>(Record(r) + kRecordBase)) : 0; };
    auto has = [&](int r) { return G<uint8_t>(Slot(controller, r) + kSlotHas) && Usable(ctx, controller, r); };

    const bool menu = app::MenuOpen() || WeaponWheelOpen();
    const uint32_t number = uint32_t(G<int8_t>(controller + kPlayerView));
    const bool held = !menu && (kernel::CallGuest(ctx, kReadAction, {number, kAction, kIsHeld}) & 0xFFFF);
    if (!held) taken = false;
    // matches have no such places: there it goes by a point ahead, within reach. In Bomb Defusal the button is the bomb's
    const bool here = match ? GrapplePointAhead(number) && !BombDefusal() : G<uint8_t>(controller + kZone) == kGrappleZone;
    if (!held || taken || !here || base_of(wanted) == kGrapple) {
        since.reset();
    } else if (!since) {
        since = Clock::now();
    } else if (Clock::now() - *since >= kHold && CanSwitch(player, controller)) {
        since.reset();
        taken = true;  // not again until it is let go
        for (const int grapple : {kGrapple, kGrapple + 1})  // the longer one alone, for who has earned it
            if (has(grapple)) {
                Switch(player, controller, grapple);
                break;
            }
    }

    const bool key = !match && !menu && input::Held("scoreboard");
    if (key && !std::exchange(key_was_down, key) && in_hand == wanted && CanSwitch(player, controller)) {
        constexpr int kPhone = int(kPhoneRecord);
        if (in_hand != kPhone) {
            if (has(kPhone)) before_phone = in_hand, Switch(player, controller, kPhone);
        } else {
            const int last = before_phone > 0 && has(base_of(before_phone)) ? before_phone : int(G<uint16_t>(controller + kControllerLastWeapon));
            if (last >= kFirstWeapon && last <= kLastGadget && last != kPhone) Switch(player, controller, last);
        }
    }
    key_was_down = key;
    ctx = keep;
}

bool game::WeaponWheelOpen() { return wheel::IsOpen(); }

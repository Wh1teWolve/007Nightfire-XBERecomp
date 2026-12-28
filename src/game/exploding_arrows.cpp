#include "game/exploding_arrows.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "common/guest_call.h"
#include "common/pc_wording.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "game/fpsfixes/step.h"
#include "game/gun_look.h"
#include "game/level_start.h"
#include "kernel/memory.h"

namespace {

using game::Bits;
using game::kBow;
using game::kExpArrows;
using game::kExpBow;
using kernel::G;
using kernel::R32;
using kernel::W32;

// ---- what an exploding arrow does
constexpr float kFuse = 75;          // 60ths of a second, from the hit
constexpr float kHitDamage = 10;    // of the arrow itself; a match takes four times that in the body
constexpr float kBlastDamage = 70;   // in the middle: a grenade launcher's has 75
constexpr float kBlastRadius = 6;    // metres, as the grenade launcher's
constexpr float kOutside = 0.65f;    // metres of it that stay outside what it sticks in: its point and half its case go in
constexpr uint16_t kMostSpare = 12;  // that one can carry beside the three in the bow; one starts with kExpBowSpare

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kOneAtATime = 0x260054;  // the mod: a weapon found takes the last one's place
constexpr uint32_t kText = 0x1000B10;  // past the game's texts and our others: the name, then the mode

// weapon records
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C;
constexpr uint32_t kBase = 0x02, kSteps = 0x04, kBlast = 0x08, kDamage = 0x0C, kMode = 0x30, kRoundMesh = 0x5C;
constexpr uint32_t kAmmo = 0x90, kClip = 0x92, kReload = 0xA4;
constexpr uint32_t kAmmoKinds = 0x18CE00, kAmmoSize = 12, kMostAmmo = 0x0A;

// players
constexpr uint32_t kHand = 0xB8, kController = 0xBC, kInHand = 0x52, kWanted = 0x53, kBefore = 0x54, kHandFlags = 0x50;
constexpr uint32_t kModel = 0x778, kState = 0xD0, kPlayerIndex = 0x8DE;
constexpr uint32_t kSlots = 0x15C, kSlotSize = 12, kSlotHas = 2, kSpare = 0x114;
constexpr int16_t kIdle = 0, kDrawing = 3, kDrawn = 4, kLoading = 6, kNextArrow = 9;

// rounds
constexpr uint32_t kRoom = 0x20, kPlace = 0x24, kRows = 0x70, kAhead = 0x90, kContacts = 0xAC, kData = 0xBC, kNumber = 0xC8, kDrawing_ = 0xCC;
constexpr uint32_t kEnding = 0xDA, kType = 0xDB;
constexpr uint32_t kWay = 0x00, kShooter = 0x24, kOf = 0x38;
constexpr uint16_t kEnded = 2, kStuck = 3;
constexpr uint8_t kRound = 5, kComputer = 2, kPlayer = 3;

uint32_t Record(uint32_t weapon) { return kRecords + weapon * kRecordSize; }

std::vector<uint8_t> g_own;  // the record as it was before
std::array<uint8_t, kAmmoSize> g_own_ammo{};
// what the game knows of a weapon by its number alone, a byte for each: with this one as with the crossbow
struct Table {
    uint32_t at, first;
    uint32_t Of(uint32_t weapon) const { return at + weapon - first; }
} constexpr kTables[] = {
    {0x429B0, 0}, {0x1EB18, 1},  // how computer players fight with it (pc_gun_places.cpp)
    {0x1EE0C, 1},                // how others hold it
    {0xB98F4, 1},                // whether it is drawn in their hands
    {0x36980, 1},                // what one it hits does: this number is of a dart that does not hurt
};
std::array<uint8_t, std::size(kTables)> g_own_tables{};
bool g_in_play = false;
std::array<uint8_t, 4> g_ready{};    // the arrows each player had in last, by the record
struct Change {
    bool wanted = false;  // asked for by an empty bow
    bool under_way = false;
    int had = 0;          // the arrows in it before
};
std::array<Change, 4> g_changes{};

std::array<uint8_t, 4> g_shown{};    // the arrows on each player's bow as it is drawn: a change shows the ones before till it has the new

struct Stuck {
    uint32_t round = 0, number = 0;
    float left = 0;
    uint32_t level = 0;
    uint32_t on = 0, on_number = 0;  // what it sticks in, 0 for the level
    float at[3] = {}, rows[3][3] = {};  // from there, along its axes
    float was[3] = {};                  // where that was
    bool dead = false;                  // who it is: come back, one leaves it behind
};
std::array<Stuck, 64> g_stuck{};  // three each of sixteen, and to spare
save::Keep g_keep{g_own, g_own_ammo, g_own_tables, g_in_play, g_ready, g_changes, g_stuck};

int IndexOf(uint32_t controller) {
    const int index = controller ? G<int8_t>(controller + kPlayerIndex) : -1;
    return index >= 0 && index < 4 ? index : -1;
}
uint32_t Slot(uint32_t controller, uint32_t weapon) { return controller + kSlots + weapon * kSlotSize; }
bool Has(uint32_t controller, uint32_t weapon) { return G<uint8_t>(Slot(controller, weapon) + kSlotHas) != 0; }
uint32_t Loaded(uint32_t controller, uint32_t weapon) { return G<uint16_t>(Slot(controller, weapon)); }
uint32_t Arrows(uint32_t controller, uint32_t weapon) {
    return Loaded(controller, weapon) + G<uint16_t>(controller + kSpare + G<uint8_t>(Record(weapon) + kAmmo) * 2u);
}
bool IsBow(int weapon) { return weapon == int(kBow) || (weapon == int(kExpBow) && game::ExpBowInPlay()); }
uint32_t OtherBow(uint32_t weapon) { return weapon == kBow ? kExpBow : kBow; }
bool HasBoth(uint32_t controller) { return game::ExpBowInPlay() && Has(controller, kBow) && Has(controller, kExpBow); }

struct Holding {
    uint32_t hand = 0, controller = 0, model = 0;
    int weapon = 0, index = -1;
};
Holding HoldingOf(uint32_t player) {
    Holding h;
    h.hand = player ? R32(player + kHand) : 0, h.controller = player ? R32(player + kController) : 0;
    if (!h.hand || !h.controller) return {};
    h.model = R32(h.controller + kModel), h.weapon = G<int8_t>(h.hand + kInHand), h.index = IndexOf(h.controller);
    return h.model && h.index >= 0 ? h : Holding{};
}

// the other arrows go in: the bow in hand becomes the other one, in its reload
void ChangeArrows(X86Context& ctx, const Holding& h) {
    constexpr uint32_t kPlay = 0x17270;  // (model, animation, speed)
    constexpr float kSpeed = 1.35f;      // the game's for a reload
    const uint32_t other = OtherBow(uint32_t(h.weapon));
    g_changes[size_t(h.index)] = {false, true, int(Loaded(h.controller, uint32_t(h.weapon)))};
    G<int8_t>(h.hand + kBefore) = int8_t(h.weapon);
    G<int8_t>(h.hand + kInHand) = G<int8_t>(h.hand + kWanted) = int8_t(other);
    G<int16_t>(h.model + kState) = kLoading;
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kPlay, {h.model, R32(Record(other) + kReload), Bits(kSpeed)});
    ctx = before;
}

// ---- the arrow

bool IsExpArrow(uint32_t round) {
    const uint32_t data = game::ExpBowInPlay() && round ? R32(round + kData) : 0;
    return data && R32(data + kOf) == Record(kExpBow);
}

float Dot(const float (&a)[3], uint32_t row) { return a[0] * G<float>(row) + a[1] * G<float>(row + 4) + a[2] * G<float>(row + 8); }

// what it met: the first contact it does not fly on through
uint32_t Met(uint32_t round) {
    constexpr uint32_t kNext = 0x04, kHow = 0x45, kThing = 0x4C, kPassed = 0x60;
    const uint32_t shooter = R32(R32(round + kData) + kShooter);
    uint32_t last = 0;
    for (uint32_t c = R32(round + kContacts), n = 0; c && n < 32; c = R32(c + kNext), n++) {
        last = c;
        const uint32_t thing = R32(c + kThing);
        if (G<uint8_t>(c + kHow) & 2 || (thing && (thing == shooter || R32(thing + kDrawing_) & kPassed))) continue;
        return c;
    }
    return last;
}

// It stands with its point in there, in a person or a thing (0 for the level), and goes with it from now on.
void Hold(Stuck& s, const float (&point)[3], uint32_t thing) {
    const uint32_t round = s.round;
    // its place is its tail's
    for (uint32_t i = 0; i < 3; i++) G<float>(round + kPlace + i * 4) = point[i] - G<float>(round + kAhead + i * 4) * kOutside;
    s.on = thing;
    if (!thing) return;
    s.on_number = R32(thing + kNumber);
    for (uint32_t i = 0; i < 3; i++) s.was[i] = G<float>(thing + kPlace + i * 4);
    float from[3];
    for (uint32_t i = 0; i < 3; i++) from[i] = G<float>(round + kPlace + i * 4) - G<float>(thing + kPlace + i * 4);
    for (uint32_t axis = 0; axis < 3; axis++) {
        const uint32_t row = thing + kRows + axis * 0x10;
        s.at[axis] = Dot(from, row);
        for (uint32_t r = 0; r < 3; r++) {
            float own[3];
            for (uint32_t i = 0; i < 3; i++) own[i] = G<float>(round + kRows + r * 0x10 + i * 4);
            s.rows[r][axis] = Dot(own, row);
        }
    }
}

// it has met something: its fuse starts
Stuck& Stick(uint32_t round) {
    constexpr uint32_t kStuckOn = 0x34, kGone = 0x10;
    Stuck* s = nullptr;
    for (Stuck& one : g_stuck)
        if (!one.round || one.round == round || one.level != game::LevelStarts()) s = &one;
    if (!s) s = &*std::ranges::min_element(g_stuck, {}, &Stuck::left);
    *s = {round, R32(round + kNumber), kFuse, game::LevelStarts()};
    G<uint16_t>(round + kState) = kStuck;
    W32(round + kDrawing_, R32(round + kDrawing_) & ~kGone);
    W32(R32(round + kData) + kStuckOn, 0);
    return *s;
}

void StickWhereItMet(uint32_t round) {
    constexpr uint32_t kContactPlace = 0x38, kThing = 0x4C;
    const uint32_t contact = Met(round);
    Stuck& s = Stick(round);
    if (!contact) return;
    float point[3];
    for (uint32_t i = 0; i < 3; i++) point[i] = G<float>(contact + kContactPlace + i * 4);
    Hold(s, point, R32(contact + kThing));
}

// a person with health left; a thing is taken for one
bool Lives(uint32_t thing) {
    constexpr uint32_t kPlayerHealth = 0x824, kBotHealth = 0x90;
    const uint8_t type = G<uint8_t>(thing + kType);
    const uint32_t data = type == kPlayer || type == kComputer ? R32(thing + kData) : 0;
    return !data || G<float>(data + (type == kPlayer ? kPlayerHealth : kBotHealth)) > 0;
}

void Follow(Stuck& s) {
    constexpr float kAStep = 2;  // metres; further at once is someone who comes back elsewhere
    if (!s.on) return;
    const bool lives = Lives(s.on);
    const bool back = std::exchange(s.dead, !lives) && lives;
    float moved = 0;
    for (uint32_t i = 0; i < 3; i++) moved += std::abs(G<float>(s.on + kPlace + i * 4) - std::exchange(s.was[i], G<float>(s.on + kPlace + i * 4)));
    if (back || moved > kAStep || R32(s.on + kNumber) != s.on_number || !G<uint8_t>(s.on + kType) || G<uint8_t>(s.on + kEnding) & 1) {
        s.on = 0;  // it is gone: the arrow stays where it was
        return;
    }
    auto turned = [&](const float (&v)[3], uint32_t i) {
        float sum = 0;
        for (uint32_t axis = 0; axis < 3; axis++) sum += v[axis] * G<float>(s.on + kRows + axis * 0x10 + i * 4);
        return sum;
    };
    for (uint32_t i = 0; i < 3; i++) {
        G<float>(s.round + kPlace + i * 4) = G<float>(s.on + kPlace + i * 4) + turned(s.at, i);
        for (uint32_t r = 0; r < 3; r++) G<float>(s.round + kRows + r * 0x10 + i * 4) = turned(s.rows[r], i);
    }
    if (const uint32_t room = R32(s.on + kRoom)) W32(s.round + kRoom, room);
}

void Burst(X86Context& ctx, uint32_t round) {
    // cdecl (what, place, facing, scale, radius, kind, damage, red, green, blue, by, surface), as a grenade that is shot
    constexpr uint32_t kBurst = 0x690A0, kUp = 0x29D71C, kKind = 0x6000052;
    constexpr float kHead = kOutside - 0.05f;  // just outside
    static const uint32_t head = mem::AllocSystem(16);
    for (uint32_t i = 0; i < 3; i++) G<float>(head + i * 4) = G<float>(round + kPlace + i * 4) + G<float>(round + kAhead + i * 4) * kHead;
    G<uint8_t>(round + kEnding) |= 1;
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kBurst, {round, head, kUp, Bits(kBlastRadius), Bits(kBlastRadius), kKind, Bits(kBlastDamage), 0xFF, 0xFF, 0x64,
                                    R32(R32(round + kData) + kShooter), 0});
    ctx = before;
}

}  // namespace

bool game::ExpBowInPlay() { return g_in_play && R32(kMultiplayer); }
bool game::IsExpBow(uint32_t weapon) { return weapon == kExpBow && ExpBowInPlay(); }
uint32_t game::LikeBow(uint32_t weapon) { return IsExpBow(weapon) ? kBow : weapon; }

void game::TakeBackExpBow() {
    if (g_own.size() == kRecordSize) {
        std::memcpy(&G<uint8_t>(Record(kExpBow)), g_own.data(), kRecordSize);
        std::memcpy(&G<uint8_t>(kAmmoKinds + kExpArrows * kAmmoSize), g_own_ammo.data(), kAmmoSize);
        for (size_t t = 0; t < std::size(kTables); t++) G<uint8_t>(kTables[t].Of(kExpBow)) = g_own_tables[t];
    }
    g_own.clear();
    g_in_play = false;
    g_stuck = {};
    g_changes = {};
    g_ready = {};
    g_shown = {};
}

void game::LendExpBow(std::span<const uint32_t> weapons) {
    if (g_in_play || !R32(kMultiplayer) || std::ranges::find(weapons, kExpBow) == weapons.end()) return;
    constexpr uint8_t kBolts = 0x0F;
    const uint32_t r = Record(kExpBow), kind = kAmmoKinds + kExpArrows * kAmmoSize;
    const uint8_t* at = &G<uint8_t>(r);
    g_own.assign(at, at + kRecordSize);
    std::memcpy(g_own_ammo.data(), &G<uint8_t>(kind), kAmmoSize);
    std::memcpy(&G<uint8_t>(r), &G<uint8_t>(Record(kBow)), kRecordSize);
    std::memcpy(&G<uint8_t>(kind), &G<uint8_t>(kAmmoKinds + kBolts * kAmmoSize), kAmmoSize);
    for (size_t t = 0; t < std::size(kTables); t++) {
        uint8_t& how = G<uint8_t>(kTables[t].Of(kExpBow));
        g_own_tables[t] = how, how = G<uint8_t>(kTables[t].Of(kBow));
    }
    G<uint16_t>(kind + kMostAmmo) = kMostSpare;
    G<uint16_t>(r) = G<uint16_t>(r + kBase) = uint16_t(kExpBow);
    G<uint8_t>(r + kAmmo) = kExpArrows;
    G<float>(r + kBlast) = kBlastRadius;
    G<float>(r + kDamage) = kHitDamage;
    W32(r + kMode, kText + 1);
    g_in_play = true;
    LOGR("exploding arrows: in play as weapon %X", kExpBow);
}

uint32_t game::ExpBowName() { return kText; }

uint32_t game::ExpBowText(uint32_t id) {
    constexpr uint32_t kSize = 0x40;
    if (id != kText && id != kText + 1) return 0;
    static uint32_t texts = 0;
    if (!texts) {
        texts = mem::AllocSystem(kSize * 2);
        strcpy_s(&G<char>(texts), kSize, "Delta Repeater (EXP)");
        strcpy_s(&G<char>(texts + kSize), kSize, "Explosive");
    }
    return texts + (id - kText) * kSize;
}

uint32_t game::PutAwayBow(uint32_t controller) {
    if (!controller || !HasBoth(controller)) return 0;
    const int index = IndexOf(controller);
    uint32_t ready = index >= 0 && g_ready[size_t(index)] == kExpBow ? kExpBow : kBow;
    if (!Arrows(controller, ready) && Arrows(controller, OtherBow(ready))) ready = OtherBow(ready);
    return OtherBow(ready);
}

game::OneBow::OneBow(uint32_t controller) {
    if (const uint32_t away = PutAwayBow(controller)) G<uint8_t>(steps_ = Record(away) + kSteps) = 0;
}

game::OneBow::~OneBow() {
    if (steps_) G<uint8_t>(steps_) = 1;
}

// where a person or a computer player keeps what they carry
static uint32_t CarriedBy(uint32_t who, bool person) {
    constexpr uint32_t kBrain = 0x974, kBrainSlots = 0x138;
    const uint32_t own = who ? R32(who + kController) : 0;
    if (!own || person) return own ? own + kSlots : 0;
    const uint32_t brain = R32(own + kBrain);
    return brain ? brain + kBrainSlots : 0;
}

game::BowFound::BowFound(uint32_t pickup, uint32_t who) : who_(who) {
    constexpr uint32_t kWhat = 0x1A, kWeapon = 0x1C;  // shorts of the pickup's own; 0 is a weapon
    if (!ExpBowInPlay() || !R32(kOneAtATime) || !pickup || !who || G<uint16_t>(pickup + kWhat)) return;
    person_ = G<uint8_t>(who + kType) != kComputer;
    const uint32_t carried = CarriedBy(who, person_);
    if (!carried) return;
    auto has = [&](uint32_t weapon) { return G<uint8_t>(carried + weapon * kSlotSize + kSlotHas) != 0; };
    weapon_ = G<uint16_t>(pickup + kWeapon);
    if (IsBow(int(weapon_))) {
        if (has(OtherBow(weapon_))) rule_ = std::exchange(G<uint32_t>(kOneAtATime), 0);  // the same bow
    } else {
        both_ = has(kBow) && has(kExpBow);
        for (uint32_t w = 1; w < had_.size(); w++) had_[w] = has(w);
    }
}

game::BowFound::~BowFound() {
    constexpr uint32_t kWeaponSet = 0x26004C, kSets = 0x17E5D8, kSetSize = 10;  // the starting weapon first, which is never given up
    if (rule_) W32(kOneAtATime, rule_);
    if (!both_) return;
    const uint32_t carried = CarriedBy(who_, person_);
    const uint32_t start = G<uint16_t>(kSets + R32(kWeaponSet) * kSetSize);
    auto slot = [&](uint32_t weapon) { return carried + weapon * kSlotSize; };
    if (IsBow(int(start)) || (G<uint8_t>(slot(kBow) + kSlotHas) && G<uint8_t>(slot(kExpBow) + kSlotHas))) return;
    for (const uint32_t bow : {kBow, kExpBow}) G<uint16_t>(slot(bow)) = 0, G<uint8_t>(slot(bow) + kSlotHas) = 0;
    const uint32_t hand = R32(who_ + kHand);
    if (!person_ || !hand || !IsBow(G<int8_t>(hand + kInHand))) return;
    // what they got: an earned upgrade makes it a better one than what lay there
    const auto got = [&](uint32_t w) { return w < had_.size() && !had_[w] && G<uint8_t>(slot(w) + kSlotHas); };
    uint32_t weapon = weapon_;
    for (uint32_t w = 1; !got(weapon_) && w < had_.size(); w++)
        if (got(w)) {
            weapon = w;
            break;
        }
    G<uint8_t>(hand + kWanted) = uint8_t(weapon);
}

void game::BowKeys(X86Context& ctx, uint32_t player) {
    constexpr uint32_t kPressed = 0x6C9A0, kFireMode = 0x0C, kJustNow = 4;  // (player, action, how)
    if (!ExpBowInPlay()) return;
    const Holding h = HoldingOf(player);
    if (h.index < 0) return;
    // a kind found since does not take the place of the one on the bow, in hand or not
    if (Has(h.controller, kBow) != Has(h.controller, kExpBow)) g_ready[size_t(h.index)] = uint8_t(Has(h.controller, kBow) ? kBow : kExpBow);
    Change& change = g_changes[size_t(h.index)];
    const int16_t state = G<int16_t>(h.model + kState);
    if (state != kLoading) change.under_way = false;
    if (!IsBow(h.weapon)) {
        change = {};
        return;
    }
    g_ready[size_t(h.index)] = uint8_t(h.weapon);
    if (G<int8_t>(h.hand + kWanted) != h.weapon || G<uint8_t>(h.hand + kHandFlags) & 1 || !HasBoth(h.controller)) return;
    const X86Context before = ctx;
    const bool pressed = (kernel::CallGuest(ctx, kPressed, {uint32_t(h.index), kFireMode, kJustNow}) & 0xFFFF) != 0;
    ctx = before;
    const bool may = state == kIdle || (change.wanted && (state == kDrawing || state == kDrawn));
    if (!may || !(pressed || change.wanted) || !Arrows(h.controller, OtherBow(uint32_t(h.weapon)))) return;
    ChangeArrows(ctx, h);
}

bool game::BowOutOfArrows(uint32_t player) {
    if (!ExpBowInPlay()) return false;
    const Holding h = HoldingOf(player);
    if (h.index < 0 || !IsBow(h.weapon) || !HasBoth(h.controller) || Arrows(h.controller, uint32_t(h.weapon)) ||
        !Arrows(h.controller, OtherBow(uint32_t(h.weapon))))
        return false;
    return g_changes[size_t(h.index)].wanted = true;
}

// The arrows on the bow, as the game shows them for the crossbow's own number: the one to be shot and the next two, and in
// a reload the new ones from the moment they are in.
void game::ShowArrows(X86Context& ctx, uint32_t player) {
    constexpr uint32_t kShowPart = 0x135D0, kAnimation = 0x122E0, kDone = 0x8C, kNewOnesAt = 0x161B50;
    constexpr uint32_t kFirst = 4, kForGood = 0xFF;
    if (!ExpBowInPlay()) return;
    const Holding h = HoldingOf(player);
    if (h.index < 0 || !IsBow(h.weapon)) return;
    const Change& change = g_changes[size_t(h.index)];
    uint8_t& kind = g_shown[size_t(h.index)];
    kind = uint8_t(h.weapon);
    if (h.weapon == int(kBow) && !change.under_way) return;  // the game's own
    const X86Context before = ctx;
    const int16_t state = G<int16_t>(h.model + kState);
    const uint32_t weapon = uint32_t(h.weapon);
    int shown = int(Loaded(h.controller, weapon)), of = h.weapon;
    if (shown > 0 && state == kNextArrow) shown++;
    if (state == kLoading) {
        const uint32_t animation = kernel::CallGuest(ctx, kAnimation, {h.model, 4, 0, 0, 1});
        if (animation && G<float>(animation + kDone) > G<float>(kNewOnesAt)) shown = int(std::min<uint32_t>(G<uint16_t>(Record(weapon) + kClip), Arrows(h.controller, weapon)));
        else if (change.under_way) shown = change.had, of = int(OtherBow(weapon));
    }
    kind = uint8_t(of);
    for (int i = 0; i < 3; i++) {
        const bool there = shown > i && (i || state != kNextArrow);
        kernel::CallGuest(ctx, kShowPart, {h.model, kFirst + uint32_t(i), there ? R32(Record(uint32_t(of)) + kRoundMesh) : 0, kForGood});
    }
    ctx = before;
}

bool game::DrawsExpArrows() {
    constexpr uint32_t kPlayers = 0x1F6654;
    const uint32_t object = DrawnObject();
    if (!ExpBowInPlay() || !object) return false;
    if (G<uint8_t>(object + kType) == kRound) return IsExpArrow(object);
    if (!DrawingOwnGun()) return LookedWeapon() == int(kExpBow);
    for (uint32_t i = 0; i < 4; i++) {
        const uint32_t player = R32(kPlayers + i * 4), controller = player ? R32(player + kController) : 0;
        if (!controller || !PartOf(R32(controller + kModel), object)) continue;
        const int index = IndexOf(controller);
        return index >= 0 && g_shown[size_t(index)] == kExpBow;
    }
    return false;
}

void game::ExpArrowHit(uint32_t victim, uint32_t shooter, const float (&place)[3]) {
    constexpr uint32_t kObjects = 0x1DF34C, kNext = 0x14;
    constexpr float kWide = 0.35f, kHigh = 0.8f;  // of a person, from the middle
    if (!victim || !shooter || !ExpBowInPlay()) return;
    uint32_t round = 0;
    for (uint32_t object = R32(kObjects); object; object = R32(object + kNext)) {
        if (G<uint8_t>(object + kType) != kRound || !IsExpArrow(object) || R32(R32(object + kData) + kShooter) != shooter || G<uint8_t>(object + kEnding) & 1) continue;
        if (!round || R32(object + kNumber) > R32(round + kNumber)) round = object;
    }
    if (!round) return;
    auto stuck = std::ranges::find_if(g_stuck, [&](const Stuck& s) { return s.round == round && s.number == R32(round + kNumber) && s.level == LevelStarts(); });
    if (stuck != g_stuck.end() && stuck->on == victim) return;
    Stuck& s = stuck != g_stuck.end() ? *stuck : Stick(round);
    // where they stand here, which is not quite where the shooter saw them
    float from[3];
    for (uint32_t i = 0; i < 3; i++) from[i] = place[i] - G<float>(victim + kPlace + i * 4);
    const float wide = std::hypot(from[0], from[2]), less = wide > kWide ? kWide / wide : 1;
    const float point[3] = {G<float>(victim + kPlace) + from[0] * less, G<float>(victim + kPlace + 4) + std::clamp(from[1], -kHigh, kHigh),
                            G<float>(victim + kPlace + 8) + from[2] * less};
    Hold(s, point, victim);
    if (const uint32_t room = R32(victim + kRoom)) W32(round + kRoom, room);
}

void game::ArrowStep(X86Context& ctx, uint32_t round) {
    if (!round || !ExpBowInPlay()) return;
    for (Stuck& s : g_stuck) {
        if (s.round != round) continue;
        if (s.number != R32(round + kNumber) || s.level != LevelStarts() || G<uint8_t>(round + kEnding) & 1 || !IsExpArrow(round)) {
            s = {};
            return;
        }
        Follow(s);
        s.left -= G<float>(kStepScale);
        if (s.left > 0) return;
        s = {};
        Burst(ctx, round);
        return;
    }
}

// A proximity grenade that sticks has its lamp up whatever it sticks to, and on a floor to a side: the game turns its
// back at the surface and its top up. Ours looks away from the surface, where the lamp is seen.
static void LookAway(uint32_t round) {
    constexpr uint32_t kItsMesh = 0x2000A6E, kRow = 0x10;
    const uint32_t data = R32(round + kData), record = data ? R32(data + kOf) : 0;
    if (!record || R32(record + kRoundMesh) != kItsMesh) return;
    for (uint32_t i = 0; i < 12; i += 4) {
        float &up = G<float>(round + kRows + kRow + i), &into = G<float>(round + kRows + 2 * kRow + i);
        const float was = up;
        up = -into, into = was;
    }
}

// a round meets something, cdecl (round). An exploding arrow does there what an ordinary one does, and stays
X86_EXTERN_FUNC(__imp__sub_00021A00);
X86_FUNC(sub_00021A00) {
    const uint32_t round = R32(ctx.esp + 4);
    const bool flew = round && G<uint16_t>(round + kState) != kStuck, ours = flew && IsExpArrow(round);
    __imp__sub_00021A00(ctx, base);
    if (flew && G<uint16_t>(round + kState) == kStuck) LookAway(round);
    if (ours && G<uint16_t>(round + kState) == kEnded && !(G<uint8_t>(round + kEnding) & 1)) StickWhereItMet(round);
}

// the next arrow goes in after a shot: the animation for the last one is told by the crossbow's number (record in edi)
X86_EXTERN_FUNC(__imp__sub_000B7CF0);
X86_FUNC(sub_000B7CF0) {
    const bool ours = game::ExpBowInPlay() && ctx.edi == Record(kExpBow);
    if (ours) G<uint16_t>(Record(kExpBow) + kBase) = uint16_t(kBow);
    __imp__sub_000B7CF0(ctx, base);
    if (ours) G<uint16_t>(Record(kExpBow) + kBase) = uint16_t(kExpBow);
}

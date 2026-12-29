#include "game/gun_look.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "common/guest_call.h"
#include "d3d/occlusion.h"
#include "game/exploding_arrows.h"
#include "game/glock.h"
#include "game/grapple_card.h"
#include "game/pc_guns.h"
#include "game/pc_maps.h"
#include "game/wall_hook.h"
#include "game/watch_press.h"
#include "game/weapon_models.h"
#include "game/weapon_wheel.h"
#include "kernel/memory.h"

namespace {

int g_own_draws = 0;  // GunLooks open now for a player's own model

using kernel::G;
using kernel::R32;

// object: its animation, which holds the parts carried with it (the gun in the hand), as 0xDB320 walks them
constexpr uint32_t kObjectAnimation = 0xB8;
constexpr uint32_t kAnimationRig = 0x74;
constexpr uint32_t kAnimationParts = 0xA0;
constexpr uint32_t kRigPartCount = 0x29;  // byte
constexpr uint32_t kPlayers = 0x1F6654;  // their objects, 4
constexpr uint32_t kWeaponInHand = 0x52;  // signed byte
constexpr uint32_t kPlayerController = 0xBC;
constexpr uint32_t kControllerModel = 0x778;  // the first-person model

// the steel's share by the weapon's record, its firing modes and looks side by side; the others have d3d::kSteelShare
struct Steel {
    int first, last;
    uint32_t percent;
};
constexpr int kAims = 0x1A, kAimsGrenades = 0x1B;
constexpr Steel kSteel[] = {
    {0x12, 0x13, 40},             // MP9
    {0x1C, 0x1C, 20},             // SPAS-12: half the MP9's
    {0x16, 0x19, 14},             // SG 552
    {kAims, kAimsGrenades, 0},    // AIMS-20
    {0x1E, 0x23, 14},             // tactical sniper rifles
    {0x24, 0x29, 0},              // covert ones: their silencer is no bare steel
    {0x2A, 0x2B, 8},              // grenade launcher
};

constexpr uint32_t kFamasSteel = 20;  // percent

constexpr int kGlock = 0x0A, kGlockBursts = 0x0B, kTwoGlocks = 0x0D;  // glock.h
// has the AT-420 Sentinel's model, and a band of its own
constexpr int kScorpion = 0x2E, kScorpionUnguided = 0x2F;

constexpr uint32_t kMeshById = 0x6B610;  // cdecl (id): the item 0xDDE50 draws
constexpr uint32_t kLightMesh = 0x2000132;
constexpr uint32_t kViewPosition = 0xB8;
constexpr uint32_t kMatrixSize = 64;
constexpr float kNearer = 0.8f;  // of the way from the eye

constexpr uint32_t kFirstLight = 8, kLights = 4;  // their places on the model, from the front of the gun to its back
constexpr uint32_t kShowPart = 0x135D0;           // cdecl (model, place, mesh or 0, frames or 0xFF for good)
constexpr uint32_t kForGood = 0xFF;

constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C;
constexpr uint32_t kRecordBase = 0x02;               // word: the weapon the record is a mode of
constexpr uint32_t kRounds = 0x15C, kRoundsSize = 12;  // in the controller, by record: the clip's rounds, a word

uint32_t g_light = 0;  // the lights' mesh while the gun draws in a player's hands
uint32_t g_view = 0;
int g_drawn_weapon = 0, g_looked_weapon = 0;
uint32_t g_drawn_object = 0;
int g_grenades = -1;   // and those left in it

int Grenades(uint32_t controller) { return G<int16_t>(controller + kRounds + kAimsGrenades * kRoundsSize); }

// how many are lit: one for each grenade left in the gun, all with more than there are lights
uint32_t GrenadeLights(uint32_t controller) {
    return uint32_t(std::clamp<int>(Grenades(controller), 0, kLights));
}

bool HoldsAims(uint32_t player) {
    uint32_t character = player ? R32(player + kObjectAnimation) : 0;
    int record = character ? G<int8_t>(character + kWeaponInHand) : 0;
    return record > 0 && G<uint16_t>(kRecords + uint32_t(record) * kRecordSize + kRecordBase) == kAims;
}

// the weapon a pickup is, 0 of another object
int PickupWeapon(uint32_t object) {
    constexpr uint32_t kObjectKind = 0xDB, kObjectData = 0xBC, kWeapon = 0x1C;  // byte, pointer, word in it
    constexpr uint8_t kPickup = 47;
    if (!object || G<uint8_t>(object + kObjectKind) != kPickup) return 0;
    uint32_t data = R32(object + kObjectData);
    return data ? G<int16_t>(data + kWeapon) : 0;
}

bool IsGlock(int weapon) { return weapon == kGlock || weapon == kGlockBursts || weapon == kTwoGlocks; }

d3d::Detail DetailOf(int weapon, bool own) {
    if (weapon > 0 && (game::PcGunAt(uint32_t(weapon)) >= 0 || game::HasRetroLook(uint32_t(weapon)))) return d3d::Detail::None;  // of ours in that record
    if (IsGlock(weapon)) return d3d::Detail::Marks;
    if (weapon != kScorpion && weapon != kScorpionUnguided) return d3d::Detail::None;
    if (game::LauncherModelsHere()) return d3d::Detail::None;
    return own ? d3d::Detail::Band : d3d::Detail::BandElsewhere;
}

bool IsCharacter(uint32_t object) {
    constexpr uint32_t kObjectKind = 0xDB;  // byte
    constexpr uint8_t kFigure = 2;
    return object && G<uint8_t>(object + kObjectKind) == kFigure;
}

}  // namespace

int game::DrawnGrenades() { return g_grenades; }

bool game::DrawingOwnGun() { return g_own_draws > 0; }

int game::DrawnWeapon() { return g_drawn_weapon; }
int game::LookedWeapon() { return g_looked_weapon; }
uint32_t game::DrawnObject() { return g_drawn_object; }

bool game::PartOf(uint32_t model, uint32_t object) {
    if (!model) return false;
    if (object == model) return true;
    uint32_t animation = R32(model + kObjectAnimation);
    uint32_t rig = animation ? R32(animation + kAnimationRig) : 0;
    if (!rig) return false;
    uint32_t parts = R32(animation + kAnimationParts);
    uint32_t count = G<uint8_t>(rig + kRigPartCount);
    for (uint32_t i = 0; i < count; i++) {
        if (R32(parts + i * 4) == object) return true;
    }
    return false;
}

game::GunLook::GunLook(X86Context& ctx, uint32_t object, uint32_t view) {
    uint32_t holder = object;
    bool own = false;
    for (uint32_t i = 0; i < 4 && !own; i++) {
        uint32_t player = R32(kPlayers + i * 4), controller = player ? R32(player + kPlayerController) : 0;
        if (!object || !controller || !PartOf(R32(controller + kControllerModel), object)) continue;
        holder = player;
        own = true;
    }
    if (own) d3d::OwnGun(own_ = true), g_own_draws++;
    constexpr uint32_t kObjectKind = 0xDB;
    constexpr uint8_t kPerson = 3;
    weapon_before_ = g_drawn_weapon, looked_before_ = g_looked_weapon, object_before_ = g_drawn_object;
    g_drawn_object = object;
    const bool holds = own || (holder && (IsCharacter(holder) || G<uint8_t>(holder + kObjectKind) == kPerson));
    const uint32_t drawn = holds ? R32(holder + kObjectAnimation) : 0;
    g_drawn_weapon = drawn ? G<int8_t>(drawn + kWeaponInHand) : 0;
    uint32_t character = own || IsCharacter(holder) ? R32(holder + kObjectAnimation) : 0;
    int record = character ? G<int8_t>(character + kWeaponInHand) : 0;
    uint32_t share = d3d::kSteelShare;
    if (game::IsFamas(record)) share = kFamasSteel, ours_ = true;
    for (const Steel& steel : kSteel)
        if (record >= steel.first && record <= steel.last && !game::IsFamas(record)) share = steel.percent, ours_ = true;
    int weapon = record ? record : PickupWeapon(object);
    g_looked_weapon = g_drawn_weapon ? g_drawn_weapon : weapon;
    DrawsGlock(!IsGlock(weapon) ? Glock::None : record ? Glock::Held : Glock::Lying);
    d3d::Detail detail = DetailOf(weapon, own);
    ours_ |= detail != d3d::Detail::None;
    if (ours_) d3d::SteelShare(share, detail);
    if (!own || (record != kAims && record != kAimsGrenades)) return;
    g_grenades = Grenades(R32(holder + kPlayerController));
    g_light = kernel::CallGuest(ctx, kMeshById, {kLightMesh});
    g_view = view;
}

game::GunLook::~GunLook() {
    g_drawn_weapon = weapon_before_, g_looked_weapon = looked_before_, g_drawn_object = object_before_;
    if (own_) d3d::OwnGun(false), g_own_draws--;
    DrawsGlock(Glock::None);
    if (!ours_) return;
    d3d::SteelShare(d3d::kSteelShare);
    g_light = 0;
    g_grenades = -1;
}

uint32_t game::GunLightMatrix(uint32_t item, uint32_t matrix) {
    if (!g_light || item != g_light || !g_view) return matrix;
    static const uint32_t nearer = mem::AllocSystem(kMatrixSize);
    for (uint32_t at = 0; at < kMatrixSize - 4; at += 4) {  // the last word is past a matrix's end
        uint32_t row = at / 16, axis = at / 4 % 4;
        float v = G<float>(matrix + at);
        if (axis < 3) v = v * kNearer + (row == 3 ? G<float>(g_view + kViewPosition + axis * 4) * (1 - kNearer) : 0);
        G<float>(nearer + at) = v;
    }
    return nearer;
}

// The missions let the grapple go only from a zone at the foot of its point, which one who jumps leaves: there it still
// goes for as long as the jump lasts, from the last ground on. (Matches have no such zones.)
static void GrappleFromJump(uint32_t player) {
    constexpr uint32_t kGrapple = 0x50, kZone = 0x8EF, kPosture = 0xD2, kPlayerIndex = 0x8DE, kMatch = 0x260018;
    constexpr uint8_t kGrappleZone = 2, kNoZone = 0xFF;
    constexpr int16_t kJumping = 2, kFalling = 3;
    constexpr uint32_t kMostPlayers = 4;
    static bool from_zone[kMostPlayers] = {};
    const uint32_t controller = player ? R32(player + kPlayerController) : 0, animation = player ? R32(player + kObjectAnimation) : 0;
    const uint8_t index = controller ? G<uint8_t>(controller + kPlayerIndex) : 0xFF;
    if (index >= kMostPlayers || !animation || R32(kMatch)) return;
    uint8_t& zone = G<uint8_t>(controller + kZone);
    const int16_t posture = G<int16_t>(player + kPosture);
    if (posture != kJumping && posture != kFalling) return void(from_zone[index] = zone == kGrappleZone);
    from_zone[index] |= zone == kGrappleZone;
    const uint8_t held = G<uint8_t>(animation + kWeaponInHand);
    if (from_zone[index] && zone == kNoZone && (held == kGrapple || held == kGrapple + 1)) zone = kGrappleZone;
}

// Away from those zones the missions do not let it go at all: it goes there too, holds on to nothing and comes back.
static bool g_holds_nothing[4] = {};  // by player, the hook that is out
constexpr uint32_t kGrappleZone = 0x8EF, kHookFlies = 0x110;  // in the controller

// Whether the zone here is lent one to fire from, till the weapon's input is over (0xBBD09 asks for it).
static bool LendGrappleZone(uint32_t player) {
    constexpr uint32_t kMatch = 0x260018;
    constexpr uint8_t kGrapple = 0x50, kMarked = 2, kNoMark = 0xFF;
    const uint32_t controller = player ? R32(player + kPlayerController) : 0, animation = player ? R32(player + kObjectAnimation) : 0;
    // only where there is no other mark: the action button asks for the ropes and rails here too, by theirs (0xB86B0)
    if (!controller || !animation || R32(kMatch) || G<uint8_t>(controller + kGrappleZone) != kNoMark) return false;
    const uint8_t held = G<uint8_t>(animation + kWeaponInHand);
    if (held != kGrapple && held != kGrapple + 1) return false;
    G<uint8_t>(controller + kGrappleZone) = kMarked;
    return true;
}

// the hook's end, cdecl (hook): what it struck, a grapple point among them, which pulls Bond up from here
X86_EXTERN_FUNC(__imp__sub_00022BD0);
X86_FUNC(sub_00022BD0) {
    constexpr uint32_t kData = 0xBC, kOwner = 0x24, kRecord = 0x38, kRecordKind = 0x70, kPlayerIndex = 0x8DE, kEnd = 0xD0;
    constexpr uint32_t kHook = 0x40;
    constexpr uint8_t kPlayerKind = 3;
    constexpr uint32_t kPlace = 0x24, kMatch = 0x260018;
    constexpr uint16_t kStruck = 2;
    constexpr float kOver = 1.5f;  // m, that the points' own size and the eyes may add
    const uint32_t hook = R32(ctx.esp + 4), data = hook ? R32(hook + kData) : 0, owner = data ? R32(data + kOwner) : 0;
    const uint32_t record = data ? R32(data + kRecord) : 0;
    const uint32_t controller = owner && G<uint8_t>(owner + 0xDB) == kPlayerKind ? R32(owner + kPlayerController) : 0;
    const uint8_t index = controller ? G<uint8_t>(controller + kPlayerIndex) : 0xFF;
    // The hook flies on past the grapple's reach, which only its aim goes by, and held at any point it met
    float far = 0;
    if (controller && R32(kMatch))
        for (uint32_t i = 0; i < 12; i += 4) far += std::pow(G<float>(hook + kPlace + i) - G<float>(owner + kPlace + i), 2.0f);
    const bool nothing = record && (R32(record + kRecordKind) & kHook) && index < 4 &&
                         (g_holds_nothing[index] || std::sqrt(far) > game::GrappleReach() + kOver) &&
                         G<uint16_t>(hook + kEnd) == kStruck;
    if (nothing) G<uint16_t>(hook + kEnd) = 0;
    __imp__sub_00022BD0(ctx, base);
    if (nothing) G<uint16_t>(hook + kEnd) = kStruck;
}

// The AIMS-20's change between bullets and grenades has no sound in the game, where the other guns' animations ask for one:
// its own bolt clicks.
static void ModeClick(X86Context& ctx, uint32_t player) {
    constexpr uint32_t kPlayAt = 0xCB8C0, kPlace = 0x24, kBolt = 0x40A, kLevel = 0x42C80000;  // 100.0f
    constexpr uint32_t kState = 0xD0, kPlayerIndex = 0x8DE, kMostPlayers = 4;
    constexpr int16_t kChanges = 8;  // the model's state as the gun goes over to its other mode
    static int held[kMostPlayers] = {};
    const uint32_t controller = player ? R32(player + kPlayerController) : 0, animation = player ? R32(player + kObjectAnimation) : 0;
    const uint32_t model = controller ? R32(controller + kControllerModel) : 0;
    const uint8_t index = controller ? G<uint8_t>(controller + kPlayerIndex) : 0xFF;
    if (index >= kMostPlayers || !animation || !model) return;
    const int now = G<int8_t>(animation + kWeaponInHand), before = held[index];
    held[index] = now;
    if (now + before != kAims + kAimsGrenades || std::abs(now - before) != 1 || G<int16_t>(model + kState) != kChanges) return;
    const X86Context keep = ctx;
    kernel::CallGuest(ctx, kPlayAt, {kBolt, player + kPlace, kLevel, kLevel, 0, 0, 0, 0});
    ctx = keep;
}

// the first-person weapon's input and parts each frame, cdecl (player)
X86_EXTERN_FUNC(__imp__sub_000BB300);
X86_FUNC(sub_000BB300) {
    uint32_t player = R32(ctx.esp + 4);
    game::WatchPress(ctx, player);
    game::GiveGrapple(ctx, player);
    game::GrappleCardFrame();
    game::GadgetKeys(ctx, player);
    GrappleFromJump(player);
    bool held = HoldsAims(player);
    const uint32_t hooks = player ? R32(player + kPlayerController) : 0;
    const uint8_t zone = hooks ? G<uint8_t>(hooks + kGrappleZone) : 0, flew = hooks ? G<uint8_t>(hooks + kHookFlies) : 0;
    const bool lent = LendGrappleZone(player);
    __imp__sub_000BB300(ctx, base);
    if (lent) G<uint8_t>(hooks + kGrappleZone) = zone;
    if (hooks && !flew && G<uint8_t>(hooks + kHookFlies)) {
        constexpr uint32_t kPlayerIndex = 0x8DE;
        if (const uint8_t index = G<uint8_t>(hooks + kPlayerIndex); index < 4) g_holds_nothing[index] = lent && !game::NearWallHook(player);
    }
    ModeClick(ctx, player);
    game::ShowArrows(ctx, player);
    uint32_t controller = held && HoldsAims(player) ? R32(player + kPlayerController) : 0;
    uint32_t model = controller ? R32(controller + kControllerModel) : 0;
    if (!model) return;
    // they go out from the front, so the last ones are nearest to the player
    uint32_t lit = game::OwnAims() ? 0 : GrenadeLights(controller);  // ours has lights of its own
    for (uint32_t i = 0; i < kLights; i++)
        kernel::CallGuest(ctx, kShowPart, {model, kFirstLight + i, i + lit >= kLights ? kLightMesh : 0, kForGood});
}

#include "game/gun_look.h"

#include <algorithm>

#include "common/guest_call.h"
#include "d3d/occlusion.h"
#include "game/glock.h"
#include "game/pc_guns.h"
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
    {0x16, 0x19, 14},             // SG 552
    {kAims, kAimsGrenades, 0},    // AIMS-20
    {0x1E, 0x23, 14},             // tactical sniper rifles
    {0x24, 0x29, 0},              // covert ones: their silencer is no bare steel
    {0x2A, 0x2B, 8},              // grenade launcher
};

constexpr uint32_t kFamasSteel = 20;  // percent

constexpr int kGlock = 0x0A, kGlockBursts = 0x0B;  // glock.h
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

// how many are lit: one for each grenade left in the gun, all with more than there are lights
uint32_t GrenadeLights(uint32_t controller) {
    return uint32_t(std::clamp<int>(G<int16_t>(controller + kRounds + kAimsGrenades * kRoundsSize), 0, kLights));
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

bool IsGlock(int weapon) { return weapon == kGlock || weapon == kGlockBursts; }

d3d::Detail DetailOf(int weapon, bool own) {
    if (weapon > 0 && (game::PcGunAt(uint32_t(weapon)) >= 0 || game::HasRetroLook(uint32_t(weapon)))) return d3d::Detail::None;  // of ours in that record
    if (IsGlock(weapon)) return d3d::Detail::Marks;
    if (weapon != kScorpion && weapon != kScorpionUnguided) return d3d::Detail::None;
    return own ? d3d::Detail::Band : d3d::Detail::BandElsewhere;
}

bool IsCharacter(uint32_t object) {
    constexpr uint32_t kObjectKind = 0xDB;  // byte
    constexpr uint8_t kFigure = 2;
    return object && G<uint8_t>(object + kObjectKind) == kFigure;
}

}  // namespace

bool game::DrawingOwnGun() { return g_own_draws > 0; }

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
    uint32_t character = own || IsCharacter(holder) ? R32(holder + kObjectAnimation) : 0;
    int record = character ? G<int8_t>(character + kWeaponInHand) : 0;
    uint32_t share = d3d::kSteelShare;
    if (game::IsFamas(record)) share = kFamasSteel, ours_ = true;
    for (const Steel& steel : kSteel)
        if (record >= steel.first && record <= steel.last && !game::IsFamas(record)) share = steel.percent, ours_ = true;
    int weapon = record ? record : PickupWeapon(object);
    DrawsGlock(!IsGlock(weapon) ? Glock::None : record ? Glock::Held : Glock::Lying);
    d3d::Detail detail = DetailOf(weapon, own);
    ours_ |= detail != d3d::Detail::None;
    if (ours_) d3d::SteelShare(share, detail);
    if (!own || (record != kAims && record != kAimsGrenades)) return;
    g_light = kernel::CallGuest(ctx, kMeshById, {kLightMesh});
    g_view = view;
}

game::GunLook::~GunLook() {
    if (own_) d3d::OwnGun(false), g_own_draws--;
    DrawsGlock(Glock::None);
    if (!ours_) return;
    d3d::SteelShare(d3d::kSteelShare);
    g_light = 0;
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

// the first-person weapon's input and parts each frame, cdecl (player)
X86_EXTERN_FUNC(__imp__sub_000BB300);
X86_FUNC(sub_000BB300) {
    uint32_t player = R32(ctx.esp + 4);
    bool held = HoldsAims(player);
    __imp__sub_000BB300(ctx, base);
    uint32_t controller = held && HoldsAims(player) ? R32(player + kPlayerController) : 0;
    uint32_t model = controller ? R32(controller + kControllerModel) : 0;
    if (!model) return;
    // they go out from the front, so the last ones are nearest to the player
    uint32_t lit = GrenadeLights(controller);
    for (uint32_t i = 0; i < kLights; i++)
        kernel::CallGuest(ctx, kShowPart, {model, kFirstLight + i, i + lit >= kLights ? kLightMesh : 0, kForGood});
}

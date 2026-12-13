#include "game/gun_look.h"

#include "common/guest_call.h"
#include "d3d/occlusion.h"
#include "game/glock18.h"
#include "kernel/memory.h"

namespace {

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

// two pairs of guns share their models: the second of each has something of its own
constexpr int kGlock18 = 0x0C;
constexpr int kScorpion = 0x2E, kScorpionUnguided = 0x2F;

constexpr uint32_t kMeshById = 0x6B610;  // cdecl (id): the item 0xDDE50 draws
constexpr uint32_t kLightMesh = 0x2000132;
constexpr uint32_t kViewPosition = 0xB8;
constexpr uint32_t kMatrixSize = 64;
constexpr float kNearer = 0.8f;  // of the way from the eye

uint32_t g_light = 0;  // the lights' mesh while the gun draws in a player's hands
uint32_t g_view = 0;

// the weapon a pickup is, 0 of another object
int PickupWeapon(uint32_t object) {
    constexpr uint32_t kObjectKind = 0xDB, kObjectData = 0xBC, kWeapon = 0x1C;  // byte, pointer, word in it
    constexpr uint8_t kPickup = 47;
    if (!object || G<uint8_t>(object + kObjectKind) != kPickup) return 0;
    uint32_t data = R32(object + kObjectData);
    return data ? G<int16_t>(data + kWeapon) : 0;
}

d3d::Detail DetailOf(int weapon, bool own) {
    if (weapon == kGlock18) return d3d::Detail::Marks;
    if (weapon != kScorpion && weapon != kScorpionUnguided) return d3d::Detail::None;
    return own ? d3d::Detail::Band : d3d::Detail::BandElsewhere;
}

bool IsCharacter(uint32_t object) {
    constexpr uint32_t kObjectKind = 0xDB;  // byte
    constexpr uint8_t kFigure = 2;
    return object && G<uint8_t>(object + kObjectKind) == kFigure;
}

}  // namespace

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
    if (own) d3d::OwnGun(own_ = true);
    uint32_t character = own || IsCharacter(holder) ? R32(holder + kObjectAnimation) : 0;
    int record = character ? G<int8_t>(character + kWeaponInHand) : 0;
    uint32_t share = d3d::kSteelShare;
    for (const Steel& steel : kSteel)
        if (record >= steel.first && record <= steel.last) share = steel.percent, ours_ = true;
    int weapon = record ? record : PickupWeapon(object);
    DrawsGlock18(weapon != kGlock18 ? Glock18::None : record ? Glock18::Held : Glock18::Lying);
    d3d::Detail detail = DetailOf(weapon, own);
    ours_ |= detail != d3d::Detail::None;
    if (ours_) d3d::SteelShare(share, detail);
    if (!own || (record != kAims && record != kAimsGrenades)) return;
    g_light = kernel::CallGuest(ctx, kMeshById, {kLightMesh});
    g_view = view;
}

game::GunLook::~GunLook() {
    if (own_) d3d::OwnGun(false);
    DrawsGlock18(Glock18::None);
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

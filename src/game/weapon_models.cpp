// The guns' and the timed charge's own shapes: see weapon_models.h.
#define NOMINMAX
#include "game/weapon_models.h"
#include "game/weapon_holds.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

#include "d3d/surfaces.h"
#include "game/exploding_arrows.h"
#include "game/gadget_body.h"
#include "game/gun_look.h"
#include "game/keypad_model.h"
#include "game/medic_box.h"
#include "game/mp9_silencer.h"
#include "kernel/memory.h"

namespace {

using bones::M;
using kernel::R32;

constexpr uint32_t kId = 4, kVertexCount = 8;  // in a mesh's record

// in the files' order
constexpr game::GadgetBody::Part kGun[] = {{"body", false, false, -1, gpu::surfaces::Kind::LensSg}, {"magazine", false, false, 0},
                                           {"slide", false, false, 0},   {"trigger", false, false, 0},
                                           {"far", false, false, 0}, {"pickup", false, false, 0}};
constexpr game::GadgetBody::Part kArctic[] = {{"body", false, false, -1, gpu::surfaces::Kind::SteelSg}, {"magazine", false, false, 0},
                                              {"slide", false, false, 0},   {"trigger", false, false, 0},
                                              {"far", false, false, 0}};
// and those make_weapons.py calls level guns, their parts in its order
template <size_t kParts>
constexpr auto LevelGun(gpu::surfaces::Kind body = {}) {
    std::array<game::GadgetBody::Part, kParts> parts{};
    parts.fill({"part", false, false, 0});
    parts[0] = {"body", false, false, -1, body};
    return parts;
}
enum : size_t { kBowTrigger = 1, kBowMagazine, kBowLever, kBowLeft, kBowRight, kBowBolt, kBowFar, kBowPickup };
enum : size_t { kSpasTrigger = 1, kSpasSwitch, kSpasPump, kSpasShell, kSpasFar, kSpasPickup, kSpasThing };
enum : size_t { kMglDrum = 1, kMglFirst, kMglLast, kMglFar, kMglPickup };
enum : size_t { kMp9Trigger = 1, kMp9Slide, kMp9Magazine, kMp9Silencer, kMp9Far, kMp9Pickup, kMp9FarSilencer };
enum : size_t { kMp5Trigger = 1, kMp5Magazine, kMp5Handle, kMp5Silencer, kMp5Far, kMp5FarSilencer };
constexpr auto kBow = LevelGun<9>(gpu::surfaces::Kind::LensBow);
enum : size_t { kHead, kHeadFar, kHeadPickup };
constexpr auto kExpHead = LevelGun<3>();  // the exploding arrow's, over the point of the ordinary one
constexpr auto kSpas = LevelGun<8>(gpu::surfaces::Kind::SteelOwn);
constexpr auto kMgl = LevelGun<6>(gpu::surfaces::Kind::LensMgl);
constexpr auto kMp9 = LevelGun<8>(gpu::surfaces::Kind::SteelOwn);
constexpr auto kMp5 = LevelGun<7>();
enum : size_t { kRocketsHeld = 1, kLauncherFar, kLauncherPickup, kLauncherLying, kLauncherLights };
constexpr auto kPlainLauncher = LevelGun<5>(gpu::surfaces::Kind::LensLauncher);
constexpr auto kGuidedLauncher = [] {
    auto parts = LevelGun<6>(gpu::surfaces::Kind::LensLauncher);
    parts[kLauncherLights] = {"lights", false, true};
    return parts;
}();
enum : size_t { kAimsBody, kAimsTrigger, kAimsLever, kAimsMagazine, kAimsGrenades, kAimsFar, kAimsPickup, kAimsLight };
constexpr game::GadgetBody::Part kAims[] = {{"body", false, false, -1, gpu::surfaces::Kind::LensXm}, {"trigger", false, false, 0},
                                            {"lever", false, false, 0},
                                            {"magazine", false, false, 0}, {"grenades", false, false, 0},
                                            {"far", false, false, 0},      {"pickup", false, false, 0},
                                            {"light", false, true}};
enum : size_t { kHeld, kPlaced, kPickup, kDemo, kFigures, kLight = kFigures + 10 };
constexpr game::GadgetBody::Part kCharge[] = {
    {"held"}, {"placed", false, false, 0}, {"pickup", false, false, 0}, {"demo", false, false, 0},
    {"0", false, true}, {"1", false, false, 4}, {"2", false, false, 4}, {"3", false, false, 4}, {"4", false, false, 4},
    {"5", false, false, 4}, {"6", false, false, 4}, {"7", false, false, 4}, {"8", false, false, 4}, {"9", false, false, 4},
    {"light", false, false, 4}};
game::GadgetBody g_sg("sg 552", L"sg552.pcg", 0x31524753 /* "SGR1" */, nullptr, kGun);
game::GadgetBody g_arctic("arctic sg 552", L"sg552_arctic.pcg", 0x31414753 /* "SGA1" */, nullptr, kArctic);
game::GadgetBody g_bow("delta repeater", L"delta_repeater.pcg", 0x31505244 /* "DRP1" */, nullptr, kBow);
game::GadgetBody g_exp_head("exploding arrow", L"delta_repeater_exp.pcg", 0x31585244 /* "DRX1" */, nullptr, kExpHead);
game::GadgetBody g_spas("spas-12", L"spas12.pcg", 0x31535053 /* "SPS1" */, nullptr, kSpas);
game::GadgetBody g_mgl("mgl", L"mgl.pcg", 0x314C474D /* "MGL1" */, nullptr, kMgl);
game::GadgetBody g_mp9("mp9", L"mp9.pcg", 0x3139504D /* "MP91" */, nullptr, kMp9);
game::GadgetBody g_mp5("mp5k", L"mp5k.pcg", 0x4B35504D /* "MP5K" */, nullptr, kMp5);
game::GadgetBody g_aims("aims-20", L"xm29.pcg", 0x31394D58 /* "XM91" */, nullptr, kAims);
game::GadgetBody g_scorpion("at-600 scorpion", L"scorpion.pcg", 0x314C4353 /* "SCL1" */, nullptr, kPlainLauncher);
game::GadgetBody g_sentinel("at-420 sentinel", L"sentinel.pcg", 0x314C5453 /* "STL1" */, nullptr, kGuidedLauncher);
game::GadgetBody g_charge("timed charge", L"timed_charge.pcg", 0x31484354 /* "TCH1" */, nullptr, kCharge);

// the proximity grenade: in the hand, where the game shows its lamp red or green; one by itself and the pile that lies
// about, each with its lamp after it
enum : size_t { kGrenadeHeld, kGrenadeHeldRed, kGrenadeHeldGreen, kGrenadeOne, kGrenadeOneLamp, kGrenadePile, kGrenadePileLamp };
constexpr game::GadgetBody::Part kGrenade[] = {{"held"}, {"held red", false, true}, {"held green", false, true}, {"one"}, {"one lamp", false, true, kGrenadeHeldGreen},
                                               {"pile", false, false, kGrenadeOne}, {"pile lamp", false, true, kGrenadeHeldGreen}};
game::GadgetBody g_grenade("proximity grenade", L"proximity_grenade.pcg", 0x31475850 /* "PXG1" */, nullptr, kGrenade);

game::GadgetBody* const kBodies[] = {&g_sg, &g_arctic, &g_bow, &g_exp_head, &g_spas, &g_mgl, &g_mp9, &g_mp5, &g_scorpion, &g_sentinel, &g_aims, &g_charge, &g_grenade};

// the game's meshes, by the numbers their files give them
struct Own {
    uint32_t id, vertices;
    game::GadgetBody* body;
    size_t part;
};
constexpr size_t kNothing = SIZE_MAX;  // what is part of our body: the guns' own selector, the MP5K's ring
constexpr uint32_t kNoId = 0xFFFFFFFF, kChargeVertices = 1507, kAimsVertices = 1224;
constexpr uint32_t kMp5kSilenced = 0x20009CE;  // in others' hands, with its silencer
const Own kOwn[] = {
    {0x20001DC, 1834, &g_sg, 0},     {0x20001DF, 100, &g_sg, 1},     {0x20001DE, 106, &g_sg, 2},
    {0x20001DD, 40, &g_sg, 3},       {0x2000207, 32, &g_sg, kNothing},      {0x200025D, 909, &g_sg, 4},
    {0x2000677, 909, &g_sg, 5},      {0x2000B1C, 1393, &g_arctic, 0}, {0x2000B1D, 100, &g_arctic, 1},
    {0x2000B1F, 106, &g_arctic, 2},  {0x2000B1E, 40, &g_arctic, 3},  {0x2000B20, 32, &g_arctic, kNothing},
    {0x200080F, 1629, &g_bow, 0},    {0x2000810, 65, &g_bow, kBowTrigger},     {0x2000811, 120, &g_bow, kBowMagazine},
    {0x2000812, 108, &g_bow, kBowLever},     {0x2000813, 4, &g_bow, kBowLeft},         {0x2000815, 8, &g_bow, kBowRight},
    {0x2000816, 49, &g_bow, kBowBolt},       {0x20008AD, 1526, &g_bow, kBowFar},
    {0x2000544, 1656, &g_spas, 0},   {0x2000545, 24, &g_spas, kSpasSwitch},    {0x2000546, 26, &g_spas, kSpasTrigger},
    {0x2000547, 190, &g_spas, kSpasPump},    {0x2000548, 42, &g_spas, kSpasShell},     {0x2000560, 992, &g_spas, kSpasFar},
    {0x200067C, 992, &g_spas, kSpasPickup},
    {0x200085E, 1309, &g_mgl, 0},    {0x200085F, 500, &g_mgl, kMglDrum},       {0x2000860, 45, &g_mgl, kMglFirst},
    {0x2000861, 45, &g_mgl, kMglLast},       {0x20008AB, 1291, &g_mgl, kMglFar},
    {0x20001D3, 1696, &g_mp9, 0},    {0x20001D4, 59, &g_mp9, kMp9Trigger},     {0x20001D5, 108, &g_mp9, kMp9Slide},
    {0x20001D6, 24, &g_mp9, kMp9Magazine},   {0x2000201, 50, &g_mp9, kNothing},        {0x200025C, 1072, &g_mp9, kMp9Far},
    {0x200067D, 1072, &g_mp9, kMp9Pickup},
    {0x20005AD, 1688, &g_mp5, 0},    {0x20005B0, 58, &g_mp5, kMp5Trigger},     {0x20005AE, 146, &g_mp5, kMp5Magazine},
    {0x20005B1, 34, &g_mp5, kMp5Handle},     {0x20005AF, 58, &g_mp5, kNothing},        {0x20005B2, 48, &g_mp5, kMp5Silencer},
    {0x2000606, 73, &g_mp5, kNothing},       // the ring at its back, part of our body
    {0x2000314, 1069, &g_mp5, kMp5Far},      {kMp5kSilenced, 1101, &g_mp5, kMp5Far},
    {0x20007BF, 2036, &g_aims, kAimsBody},     {0x20007C0, 40, &g_aims, kAimsTrigger},   {0x20007C1, 33, &g_aims, kAimsLever},
    {0x20007C2, 24, &g_aims, kNothing},        {0x20007C3, 141, &g_aims, kAimsMagazine}, {0x20007C4, 106, &g_aims, kAimsGrenades},
    {0x20007C5, 32, &g_aims, kNothing},        {0x20007EF, 1192, &g_aims, kAimsFar},
    {0x2000B44, 870, &g_arctic, 4},  {0x2000790, kChargeVertices, &g_charge, kHeld},
    {0x20007B3, kChargeVertices, &g_charge, kPlaced}, {0x2000758, kChargeVertices, &g_charge, kDemo},
    {0x2000759, kChargeVertices, &g_charge, kDemo},
    {0x2000732, 188, &g_grenade, kGrenadeHeld}, {0x2000A3C, 24, &g_grenade, kGrenadeHeldGreen},
    {0x2000A6E, 212, &g_grenade, kGrenadeOne}};
// the two rocket launchers share the game's meshes: which of the two it is, the weapon says
constexpr int kScorpion = 0x2E, kScorpionUnguided = 0x2F;  // its records; the others are the Sentinel's
constexpr struct {
    uint32_t id, vertices;
    size_t part;
} kLaunchers[] = {{0x20004A8, 1429, 0},           {0x2000401, 410, kRocketsHeld},     {0x20004B1, 1243, kLauncherFar},
                  {0x2000A75, 1724, kLauncherPickup}, {0x200067A, 1196, kLauncherLying}};

const Own* LauncherOf(uint32_t record, uint32_t id, uint32_t vertices) {
    static Own own;
    const int weapon = game::LookedWeapon();
    game::GadgetBody* const body = weapon == kScorpion || weapon == kScorpionUnguided ? &g_scorpion : &g_sentinel;
    for (const auto& l : kLaunchers)
        if (l.id == id && l.vertices == vertices) return own = {id, vertices, body, l.part}, &own;
    if (id != kNoId || vertices != 1724 || !game::MeshNamed(record, "PICKUP_RocketLauncher")) return nullptr;
    return own = {id, vertices, body, kLauncherPickup}, &own;
}

constexpr uint32_t kFirstFigure = 0x2000791;  // the game's own, its ten after one another

const Own* Find(uint32_t record) {
    const uint32_t id = R32(record + kId), vertices = R32(record + kVertexCount);
    for (const Own& own : kOwn)
        if (own.id == id && own.vertices == vertices) return &own;
    if (const Own* launcher = LauncherOf(record, id, vertices)) return launcher;
    // the charge lying in a mission is a thing of the level's, without a number
    static const Own lying{kNoId, kChargeVertices, &g_charge, kPickup};
    const bool charge = id == kNoId && vertices == kChargeVertices &&
                        (game::MeshNamed(record, "SatchelCharge_Pickup") || game::MeshNamed(record, "oPickUp_SatchelCharge_Pickup"));
    if (charge) return &lying;
    // so are these where they lie in a match
    struct Lying {
        const char* name;
        Own own;
    };
    static const Lying guns[] = {{"Pickup_Crossbow", {kNoId, 1525, &g_bow, kBowPickup}},
                                 {"oPickUp_Spas12_3rd_LOD0", {kNoId, 992, &g_spas, kSpasThing}},
                                 {"oPickUp_Grenade_launcher", {kNoId, 1291, &g_mgl, kMglPickup}},
                                 {"Button_OFF", {kNoId, 24, &g_grenade, kGrenadeHeldRed}},
                                 {"PICKUP_Sticky_mine", {kNoId, 1060, &g_grenade, kGrenadePile}}};
    for (const Lying& gun : guns)
        if (gun.own.vertices == vertices && game::MeshNamed(record, gun.name)) return &gun.own;
    static const Own dropped{kNoId, kAimsVertices, &g_aims, kAimsPickup};
    return vertices == kAimsVertices && game::MeshNamed(record, "PICKUP_HKOICW") ? &dropped : nullptr;
}

// What turns about a joint a little off ours: from the game's to ours, in the gun's mesh. The gun is drawn before its parts.
struct Joint {
    const game::GadgetBody* body;
    size_t first, last;
    bones::V to;
} constexpr kJoints[] = {{&g_mgl, kMglDrum, kMglLast, {0, 0.00828f, -0.00148f}},  // the drum with its rounds
                         {&g_bow, kBowLeft, kBowLeft, {0.0306f, -0.0033f, -0.0155f}},  // the ends of the string
                         {&g_bow, kBowRight, kBowRight, {-0.0305f, -0.0039f, -0.0165f}}};
M g_gun = {}, g_magazine = {};  // the last one's place, and the last crossbow's magazine's

void MendJoint(const Own& own, M& at) {
    for (const Joint& j : kJoints)
        if (own.body == j.body && own.part >= j.first && own.part <= j.last) at.t = at.t + bones::Turned(j.to, g_gun) - bones::Turned(j.to, at);
}

// a bolt of the crossbow in one of the two places in its magazine
bool InMagazine(const M& at) {
    constexpr bones::V kPlaces[] = {{0, -0.031f, 0.129f}, {0, -0.083f, 0.129f}};  // from the gun's
    constexpr bones::V kFromMagazine[] = {{0, 0.0551f, -0.1926f}, {0, 0.003f, -0.1927f}};
    auto lies = [&](const M& of, const bones::V& place) { return bones::Length(bones::Turned(place, of) + of.t - at.t) < 0.02f; };
    return lies(g_gun, kPlaces[0]) || lies(g_gun, kPlaces[1]) || lies(g_magazine, kFromMagazine[0]) || lies(g_magazine, kFromMagazine[1]);
}

// The charges drawn lately, for their figures: the game draws each by itself, in a place on its charge
struct Charge {
    M at;
    bool held = false;
    int figures[2] = {-1, -1};  // tens and ones
    uint64_t drawn = 0;
} g_charges[64];
uint64_t g_draws = 0;

// where the game has its tens and its ones on a charge as it is placed, and that charge's turn in the hand
constexpr bones::V kFigureAt[] = {{0.0937f, -0.0023f, -0.1227f}, {0.0322f, -0.0023f, -0.1227f}};
constexpr M kHold{{{0.9894f, -0.0188f, 0.1440f}, {-0.1292f, 0.3384f, 0.9321f}, {-0.0662f, -0.9408f, 0.3324f}}, {}};
constexpr M kHeldFace{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {0, -0.012f, -0.066f}}, kPlacedFace{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {0, 0, -0.0482f}};
constexpr float kOnesOver = 0.0312f, kLightOver = 0.01135f;  // from the tens, and from a light to the next
constexpr int kLights = 10, kSecondsALight = 3;

float Apart(const M& a, const M& b) {
    float most = bones::Length(a.t - b.t);
    for (int i = 0; i < 3; i++) most = std::max(most, bones::Length(a.r[i] - b.r[i]));
    return most;
}

void SawCharge(const M& at, bool held) {
    Charge* into = nullptr;
    const Charge* before = nullptr;  // the same one a moment ago
    for (Charge& c : g_charges) {
        if (!c.drawn || c.held != held) continue;
        if (Apart(c.at, at) < 1e-4f) into = &c;
        if (bones::Length(c.at.t - at.t) < 0.4f && (!before || c.drawn > before->drawn)) before = &c;
    }
    if (!into) {
        const Charge was = before ? *before : Charge{};
        into = &*std::ranges::min_element(g_charges, {}, &Charge::drawn);
        *into = was;
        into->at = at, into->held = held;
    }
    into->drawn = ++g_draws;
}

// The charge a figure is on, which of the two it is, and how far the charge went up since it was drawn: a picture may have
// the figures before their charge, which rides a lift or falls down its shaft.
Charge* ChargeOf(const bones::V& at, int& which, float& up) {
    constexpr float kNear = 0.028f, kMostUp = 0.6f;
    constexpr uint64_t kLately = 64;
    Charge *best = nullptr, *moved = nullptr;
    int moved_which = 0;
    float moved_up = 0;
    for (Charge& c : g_charges) {
        if (!c.drawn) continue;
        const M place = c.held ? bones::Then(kHold, c.at) : c.at;
        for (int i = 0; i < 2; i++) {
            const bones::V off = at - bones::Turned(kFigureAt[i], place) - place.t;
            if (bones::Length(off) < kNear) {
                if (!best || c.drawn >= best->drawn) best = &c, which = i;
            } else if (!c.held && g_draws - c.drawn < kLately && std::hypot(off.x, off.z) < kNear && std::abs(off.y) < kMostUp &&
                       (!moved || c.drawn > moved->drawn)) {
                moved = &c, moved_which = i, moved_up = off.y;
            }
        }
    }
    up = 0;
    if (best || !moved) return best;
    which = moved_which, up = moved_up;
    return moved;
}

M Over(float x) { return {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {-x, 0, 0}}; }  // to the eyes' right

constexpr int kAimsLights = 6;        // lights in the AIMS-20's sight, a grenade each
constexpr bones::V kAimsLightOver{0, 0.00385f, 0.02652f};  // from the last one to the next, in the gun's mesh

game::WeaponDraw g_out[3 + kLights];

// The charge of the scenes in the lift shaft is a mesh of its own, turned and made smaller, and so are its figures, of
// which it has four. This is from the one placed to it.
constexpr float kDemoSize = 0.83333f;
constexpr M kToDemo{{{-kDemoSize, 0, 0}, {0, 0, -kDemoSize}, {0, -kDemoSize, 0}}, {}};
constexpr uint32_t kFirstDemoFigure = 0x2000754;
constexpr int kDemoFigures = 4;

// the figure of either place on a charge, and with the tens the bar of lights for both
size_t DrawFigure(X86Context& ctx, uint32_t record, const M& face, int which, int figure, int seconds, size_t count) {
    if (uint32_t mesh = g_charge.Made(ctx, kFigures + size_t(figure), record))
        g_out[count++] = {mesh, bones::Then(Over(which ? kOnesOver : 0), face)};
    if (which || seconds < 0) return count;
    const int lit = std::min((seconds + kSecondsALight - 1) / kSecondsALight, kLights);
    const uint32_t light = g_charge.Made(ctx, kLight, record);
    for (int i = 0; light && i < lit; i++) g_out[count++] = {light, bones::Then(Over(kLightOver * float(i)), face)};
    return count;
}

// The charges the guards throw down the shaft show nothing in their scenes, and count from 15 once they fall. The last
// one, stuck to its wall, gets its figures from its scene, from 3.
bool ThrownInShaft() {
    constexpr uint32_t kSwitches = 0x1DF138, kLastScene = 0x84;
    return !bones::G<uint8_t>(kSwitches + kLastScene);
}
constexpr int kThrownSeconds = 15;

// The floor under each thing that lies about, looked for once where it lies
struct Floor {
    bones::V under;
    float height = 0;
    bool met = false;
};
std::unordered_map<uint32_t, Floor> g_floors;  // by its object

// how high the floor is over the lowest point of one that lies upright, 0 where that is clear of it
float OutOfFloor(X86Context& ctx, uint32_t object, const bones::V& at, float lowest) {
    constexpr float kFromOver = 0.02f, kReach = 0.4f, kLevel = 0.7f;  // the launcher's goes deepest, 0.29 m
    auto [it, added] = g_floors.try_emplace(object);
    Floor& floor = it->second;
    if (added || bones::Length(floor.under - at) > 1e-3f) {
        const X86Context before = ctx;
        const bones::Hit hit = bones::Ray(ctx, object, at + bones::kUp * kFromOver, at - bones::kUp * kReach);
        ctx = before;
        const uint8_t type = hit.met && hit.on ? bones::G<uint8_t>(hit.on + bones::kObjectType) : 0;
        if (type == bones::kCharacter || type == bones::kPlayer) return g_floors.erase(it), 0.0f;  // once they are gone
        floor = {at, hit.at.y, hit.met && hit.normal.y > kLevel};
    }
    return floor.met ? std::max(0.0f, floor.height - (at.y + lowest)) : 0.0f;
}

// How far up one of ours that lies about is drawn. The game drops a pickup till its own mesh's lowest point is on the
// floor, and ours may reach lower. Most of a match's places are 0.1 m over the floor, whatever lies there, which the taller
// guns sank into with the game's meshes too.
float LyingLift(X86Context& ctx, uint32_t item, const bones::Box& ours, const M& at) {
    constexpr uint32_t kItemBox = 0x1C, kState = 0x18;  // in the pickup's data: 0 while it falls
    constexpr uint8_t kLies = 47;
    constexpr float kUpright = 0.98f;
    const uint32_t object = game::DrawnObject();
    if (!object || bones::G<uint8_t>(object + bones::kObjectType) != kLies) return 0;
    const float lowest = bones::Lowest(ours, at), lift = bones::Lowest(bones::G<bones::Box>(item + kItemBox), at) - lowest;
    const uint32_t data = R32(object + bones::kObjectData);
    // those a mission leans on something or lays on their side stay as they were laid
    if (!data || !bones::G<uint16_t>(data + kState) || !R32(object + bones::kRoom) || at.r[1].y < kUpright * bones::Length(at.r[1])) return lift;
    return lift + OutOfFloor(ctx, object, at.t, lowest + lift);
}

}  // namespace

bool game::WeaponModel(X86Context& ctx, uint32_t item, uint32_t mesh, uint32_t matrix, std::span<const WeaponDraw>& draws) {
    const uint32_t record = MeshRecord(mesh);
    if (!record || !matrix) return false;
    if (IsMedicBox(DrawnObject())) {
        const size_t drawn = DrawMedicBox(ctx, item, record, matrix, g_out);
        if (drawn) draws = {g_out, drawn};
        return drawn != 0;
    }
    const uint32_t id = R32(record + kId);
    const bool demo = id >= kFirstDemoFigure && id < kFirstDemoFigure + kDemoFigures;
    if (demo || (id >= kFirstFigure && id < kFirstFigure + 10)) {
        if (!g_charge.Here()) return false;
        const M at = bones::Load(matrix);
        int which = 0;
        float up = 0;
        Charge* c = ChargeOf(at.t, which, up);
        draws = {};
        if (!c) return true;  // the game's green ones would float before ours
        c->figures[which] = int(id - (demo ? kFirstDemoFigure : kFirstFigure));
        M face = bones::Then(c->held ? bones::Then(kHeldFace, kHold) : kPlacedFace, c->at);
        face.t.y += up;
        const int seconds = c->figures[1] < 0 ? -1 : c->figures[0] * 10 + c->figures[1];
        draws = {g_out, DrawFigure(ctx, record, face, which, c->figures[which], seconds, 0)};
        return true;
    }
    if (const uint32_t count = KeypadModel(ctx, record, matrix, g_out)) return draws = {g_out, count}, true;
    const Own* own = Find(record);
    if (!own || !own->body->Here()) return false;
    draws = {};
    if (own->part == kNothing) return true;
    const uint32_t ours = own->body->Made(ctx, own->part, record);
    if (!ours) return false;
    M at = bones::Load(matrix);
    if (!own->part) g_gun = at;
    if (own->body == &g_bow && own->part == kBowMagazine) g_magazine = at;
    MendJoint(*own, at);
    at.t.y += LyingLift(ctx, item, own->body->Extent(own->part), at);
    if (own->body == &g_charge && own->part <= kPlaced) SawCharge(at, own->part == kHeld);
    g_out[0] = {ours, at};
    size_t count = 1;
    if (own->body == &g_charge && own->part == kDemo) {
        const M as_placed = bones::Then(kToDemo, at), face = bones::Then(kPlacedFace, as_placed);
        SawCharge(as_placed, false);
        if (ThrownInShaft())
            for (int which : {0, 1}) count = DrawFigure(ctx, record, face, which, which ? kThrownSeconds % 10 : kThrownSeconds / 10, kThrownSeconds, count);
    }
    if (own->body == &g_mp9 && (own->part == 0 || own->part == kMp9Far)) {
        const std::optional<M> silencer = Mp9SilencerAt(at);
        if (uint32_t mesh_of = silencer ? g_mp9.Made(ctx, own->part ? kMp9FarSilencer : kMp9Silencer, record) : 0) g_out[count++] = {mesh_of, *silencer};
    }
    if (own->body == &g_grenade && (own->part == kGrenadeOne || own->part == kGrenadePile))
        if (uint32_t lamp = own->body->Made(ctx, own->part + 1, record)) g_out[count++] = {lamp, at};
    if (own->body == &g_sentinel && !own->part)
        if (uint32_t lights = own->body->Made(ctx, kLauncherLights, record)) g_out[count++] = {lights, at};
    if (id == kMp5kSilenced)
        if (uint32_t silencer = g_mp5.Made(ctx, kMp5FarSilencer, record)) g_out[count++] = {silencer, at};
    // the game shows the crossbow's next bolts in its magazine, which ours is too low for: only the loaded one and those shot
    if (own->body == &g_bow && own->part == kBowBolt && InMagazine(at)) return true;
    const bool arrow = own->body == &g_bow && (own->part == kBowBolt || own->part == kBowFar || own->part == kBowPickup);
    if (arrow && DrawsExpArrows() && g_exp_head.Here()) {
        const size_t part = own->part == kBowBolt ? kHead : own->part == kBowFar ? kHeadFar : kHeadPickup;
        if (uint32_t head = g_exp_head.Made(ctx, part, record)) g_out[count++] = {head, at};
    }
    if (own->body == &g_aims && own->part == kAimsBody) {
        const uint32_t light = g_aims.Made(ctx, kAimsLight, record);
        for (int i = 0; light && i < std::min(DrawnGrenades(), kAimsLights); i++) {
            const M over{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {0, kAimsLightOver.y * float(i), kAimsLightOver.z * float(i)}};
            g_out[count++] = {light, bones::Then(over, at)};
        }
    }
    draws = {g_out, count};
    return true;
}

bool game::LauncherModelsHere() { return g_scorpion.Here() && g_sentinel.Here(); }

bool game::OwnAims() { return g_aims.Here(); }
bool game::Mp9ModelHere() { return g_mp9.Here(); }

bool game::HoldsMp5k(uint32_t object) {
    constexpr uint32_t kInHand = 0x52;
    constexpr int8_t kSilencedMp5k = 0x14, kMp5k = 0x15;
    if (!object) return false;
    const uint8_t type = kernel::G<uint8_t>(object + bones::kObjectType);
    const uint32_t holder = type == bones::kPlayer || type == bones::kCharacter ? R32(object + bones::kHolder) : 0;
    const int8_t weapon = holder ? kernel::G<int8_t>(holder + kInHand) : 0;
    return weapon == kSilencedMp5k || weapon == kMp5k;
}

void game::GripMp5k(uint32_t instance) {
    using bones::V;
    constexpr uint32_t kPalm = 23, kRightPalm = 35;  // of the 73
    // the left palm in the right one's space with the gun at the hip, and how much further ahead the aiming pose has it
    constexpr M kGrip{{{0.159f, 0.986f, -0.045f}, {-0.977f, 0.164f, 0.138f}, {0.143f, 0.021f, 0.990f}},
                      {-0.270f, 0.004f, 0.011f}};
    constexpr float kFurther = 0.2f;
    constexpr float kBeside = 0.12f, kFree = 0.27f;  // from the line ahead: still at the gun, busy elsewhere
    const uint32_t world = R32(instance + bones::kWorld);
    if (!world) return;
    auto bone = [&](uint32_t i) { return world + i * bones::kMatrixSize; };
    const M right = bones::Load(bone(kRightPalm)), palm = bones::Load(bone(kPalm));
    M back, from_palm;
    if (!bones::Inverse(right, back) || !bones::Inverse(palm, from_palm)) return;
    const M held = bones::Then(palm, back);
    const float ahead = std::clamp((kGrip.t.x - held.t.x) / kFurther, 0.0f, 1.0f);
    const float off = std::hypot(held.t.y - kGrip.t.y, held.t.z - kGrip.t.z);
    const float part = ahead * (1 - std::clamp((off - kBeside) / (kFree - kBeside), 0.0f, 1.0f));
    if (!(part > 0)) return;  // also bones that are not numbers
    const M moved = bones::Then(from_palm, bones::Then(bones::Between(held, kGrip, part), right));
    MoveLeftHand(instance, moved, part);
}

void game::FreeWeaponModels(X86Context& ctx) {
    for (GadgetBody* body : kBodies) body->Free(ctx);
    for (Charge& c : g_charges) c = {};
    g_floors.clear();
    ForgetMp9Changes();
    FreeMedicBox(ctx);
    FreeKeypadModels(ctx);
}

void game::ForgetWeaponBuffers() {
    for (GadgetBody* body : kBodies) body->ForgetBuffers();
    ForgetMedicBuffers();
    ForgetKeypadBuffers();
}

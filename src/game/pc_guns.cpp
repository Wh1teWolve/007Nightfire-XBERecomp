#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "common/save_keep.h"
#include "common/resources.h"
#include "core/log.h"
#include "d3d/surfaces.h"
#include "game/auto_switch.h"
#include "game/bones.h"
#include "game/knife.h"
#include "game/pc_content.h"
#include "game/pc_guns.h"
#include "game/pc_model.h"
#include "game/scope_pictures.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The PC version's guns in first person. A console weapon lends its record and the game runs its figure as ever; the
// figure's gun parts are not drawn, and the PC's gun is drawn where the figure stands. The figure's arms, which are the
// character's own, are put on the bones of the PC's hands; a file that doesn't say how has the PC's hands drawn instead.
// Which PC animation shows, and how far in, follows the console animation the figure plays, so reloads, weapon changes
// and shots keep the game's own timing. The mesh is skinned here each draw, into the next of a ring of vertex copies:
// the renderer reads the vertices after the draw is recorded.
// The FAMAS comes from the console's own disc, where it is only a gun on a stand. It is drawn part by part in place of
// the AIMS-20, which holds its magazine behind the grip as well, so its arms and animations are the console's.
namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;
using pcmodel::Layout;
using pcmodel::Model;
using pcmodel::Reader;
using pcmodel::Word;

constexpr uint32_t kPlayers = 0x1F6654;  // the players' objects, 4
constexpr uint32_t kPlayerCharacter = 0xB8;
constexpr uint32_t kPlayerController = 0xBC;
constexpr uint32_t kWeaponInHand = 0x52;     // signed byte, in the character
constexpr uint32_t kControllerHand = 0x778;  // the first-person figure
constexpr uint32_t kRounds = 0x15C;          // in the controller, by weapon: the clip's rounds a word
constexpr uint32_t kRoundsSize = 12;
constexpr uint32_t kObjectMatrix = 0x70;     // left, up, forward, position, 16 bytes apart
constexpr uint32_t kMatrixSize = 0x40;

// a figure's animation state, at +0x7C of its +0xB8
constexpr uint32_t kFigure = 0xB8;
constexpr uint32_t kFigureAnimation = 0x7C;
constexpr uint32_t kFigureRig = 0x74;
constexpr uint32_t kFigureParts = 0xA0;   // the objects it carries: the console gun
constexpr uint32_t kRigPartCount = 0x29;  // byte
constexpr uint32_t kAnimationId = 0x70;
constexpr uint32_t kAnimationFrame = 0x8C;  // float, from 1
constexpr uint32_t kAnimationSpeed = 0x94;  // float, in 60 frames a second
constexpr uint32_t kAnimationFrames = 0xAC;

// the figure's instance (bones.h): its arms are one mesh, a character's, which every weapon's skeleton starts with
constexpr uint32_t kInstance = 0x58;        // in the +0xB8
constexpr uint32_t kArmsMesh = 0x30;        // in the instance, the character's
constexpr uint32_t kSkeletons = 0x1D7578;
constexpr uint32_t kModelSkeleton = 0x2C;   // byte, in the model
constexpr uint32_t kSkeletonBones = 2;      // byte
constexpr uint32_t kArmBones = 37;          // the root, then 18 a side: upper arm, forearm, hand, the fingers
constexpr uint32_t kArmSide = 18;
constexpr uint32_t kLeftForearm = 2;
constexpr uint32_t kLeftSleeve = 37;        // after them, in every weapon's
constexpr uint32_t kModelRest = 0x24;       // in the model: a matrix a bone, its place the other way round
constexpr uint32_t kSkinMade = 8;           // in bones::kMade

constexpr uint32_t kGameState = 0x1F662C;
constexpr uint32_t kPaused = 0x29;  // byte

constexpr uint32_t kRecords = 0x18CFA0;
constexpr uint32_t kRecordSize = 0x10C;

constexpr uint32_t kRecordWorldMesh = 0x80;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kFindResource = 0x6B610;  // (id), what it is loaded as or 0
constexpr uint32_t kFirstText = 0x1000820;   // past the game's texts and the fighters': a name and a short one each
constexpr uint32_t kTableSize = 0x800;

constexpr uint32_t kMeshes = 0x2A0E68;
constexpr uint32_t kTextures = 0x2ABE80;
constexpr uint32_t kVertexBuffers = 0x2DECEC;    // 0x24 apart, the data's address at +4
constexpr uint32_t kDrawMesh = 0xDDE50;

using pcmodel::kVertexSize;
constexpr uint32_t kCopies = 24;      // of the vertices: four players' draws over the frames the renderer may be behind

enum Role {
    kIdle, kIdle2, kIdle3, kFire, kReload, kReloadEmpty, kDraw, kHolster,
    kSpinUp, kSpinDown, kSpin,  // the minigun's barrels
    kRoles
};

struct Bone {
    float m[3][4];
};

// a bone of the console's first-person arms: the PC bone it goes with, and what takes a point from its joint to where
// that bone has it at rest
struct ArmBone {
    uint32_t bone;
    Bone fit;
};

struct Sequence {
    uint32_t frames = 0;
    float rate = 0;
    std::vector<Bone> bones;  // a frame's together
};

struct SkinVertex {
    float at[3], normal[3], weight[4];
};

// what is the PC weapon's own in the record of the console weapon that lends itself
struct Traits {
    uint32_t like;  // the record it starts as: another mode of the same weapon may fit better
    const char* name;
    const char* brief;
    uint32_t mode;    // the text under the rounds
    float damage;
    float spread;
    uint32_t burst;
    uint16_t clip;
    uint32_t sound;
    uint32_t pause;  // between shots, in 60ths of a second; 0 as the console weapon's
    bool silenced = false;
    float reload = 0;  // seconds, 0 for the console weapon's
    float burst_spread = 0;  // of its second mode, three rounds at a time; 0 without one
};

// from where the PC has a gun before the eyes to where the console's are: further aside, its muzzle turned in
struct Placing {
    float yaw, pitch;  // degrees, to the left and up, about the eyes
    float move[3];     // then left, up, forward
};

struct Gun {
    const wchar_t* file;
    uint32_t lender;  // the console weapon that lends itself in the multiplayer set, and its place there
    Traits traits;
    Placing placing;
    bool spins = false;
    bool dark = false;    // its pictures are too dark beside the console's guns
    float idle = 1;       // how much of its idle movement is kept
    bool in_parts = false;  // what it has in hand stands in for parts of the console's
    float world_size = 1;   // its figure in others' hands and on the ground is drawn this much of the file's
    float world_shift[3] = {};  // and moved by this, in the console figure's own measure
    uint32_t record = 0;  // the weapon it is now, 0 while not in play
    float stand[3] = {};  // where its figure stands from the eyes, at rest
    bool read = false, good = false;
    Model held, world;  // in the player's hands, and in others' or on the ground
    Model magazine;     // of one in parts, whose gun in hand is without it
    Model slide;        // and its cocking handle, the last group of the gun in hand as well; none in an older file
    std::vector<SkinVertex> vertices;
    std::vector<uint8_t> vertex_bones;  // 4 each
    struct Point {
        uint32_t bone;
        float at[3];
    } muzzle{}, shells{};  // where the flash and the spent shells come from, at rest
    uint32_t bones = 0;
    Sequence sequences[kRoles];
    std::vector<ArmBone> arms;  // the console arms' bones, in their order; none if the file hasn't them
    uint32_t own_groups = 0;    // of the mesh in hand: the gun's, with the PC's sleeves and hands after them
    uint32_t copy = 0;
    uint32_t world_mesh = 0;  // the number of the console mesh its own stands in for
};

constexpr uint32_t kAuto = 0x5000006;  // text
constexpr uint32_t kUntilReleased = 0x3E7;
constexpr float kMinigunReload = 6;  // s, not 2.5; its sound is made for that
Gun g_guns[] = {
    {L"p90.pcg", 0x14, {0x15, "P90", "P90", kAuto, 3.5f, 12.0f, kUntilReleased, 50, 0x427, 4},
     {3, 1, {-0.03f, -0.01f, 0.03f}}, false, true, 0.2f, false, 0.8f, {0, -0.055f, 0}},
    {L"mp9s.pcg", 0x12, {0x12, "Ruger MP9 Silenced", "Ruger MP9 Silenced", kAuto, 2.0f, 10.0f, kUntilReleased, 32, 0x426, 5, true},
     {1, -1, {-0.12f, 0.02f, -0.01f}}, false, false, 1, false, 0.8f},
    {L"minigun.pcg", 0x19, {0x19, "Minigun", "Minigun", kAuto, 3.5f, 24.0f, kUntilReleased, 100, 0x430, 3, false, kMinigunReload},
     {4, 1, {-0.05f, -0.02f, 0}}, true, false, 1, false, 1, {0, 0.07f, 0}},
    {L"famas.pcg", 0x16, {0x19, "FAMAS", "FAMAS", kAuto, 4.0f, 10.0f, kUntilReleased, 25, 0x422, 4, false, 0, 6.0f},
     {}, false, false, 1, true},
};
constexpr size_t kGuns = std::size(g_guns);
static_assert(kGuns == game::kPcGuns);
// for a gun whose own lender is in the match as itself: loaded in every match, and enough for any set and Gun Game
constexpr uint32_t kOtherLenders[] = {0x16, 0x0E, 0x10, 0x1C, 0x14, 0x12, 0x1E, 0x24};
// the FAMAS needs one with a second mode right after it
constexpr uint32_t kTwoModeLenders[] = {0x16, 0x0E, 0x1C, 0x12, 0x14, 0x1E};

// The guns in the missions: each a weapon of its own beside the console's, in a record the game never hands out there. It
// lends the figure, animations and ammunition of a gun the level has loaded.
struct Lender {
    uint32_t weapon;
    uint32_t mesh;  // the weapon whose mesh the level has for it
};
constexpr Lender kP90Lenders[] = {{0x15, 0x15}, {0x15, 0x14}, {0x12, 0x12}, {0x16, 0x16}, {0x19, 0x19}};
constexpr Lender kMacLenders[] = {{0x12, 0x12}};
constexpr Lender kMinigunLenders[] = {{0x15, 0x15}, {0x15, 0x14}};
constexpr Lender kFamasLenders[] = {{0x19, 0x19}};  // held as the AIMS-20 (mission_hands.h)
// the levels one lies in, and those after them where the player may still have it
constexpr uint32_t kDoubleCross[] = {0x07000001, 0x07000002, 0x07000003, 0x07000004};
constexpr uint32_t kCountdown[] = {0x07000016};
constexpr uint32_t kPhoenixFire[] = {0x07000012, 0x0700004A, 0x07000013};
constexpr uint8_t k9mm = 2, kRifle = 5;  // kinds of ammunition
struct Mission {
    uint32_t record;
    std::span<const Lender> lenders;
    std::span<const uint32_t> levels;  // none: wherever it can be
    uint8_t ammo;  // the P90's: whose rounds in the corner of the screen are enough for its clip
} constexpr kMissions[] = {
    {0x44, kP90Lenders, {}, k9mm},  // a second Korsakov K5
    {0x46, kMacLenders, kDoubleCross, k9mm},
    {0x46, kMinigunLenders, kCountdown, kRifle},  // never in a level with the MAC-10
    {0x22, kFamasLenders, kPhoenixFire, kRifle},  // a sniper rifle's two, which Phoenix Fire hasn't
};
static_assert(std::size(kMissions) == kGuns);
constexpr size_t kP90 = 0;
constexpr uint32_t kMissionMesh = 0x02000FF0;  // the first gun's resource, and the others' after it
constexpr uint32_t kMissionSlot = 0x7F0;       // and their slots of the mesh table, far past a level's
constexpr uint32_t kResourceSize = 0x60;
struct InMission {
    uint32_t lender = 0;    // 0 while it is not in the level
    uint32_t resource = 0;  // the lender's mesh resource, with our mesh
} g_mission[kGuns];
uint32_t g_rounds = 0;       // the P90's sheet of rounds, once it was in hand in the level
uint32_t g_game_rounds = 0;  // the one it is made from

// what a player's hands show
struct Hands {
    const Gun* gun = nullptr;
    Role role = kIdle;
    std::vector<Bone> pose, from;
    float since = 0;  // seconds in this animation
    float part = 0;   // of the figure's done
    float spin = 0;   // the minigun's barrels, 1 at full speed
    bool trigger = false;
    int rounds = 0;  // in the clip
    std::chrono::steady_clock::time_point last;
};
Hands g_hands[4];

bool g_active = false;  // in the match
bool InPlay() { return g_active || game::MissionGuns(); }

struct Drawing {
    Gun* gun = nullptr;
    uint32_t figure = 0, player = 0;
    bool drawn = false, inside = false;
    bool arms = false;  // the figure's own arms are drawn, on the PC's bones
} g_drawing;

void Place(const Placing& p, Bone& bone) {
    constexpr float kDegrees = 57.29578f;
    float cy = std::cos(p.yaw / kDegrees), sy = std::sin(p.yaw / kDegrees);
    float cp = std::cos(p.pitch / kDegrees), sp = std::sin(p.pitch / kDegrees);
    const float turn[3][3] = {{cy, -sy * sp, sy * cp}, {0, cp, sp}, {-sy, -cy * sp, cy * cp}};
    const Bone own = bone;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++)
            bone.m[r][c] = turn[r][0] * own.m[0][c] + turn[r][1] * own.m[1][c] + turn[r][2] * own.m[2][c] +
                           (c == 3 ? p.move[r] : 0);
}

// DXT1 pictures made lighter, the dark most of all, but for a red light
void Lighten(std::vector<uint8_t>& dxt) {
    constexpr float kLift = 1.0f;
    auto lighter = [](uint16_t c) {
        float v[3] = {float(c >> 11) / 31, float(c >> 5 & 63) / 63, float(c & 31) / 31};
        float red = std::clamp((v[0] - std::max(v[1], v[2]) - 0.12f) * 3, 0.0f, 1.0f);
        for (float& x : v) x = std::min(x * (1 + kLift * (1 - x) * (1 - x) * (1 - red)), 1.0f);
        return uint16_t(std::lround(v[0] * 31) << 11 | std::lround(v[1] * 63) << 5 | std::lround(v[2] * 31));
    };
    for (size_t at = 0; at + 8 <= dxt.size(); at += 8) {
        uint16_t c[2];
        uint32_t texels;
        std::memcpy(c, &dxt[at], 4), std::memcpy(&texels, &dxt[at + 4], 4);
        bool four = c[0] > c[1];  // colours between the two, or three and a clear one
        c[0] = lighter(c[0]), c[1] = lighter(c[1]);
        if (four && c[0] == c[1]) texels = 0;
        if (four != (c[0] > c[1]) && c[0] != c[1]) {
            std::swap(c[0], c[1]);
            // the first two trade places, and with four the two between them as well
            texels ^= four ? 0x55555555 : ~(texels >> 1) & 0x55555555;
        }
        std::memcpy(&dxt[at], c, 4), std::memcpy(&dxt[at + 4], &texels, 4);
    }
}

// how much of it is strong red
size_t Reds(const std::vector<uint8_t>& dxt) {
    size_t reds = 0;
    for (size_t at = 0; at + 8 <= dxt.size(); at += 8) {
        uint16_t c;
        std::memcpy(&c, &dxt[at], 2);
        reds += (c >> 11) > 18 && (c >> 11) > 2 * std::max(c >> 6 & 31, c & 31);
    }
    return reds;
}

// "PCG3"; the model in hand; its vertices' count, places at rest and weights, and bones; the bone and place of the
// muzzle and of the spent shells; the bone count, the animation count and each: frames, frames a second, every bone's
// matrix by frame, from the place at rest; the model for others' hands and the ground. Then, if it has them, "ARMS", how
// many of the first model's groups are the gun, and the console arms' bones. One in parts has only its models: the gun
// in hand without its magazine, the magazine, the whole and, by itself, the cocking handle.
void Read(Gun& gun) {
    gun.read = true;
    std::ifstream in(game::Resource("xray") / gun.file, std::ios::binary);
    if (!in) return;
    Reader r;
    r.b.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    if (r.Word() != 0x33474350) return;
    if (!pcmodel::ReadModel(r, gun.held)) return;
    if (gun.in_parts) {
        gun.good = pcmodel::ReadModel(r, gun.magazine) && pcmodel::ReadModel(r, gun.world);
        if (gun.good) {
            const pcmodel::Texture& body = gun.held.textures.front();  // the file has it first
            gpu::surfaces::Add(gpu::surfaces::Kind::SteelHeldFamas, body.width, body.height, body.dxt.data());
            if (r.p < r.b.size() && !pcmodel::ReadModel(r, gun.slide)) gun.slide = {};
            if (size_t count = gun.held.textures.size(); !gun.slide.textures.empty() && count > 1) {
                const pcmodel::Texture& sight = gun.held.textures[count - 2];  // before the cocking handle's, the last
                gpu::surfaces::Add(gpu::surfaces::Kind::SteelSight, sight.width, sight.height, sight.dxt.data());
            }
        }
        LOGR("pc guns: %ls %s", gun.file, gun.good ? "read" : "is not a gun for this version");
        return;
    }
    uint32_t count = r.Word();
    r.Many(gun.vertices, count);
    r.Many(gun.vertex_bones, size_t(count) * 4);
    r.Take(&gun.muzzle, sizeof gun.muzzle);
    r.Take(&gun.shells, sizeof gun.shells);
    gun.bones = r.Word();
    uint32_t sequences = r.Word();
    bool whole = sequences == kRoles;
    for (uint32_t q = 0; r.ok && whole && q < kRoles; q++) {
        Sequence& seq = gun.sequences[q];
        seq.frames = r.Word();
        r.Take(&seq.rate, 4);
        r.Many(seq.bones, size_t(seq.frames) * gun.bones);
        whole = seq.frames > 1;
        for (Bone& bone : seq.bones) Place(gun.placing, bone);
        if (q > kIdle3 || gun.idle == 1) continue;
        for (size_t i = gun.bones; i < seq.bones.size(); i++)
            for (int row = 0; row < 3; row++)
                for (int c = 0; c < 4; c++) {
                    float rest = seq.bones[i % gun.bones].m[row][c], &at = seq.bones[i].m[row][c];
                    at = rest + (at - rest) * gun.idle;
                }
    }
    bool bones = gun.muzzle.bone < gun.bones && gun.shells.bone < gun.bones &&
                 std::all_of(gun.vertex_bones.begin(), gun.vertex_bones.end(), [&](uint8_t b) { return b < gun.bones; });
    gun.good = whole && bones && count == Word(gun.held, 8) && pcmodel::ReadModel(r, gun.world);
    constexpr uint32_t kArms = 0x534D5241;
    if (gun.good && r.b.size() - r.p >= 12 && r.Word() == kArms) {
        gun.own_groups = r.Word();
        r.Many(gun.arms, r.Word());
        bool fits = r.ok && gun.arms.size() == kArmBones && gun.own_groups && gun.own_groups <= Word(gun.held, 16) &&
                    std::all_of(gun.arms.begin(), gun.arms.end(), [&](const ArmBone& a) { return a.bone < gun.bones; });
        if (!fits) gun.arms.clear();
    }
    if (gun.good && gun.dark) {
        // the sleeves and hands come after the gun
        size_t own = gun.own_groups ? gun.own_groups : gun.held.textures.size();
        for (size_t i = 0; i < std::min(own, gun.held.textures.size()); i++) Lighten(gun.held.textures[i].dxt);
        auto sight = std::max_element(gun.held.textures.begin(), gun.held.textures.begin() + std::min(own, gun.held.textures.size()),
                                      [](const auto& a, const auto& b) { return Reds(a.dxt) < Reds(b.dxt); });
        if (Reds(sight->dxt) && sight->dxt.size() >= size_t(sight->width) * sight->height / 2)
            gpu::surfaces::Add(gpu::surfaces::Kind::LensP90, sight->width, sight->height, sight->dxt.data());
        for (pcmodel::Texture& t : gun.world.textures) Lighten(t.dxt);
    }
    LOGR("pc guns: %ls %s", gun.file, gun.good ? "read" : "is not a gun for this version");
}

Role RoleOf(uint32_t record, uint32_t animation) {
    struct {
        uint32_t field;
        Role role;
    } const known[] = {{0xA4, kReload}, {0xB0, kFire},  {0xB4, kFire}, {0xC0, kDraw},
                       {0xC4, kHolster}, {0xC8, kIdle2}, {0xCC, kIdle3}};
    if (!animation) return kIdle;
    for (const auto& k : known)
        if (R32(record + k.field) == animation) return k.role;
    return kIdle;
}

void Pose(const Gun& gun, const Sequence& seq, float part, std::vector<Bone>& out) {
    float at = std::clamp(part, 0.0f, 1.0f) * float(seq.frames - 1);
    uint32_t a = uint32_t(at), b = std::min(a + 1, seq.frames - 1);
    float w = at - float(a);
    out.resize(gun.bones);
    const Bone *pa = &seq.bones[size_t(a) * gun.bones], *pb = &seq.bones[size_t(b) * gun.bones];
    for (uint32_t i = 0; i < gun.bones; i++)
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 4; c++) out[i].m[r][c] = pa[i].m[r][c] * (1 - w) + pb[i].m[r][c] * w;
}

constexpr float kSpinUpTime = game::kSpinUpSeconds;
constexpr float kSpinDownTime = 1.17f;
constexpr float kBlend = 0.12f;  // seconds from one animation to the next

// the hands as the figure's animation has them now
void Follow(Hands& hands, const Gun& gun, uint32_t record, uint32_t figure, int rounds) {
    uint32_t body = R32(figure + kFigure), animation = body ? R32(body + kFigureAnimation) : 0;
    Role role = animation ? RoleOf(record, R32(animation + kAnimationId)) : kIdle;
    float part = 0;
    if (animation) {
        float frames = float(G<uint16_t>(animation + kAnimationFrames));
        if (frames > 1) part = (G<float>(animation + kAnimationFrame) - 1) / (frames - 1);
    }
    // the console figure is still when idle; the PC's breathes, by a clock that stops with the game
    auto now = std::chrono::steady_clock::now();
    float step = std::min(std::chrono::duration<float>(now - hands.last).count(), 0.1f);
    hands.last = now;
    uint32_t state = R32(kGameState);
    if (!state || !G<uint8_t>(state + kPaused)) hands.since += step;
    hands.rounds = rounds;
    if (gun.spins) {
        bool running = !state || !G<uint8_t>(state + kPaused);
        bool turns = hands.trigger && rounds > 0 && (role <= kFire || role > kHolster);
        if (running) hands.spin = std::clamp(hands.spin + (turns ? step / kSpinUpTime : -step / kSpinDownTime), 0.0f, 1.0f);
        if (role == kReload || role == kDraw || role == kHolster) hands.spin = 0;
        if (role <= kFire && hands.spin > 0) role = hands.spin == 1 ? kFire : turns ? kSpinUp : kSpinDown;
    }
    // a reload from an empty clip works the bolt too
    if (role == kReload && (hands.role == kReload || hands.role == kReloadEmpty)) role = hands.role;
    else if (role == kReload && rounds == 0) role = kReloadEmpty;
    if (hands.gun != &gun) {
        hands.from.clear();
        hands.gun = &gun;
        hands.role = role;
        hands.since = 0;
    } else if (hands.role != role) {
        hands.from = role == kFire || role == kDraw ? std::vector<Bone>{} : hands.pose;
        hands.role = role;
        hands.since = 0;
    }
    // a shot while the last still plays starts over, and goes at the PC's own pace
    if (role == kFire && part < hands.part && !gun.spins) hands.since = 0;
    hands.part = part;
    if (role == kFire) part = hands.since * gun.sequences[kFire].rate / float(gun.sequences[kFire].frames - 1);
    if (role == kFire && gun.spins) part = std::fmod(part, 1.0f);
    if (role == kSpinUp) part = hands.spin;
    if (role == kSpinDown) part = 1 - hands.spin;
    if (role == kIdle) {
        const Sequence& idle = gun.sequences[kIdle];
        part = std::fmod(hands.since * idle.rate / float(idle.frames - 1), 1.0f);
    }
    Pose(gun, gun.sequences[role], part, hands.pose);
    if (hands.from.size() != hands.pose.size() || hands.since >= kBlend) return;
    float w = hands.since / kBlend;
    w = w * w * (3 - 2 * w);
    for (size_t i = 0; i < hands.pose.size(); i++)
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 4; c++)
                hands.pose[i].m[r][c] = hands.from[i].m[r][c] * (1 - w) + hands.pose[i].m[r][c] * w;
}

uint32_t PackNormal(const float n[3]) {
    float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    float s = l > 1e-6f ? 1 / l : 0;
    auto part = [&](float v, float most) { return uint32_t(int32_t(std::lround(std::clamp(v * s, -1.0f, 1.0f) * most))); };
    return (part(n[0], 1023) & 0x7FF) | (part(n[1], 1023) & 0x7FF) << 11 | (part(n[2], 511) & 0x3FF) << 22;
}

void Skin(const Gun& gun, const std::vector<Bone>& pose, uint32_t to) {
    for (size_t i = 0; i < gun.vertices.size(); i++) {
        const SkinVertex& v = gun.vertices[i];
        float at[3] = {}, normal[3] = {};
        for (int k = 0; k < 4; k++) {
            float w = v.weight[k];
            if (w == 0) continue;
            const auto& m = pose[gun.vertex_bones[i * 4 + size_t(k)]].m;
            for (int r = 0; r < 3; r++) {
                at[r] += w * (m[r][0] * v.at[0] + m[r][1] * v.at[1] + m[r][2] * v.at[2] + m[r][3]);
                normal[r] += w * (m[r][0] * v.normal[0] + m[r][1] * v.normal[1] + m[r][2] * v.normal[2]);
            }
        }
        uint8_t* out = &G<uint8_t>(to + uint32_t(i) * kVertexSize);
        uint32_t packed = PackNormal(normal);
        std::memcpy(out, at, 12);
        std::memcpy(out + 12, &packed, 4);
    }
}

// the parts of the AIMS-20 in the player's hands, by their meshes' names: what the FAMAS has there
enum class Part { kOwn, kGun, kMagazine, kNone };
Part PartOf(uint32_t mesh) {
    constexpr uint32_t kName = 0x2C, kNameSize = 0x20;
    struct {
        std::string_view name;
        Part part;
    } constexpr kParts[] = {{"Case", Part::kGun},           {"Magazine2", Part::kMagazine}, {"Magazine", Part::kNone},
                            {"Cockinglever", Part::kNone}, {"Cockinglever1", Part::kNone}, {"Shellejector", Part::kNone}};
    const char* at = &G<char>(R32(kMeshes + mesh * 4) + kName);
    std::string_view name(at, strnlen(at, kNameSize));
    for (const auto& p : kParts)
        if (p.name == name) return p.part;
    return Part::kOwn;  // the arms and the trigger
}

uint32_t Record(uint32_t weapon) { return kRecords + weapon * kRecordSize; }

// The AIMS-20's hands take hold of a magazine further back than the FAMAS has its own, which would float before them. So
// it moves into them as it leaves the gun, and back as the next one goes in; while it is in the gun, the hand that
// reaches for it goes as much further instead.
struct HeldParts {
    bones::M gun{}, magazine{};  // as last drawn
    bones::M in_figure{};        // the gun, from its figure
    bones::M magazine_in_figure{};  // as it was before it moved into the hand
    bool seen = false;
    bones::V arm{};  // where the left arm was put
    float out = 0;               // how far the magazine has gone to the hand, 1 in it
    std::chrono::steady_clock::time_point shot;  // the last one
} g_held_parts[4];
constexpr bones::V kMagazineSeat = {-0.001f, -0.148f, -0.551f};  // in the gun's space (tools/famas)
constexpr bones::V kMagazineToHand = {0, -0.047f, -0.15f};       // in its own
constexpr float kMagazineFree = 0.3f;                            // how far from its seat it is in the hand
constexpr bones::V kMagazineGrip = {0.087f, -0.2f, -0.066f};     // the wrist of the hand that holds it, in its own space
constexpr float kMagazineReach = 0.4f;                           // how far from there the hand starts to go for it
constexpr bones::V kMuzzleShorter = {0, -0.036f, -0.186f};       // from the AIMS-20's muzzle to the FAMAS's

// The AIMS-20 is held at its front, where the FAMAS has but a thin barrel: the left arm goes back to the handguard, and
// is the AIMS-20's again once the hand has let go of it.
constexpr bones::V kLeftHandRest = {0.088f, 0.002f, 0.304f};  // in the gun's space
constexpr bones::V kLeftHandBack = {0.03f, -0.075f, -0.17f};  // and under it
constexpr float kLeftHandFree = 0.25f;  // how far from its rest it has let go
// from the wrist to the elbow: the arm comes up from below, left of the gun, and the hand turns with it in part
constexpr bones::V kLeftArmWay = {0.22f, -0.95f, 0.2f};
constexpr float kLeftHandTurns = 0.25f;

// the cocking handle goes back and forth with a shot, in the time between two of them
constexpr float kSlideBack = 0.018f, kSlideForth = 0.046f;  // seconds
constexpr bones::V kSlideWay = {0, -0.0239f, -0.160f};        // in the gun's space, along its tilted slot

bones::V Turned(const bones::M& m, const bones::V& v) { return m.r[0] * v.x + m.r[1] * v.y + m.r[2] * v.z; }

// about to draw one of them with its matrix, which may move; the magazine comes first
void FollowPart(HeldParts& held, Part part, uint32_t matrix, uint32_t figure) {
    bones::M m = bones::Load(matrix);
    if (part == Part::kGun) {
        held.gun = m;
        bones::M from_figure;
        held.seen = bones::Inverse(bones::Load(figure + kObjectMatrix), from_figure);
        if (held.seen) held.in_figure = bones::Then(m, from_figure);
        bones::V away = held.magazine.t - m.t;
        bones::V at = bones::V{bones::Dot(away, m.r[0]), bones::Dot(away, m.r[1]), bones::Dot(away, m.r[2])} - kMagazineSeat;
        float gone = std::clamp(std::sqrt(bones::Dot(at, at)) / kMagazineFree, 0.0f, 1.0f);
        held.out = gone * gone * (3 - 2 * gone);
    } else if (part == Part::kMagazine) {
        held.magazine = m;
        bones::M from_figure;
        if (bones::Inverse(bones::Load(figure + kObjectMatrix), from_figure)) held.magazine_in_figure = bones::Then(m, from_figure);
        m.t = m.t + Turned(m, kMagazineToHand * held.out);
        bones::Store(matrix, m);
    }
}

// how far back the cocking handle is, 1 at most
float SlideBack(const HeldParts& held) {
    float since = std::chrono::duration<float>(std::chrono::steady_clock::now() - held.shot).count();
    if (since < kSlideBack) return since / kSlideBack;
    return std::max(0.0f, 1 - (since - kSlideBack) / kSlideForth);
}

// the figure's left arm, as just posed, goes back along the gun
void HoldHandguard(HeldParts& held, uint32_t figure, uint32_t instance) {
    uint32_t world = R32(instance + bones::kWorld);
    if (!world || !held.seen) return;
    auto bone = [&](uint32_t i) { return world + i * bones::kMatrixSize; };
    bones::V arm = bones::Load(bone(1)).t;
    if (arm.x == held.arm.x && arm.y == held.arm.y && arm.z == held.arm.z) return;  // there already
    const bones::M gun = bones::Then(held.in_figure, bones::Load(figure + kObjectMatrix));
    bones::V away = bones::Load(bone(kLeftForearm + 1)).t - gun.t;
    bones::V at = bones::V{bones::Dot(away, gun.r[0]), bones::Dot(away, gun.r[1]), bones::Dot(away, gun.r[2])} - kLeftHandRest;
    float holds = 1 - std::clamp(bones::Length(at) / kLeftHandFree, 0.0f, 1.0f);
    holds = holds * holds * (3 - 2 * holds);
    const bones::V wrist = bones::Load(bone(kLeftForearm + 1)).t;
    const bones::M magazine = bones::Then(held.magazine_in_figure, bones::Load(figure + kObjectMatrix));
    bones::V from = wrist - magazine.t;
    bones::V to_grip = bones::V{bones::Dot(from, magazine.r[0]), bones::Dot(from, magazine.r[1]), bones::Dot(from, magazine.r[2])} - kMagazineGrip;
    float grips = 1 - std::clamp(bones::Length(to_grip) / kMagazineReach, 0.0f, 1.0f);
    grips = grips * grips * (3 - 2 * grips) * (1 - held.out);
    const bones::V by = Turned(gun, kLeftHandBack * holds) - Turned(magazine, kMagazineToHand * grips);
    const bones::V elbow = bones::Unit(bones::Load(bone(kLeftForearm)).t - wrist);
    const bones::V way = bones::Unit(Turned(gun, kLeftArmWay));
    const bones::M arm_turn = bones::TurnAbout(elbow, bones::Unit(bones::Mix(elbow, way, holds)), wrist);
    const bones::M hand_turn = bones::TurnAbout(elbow, bones::Unit(bones::Mix(elbow, way, holds * kLeftHandTurns)), wrist);
    for (uint32_t i = 1; i <= kLeftSleeve; i = i == kArmSide ? kLeftSleeve : i + 1) {
        bones::M m = bones::Then(bones::Load(bone(i)), i <= kLeftForearm || i == kLeftSleeve ? arm_turn : hand_turn);
        m.t = m.t + by;
        bones::Store(bone(i), m);
    }
    held.arm = bones::Load(bone(1)).t;
    W32(instance + bones::kMade, R32(instance + bones::kMade) & ~kSkinMade);
}

// the records lent, as they were
struct Lent {
    uint32_t record;
    std::vector<uint8_t> own;
};
std::vector<Lent> g_lent;
save::Keep g_keep{g_mission, g_rounds, g_game_rounds, g_hands, g_active, g_lent};

// what of the guns is the level's: the buffers made for them and the weapons they are
struct OfLevel {
    uint32_t record = 0, world_mesh = 0;
    struct Buffers {
        uint32_t vertex, index;
        bool tried;
    } buffers[4] = {};
};

auto ModelsOf(Gun& gun) {
    return std::array{&gun.held, &gun.magazine, &gun.world, &gun.slide};
}

const bool g_keep_guns = [] {
    save::Register(
        []() -> save::Copy {
            auto all = std::make_shared<std::array<OfLevel, std::size(g_guns)>>();
            for (size_t g = 0; g < all->size(); g++) {
                OfLevel& o = (*all)[g];
                o.record = g_guns[g].record;
                o.world_mesh = g_guns[g].world_mesh;
                auto models = ModelsOf(g_guns[g]);
                for (size_t i = 0; i < models.size(); i++)
                    o.buffers[i] = {models[i]->vertex_buffer, models[i]->index_buffer, models[i]->tried};
            }
            return all;
        },
        [](const void* kept) {
            const auto& all = *static_cast<const std::array<OfLevel, std::size(g_guns)>*>(kept);
            for (size_t g = 0; g < all.size(); g++) {
                g_guns[g].record = all[g].record;
                g_guns[g].world_mesh = all[g].world_mesh;
                auto models = ModelsOf(g_guns[g]);
                for (size_t i = 0; i < models.size(); i++) {
                    models[i]->vertex_buffer = all[g].buffers[i].vertex;
                    models[i]->index_buffer = all[g].buffers[i].index;
                    models[i]->tried = all[g].buffers[i].tried;
                }
            }
        });
    return true;
}();

void TakeBack() {
    for (const Lent& l : g_lent) std::memcpy(&G<uint8_t>(Record(l.record)), l.own.data(), kRecordSize);
    g_lent.clear();
    for (Gun& gun : g_guns) gun.record = 0;
    g_active = false;
    for (InMission& mission : g_mission) mission.lender = 0;
}

// of a record, as it is while not lent
uint32_t OwnWord(uint32_t weapon, uint32_t offset) {
    for (const Lent& l : g_lent)
        if (l.record == weapon) return *reinterpret_cast<const uint32_t*>(l.own.data() + offset);
    return R32(Record(weapon) + offset);
}

// the record becomes the PC weapon's, otherwise as the console weapon it is like
void LendRecord(Gun& gun, uint32_t record, uint32_t like) {
    const Traits& t = gun.traits;
    uint32_t r = Record(record), name = kFirstText + uint32_t(&gun - g_guns) * 2;
    const uint8_t* at = &G<uint8_t>(r);
    g_lent.push_back({record, {at, at + kRecordSize}});
    gun.record = record;
    auto own = std::ranges::find(g_lent, like, &Lent::record);
    if (own != g_lent.end()) std::memcpy(&G<uint8_t>(r), own->own.data(), kRecordSize);
    else std::memcpy(&G<uint8_t>(r), &G<uint8_t>(Record(like)), kRecordSize);
    G<uint16_t>(r) = G<uint16_t>(r + 2) = uint16_t(record);
    W32(r + 4, (R32(r + 4) & 0xFF0000) | 1);  // no other mode
    G<float>(r + 0x0C) = t.damage;
    G<float>(r + 0x24) = t.spread;
    G<uint16_t>(r + 0x28) = uint16_t(t.burst);
    W32(r + 0x30, t.mode);
    W32(r + 0x38, name);
    W32(r + 0x3C, name + 1);
    // the shot others hear: a number of ours, the game's own in a gun of two modes (pc_gun_sounds.cpp). The lender's own
    // number would be shared with that gun wherever it is in play as itself, and the sample swapped for both.
    W32(r + 0x60, gun.in_parts ? t.sound : game::kMissionShot + uint32_t(&gun - g_guns));
    W32(r + 0x68, R32(r + 0x68) & ~game::kAimsThroughScope);  // the SG552's, which none of them has
    if (t.pause) W32(r + 0x40, t.pause);
    if (t.silenced) {  // no flash, light or noise, as the console's silenced weapons have it
        W32(r + 0x48, 0);
        W32(r + 0x4C, 0);
        W32(r + 0x50, R32(r + 0x50) & 0xFF);
        W32(r + 0x54, 0);
        W32(r + 0x58, 0);
        W32(r + 0x64, 0);
        W32(r + 0x68, R32(r + 0x68) | 0x880);
    }
    G<uint16_t>(r + 0x92) = t.clip;
    constexpr uint32_t kHeldAt = 0xE0;
    for (uint32_t i = 0; i < 3; i++) gun.stand[i] = G<float>(r + kHeldAt + i * 4);
}

// and the record after it, its second mode: bursts first, then automatic. They are held as the AIMS-20, whose other mode
// loads the magazine behind the grip.
void LendModes(Gun& gun, uint32_t record) {
    constexpr uint32_t kAims = 0x1A, kAimsGrenade = 0x1B, kTwoModes = 0x16, kPlainSight = 0x16;
    constexpr uint32_t kModes = 0x04, kRounds = 0x28, kRounds2 = 0x2C, kModeName = 0x30, kOtherModes = 0x34, kZoom = 0x88;
    constexpr uint32_t kFigure = 0xA0, kReloading = 0xA4, kSpread = 0x24, kToScope = 0xB8;
    const uint32_t mesh = R32(Record(record) + kRecordWorldMesh);
    for (uint32_t mode : {0u, 1u}) {
        uint32_t r = Record(record + mode);
        LendRecord(gun, record + mode, gun.traits.like);
        G<uint16_t>(r + 2) = uint16_t(record);
        W32(r + kModes, OwnWord(kTwoModes + mode, kModes));
        std::memcpy(&G<uint8_t>(r + kFigure), &G<uint8_t>(Record(kAims) + kFigure), kRecordSize - kFigure);
        W32(r + kReloading, R32(Record(kAimsGrenade) + kReloading));
        W32(r + kZoom, OwnWord(kPlainSight, kZoom));
        W32(r + kToScope, 0);  // the AIMS-20's way up to the eye
        W32(r + kOtherModes, OwnWord(kTwoModes, kOtherModes));
        W32(r + kRecordWorldMesh, mesh);
        if (mode) continue;
        for (uint32_t field : {kRounds, kRounds2, kModeName}) W32(r + field, OwnWord(kTwoModes, field));
        G<float>(r + kSpread) = gun.traits.burst_spread;
    }
    gun.record = record;
}

// the level has the weapon's figure and its animations
bool Loaded(X86Context& ctx, uint32_t weapon) {
    for (uint32_t field : {0xA0u, 0xA4u, 0xB0u, 0xC0u, 0xC4u, 0xC8u, 0xCCu, 0xDCu})
        if (uint32_t id = R32(Record(weapon) + field); id && !kernel::CallGuest(ctx, kFindResource, {id})) return false;
    return true;
}

// the player whose first-person figure this is, 4 if none's
uint32_t PlayerOf(uint32_t figure) {
    for (uint32_t i = 0; figure && i < 4; i++) {
        uint32_t player = R32(kPlayers + i * 4);
        uint32_t controller = player ? R32(player + kPlayerController) : 0;
        if (controller && R32(controller + kControllerHand) == figure) return i;
    }
    return 4;
}

// the eyes' matrix with the figure's sway: the figure's own, moved by where it stands
uint32_t EyeMatrix(const Gun& gun, uint32_t figure) {
    static const uint32_t matrix = mem::AllocSystem(kMatrixSize);
    for (uint32_t i = 0; i < kMatrixSize; i += 4) W32(matrix + i, R32(figure + kObjectMatrix + i));
    for (uint32_t i = 0; i < 3; i++)
        for (uint32_t axis = 0; axis < 3; axis++)
            G<float>(matrix + 48 + i * 4) -= gun.stand[axis] * G<float>(matrix + axis * 16 + i * 4);
    return matrix;
}

bool HasArms(uint32_t figure) {
    uint32_t body = R32(figure + kFigure), instance = body ? body + kInstance : 0;
    uint32_t model = instance ? R32(instance + bones::kModel) : 0;
    if (!model || !R32(instance + kArmsMesh)) return false;
    uint32_t skeleton = R32(kSkeletons + G<uint8_t>(model + kModelSkeleton) * 4u);
    return skeleton && G<uint8_t>(skeleton + kSkeletonBones) > kLeftSleeve;
}

// the sounds that go with an animation's start, and stop with it
void Sound(X86Context& ctx, uint32_t player, size_t gun, Role before, Role now, uint32_t place) {
    if (before == now) return game::MoveGunSound(player, place);
    switch (now) {
        case kReload: return game::StartGunSound(ctx, player, gun, game::GunSound::kReload, place);
        case kReloadEmpty: return game::StartGunSound(ctx, player, gun, game::GunSound::kReloadEmpty, place);
        case kSpinUp: return game::StartGunSound(ctx, player, gun, game::GunSound::kSpinUp, place);
        case kSpinDown: return game::StartGunSound(ctx, player, gun, game::GunSound::kSpinDown, place);
        case kDraw:
        case kHolster: return game::StopGunSound(player);
        default: return;  // a reload's last click may outlast its animation
    }
}

// A copy of the sheet of rounds, where 36 of the 9 mm ones stand at the top and others follow: the gun's 50 need more of
// them below. Its slot in the texture table, or 0.
uint32_t MakeRounds(X86Context& ctx, uint32_t sheet) {
    constexpr uint32_t kWidth = 64, kHeight = 256, kBytes = kWidth * kHeight / 2;  // DXT1
    constexpr uint32_t kRound = kWidth * 4 / 2, kRounds = 36;                      // a row of blocks each
    constexpr uint32_t kOffWidth = 0x0C, kOffHeight = 0x10, kOffNumber = 0x54;     // in a texture's record
    constexpr uint32_t kD3DTextures = 0x2CC400, kD3DTextureSize = 0x24;            // by number
    uint32_t record = R32(kTextures + sheet * 4);
    if (!record || R32(record + kOffWidth) != kWidth || R32(record + kOffHeight) != kHeight) return 0;
    uint32_t texture = R32(kD3DTextures + R32(record + kOffNumber) * kD3DTextureSize);
    if (!texture) return 0;
    const uint8_t* from = &G<uint8_t>(mem::VirtualFromPhysical(R32(texture + 4)));
    std::vector<uint8_t> dxt(from, from + kBytes);
    std::copy_n(from, kBytes - kRounds * kRound, dxt.begin() + kRounds * kRound);
    // the smaller levels a picture here comes with: every other block of the one before
    uint32_t last = 0;
    for (uint32_t w = kWidth / 8, h = kHeight / 8; w; w /= 2, h /= 2) {
        uint32_t level = uint32_t(dxt.size());
        dxt.resize(level + w * h * 8);
        for (uint32_t y = 0; y < h; y++)
            for (uint32_t x = 0; x < w; x++)
                std::memcpy(&dxt[level + (y * w + x) * 8], &dxt[last + (y * 2 * w * 2 + x * 2) * 8], 8);
        last = level;
    }
    return game::MakePictureSlot(ctx, kWidth, kHeight, dxt, record);
}

}  // namespace

namespace {

bool IsPartOf(uint32_t object, uint32_t figure) {
    uint32_t body = figure ? R32(figure + kFigure) : 0;
    uint32_t rig = body ? R32(body + kFigureRig) : 0, parts = rig ? R32(body + kFigureParts) : 0;
    uint32_t count = parts ? G<uint8_t>(rig + kRigPartCount) : 0;
    for (uint32_t k = 0; k < count; k++)
        if (R32(parts + k * 4) == object) return true;
    return false;
}

}  // namespace

bool game::HidesPart(uint32_t object) {
    if (!object) return false;
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t player = R32(kPlayers + i * 4);
        uint32_t controller = player ? R32(player + kPlayerController) : 0;
        if (controller && g_hands[i].gun && IsPartOf(object, R32(controller + kControllerHand))) return true;
    }
    return false;
}

void game::BeginHeldPart(X86Context& ctx, uint32_t object) {
    g_drawing = {};
    if (!object || !InPlay()) return;
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t player = R32(kPlayers + i * 4), controller = player ? R32(player + kPlayerController) : 0;
        uint32_t character = controller ? R32(player + kPlayerCharacter) : 0;
        int weapon = character ? G<int8_t>(character + kWeaponInHand) : 0;
        int at = weapon > 0 ? PcGunAt(uint32_t(weapon)) : -1;
        if (at < 0 || !g_guns[at].in_parts || !IsPartOf(object, R32(controller + kControllerHand))) continue;
        Gun& gun = g_guns[at];
        if (pcmodel::Build(ctx, gun.held, 1) && pcmodel::Build(ctx, gun.magazine, 1))
            g_drawing = {&gun, R32(controller + kControllerHand), i};
        return;
    }
}

void game::BeginHeldGun(X86Context& ctx, uint32_t object) {
    g_drawing = {};
    uint32_t i = PlayerOf(object);
    if (i == 4) return;
    uint32_t player = R32(kPlayers + i * 4), controller = R32(player + kPlayerController);
    int weapon = G<int8_t>(R32(player + kPlayerCharacter) + kWeaponInHand);
    for (Gun& gun : g_guns) {
        if (weapon <= 0 || PcGunAt(uint32_t(weapon)) != int(&gun - g_guns)) continue;
        if (gun.in_parts) {  // its parts draw by themselves
            g_drawing = {&gun, object, i, false, false, HasArms(object)};
            break;
        }
        if (!pcmodel::Build(ctx, gun.held, kCopies)) return;
        Role before = g_hands[i].gun == &gun ? g_hands[i].role : kIdle;
        Follow(g_hands[i], gun, Record(gun.record), object,
               G<int16_t>(controller + kRounds + gun.record * kRoundsSize));
        Sound(ctx, i, size_t(&gun - g_guns), before, g_hands[i].role, object + kObjectMatrix + 48);
        g_drawing = {&gun, object, i, false, false, !gun.arms.empty() && HasArms(object)};
        return;
    }
    if (g_hands[i].gun) StopGunSound(i);
    g_hands[i].gun = nullptr;
}

bool game::PcGunsInPlay() { return g_active; }

int game::PcGunAt(uint32_t record) {
    for (size_t g = 0; record && g < kGuns; g++)
        if (g_guns[g].record == record || (g_guns[g].in_parts && g_guns[g].record && g_guns[g].record + 1 == record))
            return int(g);
    return -1;
}

bool game::IsFamas(int record) { return record > 0 && PcGunAt(uint32_t(record)) == int(kFamas); }

bool game::PcGunInPlay(size_t gun) { return g_guns[gun].record != 0; }

uint32_t game::PcGunRecord(size_t gun) { return gun < kGuns ? g_guns[gun].record : 0; }

void game::SlowPcGunReload(uint32_t player) {
    constexpr uint32_t kHandState = 0xD0, kRecordReload = 0xA4;
    uint32_t character = player ? R32(player + kPlayerCharacter) : 0;
    uint32_t controller = player ? R32(player + kPlayerController) : 0;
    uint32_t figure = controller ? R32(controller + kControllerHand) : 0;
    if (!character || !figure || G<int16_t>(figure + kHandState) != kHandLoading) return;
    int record = G<int8_t>(character + kWeaponInHand);
    int gun = record > 0 ? PcGunAt(uint32_t(record)) : -1;
    if (gun < 0 || g_guns[gun].traits.reload == 0) return;
    uint32_t body = R32(figure + kFigure), animation = body ? R32(body + kFigureAnimation) : 0;
    if (!animation || R32(animation + kAnimationId) != R32(Record(uint32_t(record)) + kRecordReload)) return;
    G<float>(animation + kAnimationSpeed) = float(G<uint16_t>(animation + kAnimationFrames)) / 60 / g_guns[gun].traits.reload;
}

bool game::FamasAt(uint32_t place) {
    if (!g_guns[kFamas].record || !place) return false;
    float nearest = 1e9f;
    bool famas = false;
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t player = R32(kPlayers + i * 4), controller = player ? R32(player + kPlayerController) : 0;
        uint32_t figure = controller ? R32(controller + kControllerHand) : 0;
        if (!figure) continue;
        float away = 0;
        for (uint32_t k = 0; k < 12; k += 4) away += std::abs(G<float>(figure + kObjectMatrix + 48 + k) - G<float>(place + k));
        if (away >= nearest) continue;
        nearest = away;
        int weapon = G<int8_t>(R32(player + kPlayerCharacter) + kWeaponInHand);
        famas = weapon > 0 && PcGunAt(uint32_t(weapon)) == int(kFamas);
    }
    return famas;
}

int game::PcGunChanging(bool up) {
    constexpr uint32_t kChange = 0xD0;  // word, in the first-person figure
    constexpr int kGoingDown = 2, kComingUp = 4;
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t player = R32(kPlayers + i * 4);
        uint32_t controller = player ? R32(player + kPlayerController) : 0;
        uint32_t figure = controller ? R32(controller + kControllerHand) : 0;
        if (!figure || G<int16_t>(figure + kChange) != (up ? kComingUp : kGoingDown)) continue;
        int weapon = G<int8_t>(R32(player + kPlayerCharacter) + kWeaponInHand);
        for (size_t g = 0; g < kGuns; g++)
            if (weapon > 0 && uint32_t(weapon) == g_guns[g].record && !g_guns[g].in_parts) return int(g);
    }
    return -1;
}

void game::PlaceGunPoint(uint32_t object, uint32_t point, uint32_t position, uint32_t matrix) {
    constexpr uint32_t kShells = 2;  // 0 and 4 are muzzles
    constexpr float kFlashAway = 1.6f;  // the PC's guns are shorter: as far as the console's, or the flash looks too big
    uint32_t i = point <= 4 ? PlayerOf(object) : 4;
    if (i == 4) return;
    uint32_t player = R32(kPlayers + i * 4), character = player ? R32(player + kPlayerCharacter) : 0;
    int weapon = character ? G<int8_t>(character + kWeaponInHand) : 0, at_hand = weapon > 0 ? PcGunAt(uint32_t(weapon)) : -1;
    if (at_hand >= 0 && g_guns[at_hand].in_parts) {
        if (point == kShells) return;
        bones::V by = Turned(g_held_parts[i].gun, kMuzzleShorter);
        for (uint32_t to : {position, matrix ? matrix + 48 : 0}) {
            if (!to) continue;
            G<float>(to) += by.x, G<float>(to + 4) += by.y, G<float>(to + 8) += by.z;
        }
        return;
    }
    if (!g_hands[i].gun || g_hands[i].pose.empty()) return;
    const Gun& gun = *g_hands[i].gun;
    const Gun::Point& p = point == kShells ? gun.shells : gun.muzzle;
    const auto& m = g_hands[i].pose[p.bone].m;
    uint32_t eyes = EyeMatrix(gun, object);
    float local[3], at[3];
    for (int r = 0; r < 3; r++) local[r] = m[r][0] * p.at[0] + m[r][1] * p.at[1] + m[r][2] * p.at[2] + m[r][3];
    if (point != kShells)
        for (float& v : local) v *= kFlashAway;  // on the same line from the eyes
    for (uint32_t k = 0; k < 3; k++) {
        at[k] = G<float>(eyes + 48 + k * 4);
        for (uint32_t axis = 0; axis < 3; axis++) at[k] += local[axis] * G<float>(eyes + axis * 16 + k * 4);
    }
    for (uint32_t k = 0; k < 3; k++) G<float>(position + k * 4) = at[k];
    if (!matrix) return;
    for (uint32_t k = 0; k < 3; k++) G<float>(matrix + 48 + k * 4) = at[k];
}

void game::PcGunShot(uint32_t shooter) {
    for (uint32_t i = 0; shooter && i < 4; i++)
        if (R32(kPlayers + i * 4) == shooter) g_held_parts[i].shot = std::chrono::steady_clock::now();
}

bool game::PosesHeldArms(uint32_t object) { return g_drawing.arms && g_drawing.figure == object; }

void game::PoseHeldArms(uint32_t instance) {
    const Gun& gun = *g_drawing.gun;
    if (gun.in_parts) return HoldHandguard(g_held_parts[g_drawing.player], g_drawing.figure, instance);
    const std::vector<Bone>& pose = g_hands[g_drawing.player].pose;
    const bones::M eyes = bones::Load(EyeMatrix(gun, g_drawing.figure));
    uint32_t world = R32(instance + bones::kWorld);
    if (!world || pose.size() != gun.bones) return;
    auto columns = [](const Bone& b) {
        auto column = [&](int c) { return bones::V{b.m[0][c], b.m[1][c], b.m[2][c]}; };
        return bones::M{{column(0), column(1), column(2)}, column(3)};
    };
    std::array<bones::M, kArmBones> placed;
    for (uint32_t i = 0; i < kArmBones; i++)
        placed[i] = bones::Then(bones::Then(columns(gun.arms[i].fit), columns(pose[gun.arms[i].bone])), eyes);
    // the PC's sleeves stay as they are while the hands turn in them, which would wring a wrist: the arm turns as well,
    // about its length, the bones' z
    for (uint32_t side : {0u, kArmSide}) {
        const bones::M fore = placed[side + 2], &hand = placed[side + 3];
        auto along = [&](int f, int h) { return bones::Dot(bones::Unit(fore.r[f]), bones::Unit(hand.r[h])); };
        float turn = std::atan2(along(1, 0) - along(0, 1), along(0, 0) + along(1, 1));
        float c = std::cos(turn), n = std::sin(turn);
        for (uint32_t bone : {side + 1, side + 2}) {
            const bones::V x = placed[bone].r[0], y = placed[bone].r[1];
            placed[bone].r[0] = x * c + y * n;
            placed[bone].r[1] = y * c - x * n;
        }
    }
    for (uint32_t i = 0; i < kArmBones; i++) bones::Store(world + i * bones::kMatrixSize, placed[i]);
    // Bond's left sleeve in the missions is partly on a bone of its own, hinged far to the side of the forearm
    uint32_t rest = R32(R32(instance + bones::kModel) + kModelRest);
    bones::M sleeve = placed[kLeftForearm];
    bones::V at = bones::Load(rest + kLeftForearm * bones::kMatrixSize).t -
                  bones::Load(rest + kLeftSleeve * bones::kMatrixSize).t;
    sleeve.t = sleeve.t + sleeve.r[0] * at.x + sleeve.r[1] * at.y + sleeve.r[2] * at.z;
    bones::Store(world + kLeftSleeve * bones::kMatrixSize, sleeve);
    W32(instance + bones::kMade, R32(instance + bones::kMade) & ~kSkinMade);
}

void game::EndHeldGun() { g_drawing = {}; }

bool game::DrawHeldGun(X86Context& ctx, uint32_t item, uint32_t matrix) {
    if (!g_drawing.gun || g_drawing.inside) return false;
    uint32_t mesh = item ? R32(item + 4) : 0;
    if (g_drawing.gun->in_parts) {
        Part part = mesh && R32(kMeshes + mesh * 4) ? PartOf(mesh) : Part::kOwn;
        if (part == Part::kOwn || part == Part::kNone) return part == Part::kNone;
        uint32_t own = R32(kMeshes + mesh * 4);
        Gun& gun = *g_drawing.gun;
        HeldParts& held = g_held_parts[g_drawing.player];
        bool slides = part == Part::kGun && !gun.slide.mesh.empty() && pcmodel::Build(ctx, gun.slide, 1);
        if (part == Part::kGun) W32(gun.held.data + 0x10, Layout(gun.held).groups - slides);
        W32(kMeshes + mesh * 4, part == Part::kGun ? gun.held.data : gun.magazine.data);
        const bones::M before = bones::Load(matrix);
        FollowPart(held, part, matrix, g_drawing.figure);
        g_drawing.inside = true;
        kernel::CallGuest(ctx, kDrawMesh, {item, matrix, 0});
        if (slides) {
            bones::M m = before;
            m.t = m.t + Turned(m, kSlideWay * SlideBack(held));
            bones::Store(matrix, m);
            W32(kMeshes + mesh * 4, gun.slide.data);
            kernel::CallGuest(ctx, kDrawMesh, {item, matrix, 0});
        }
        g_drawing.inside = false;
        bones::Store(matrix, before);
        W32(kMeshes + mesh * 4, own);
        return true;
    }
    if (g_drawing.drawn || !mesh) return !g_drawing.arms;
    g_drawing.drawn = true;
    Gun& gun = *g_drawing.gun;
    Layout l(gun.held);
    gun.copy = (gun.copy + 1) % kCopies;
    uint32_t vertices = gun.held.data + l.copies_at + gun.copy * l.copy_size;
    Skin(gun, g_hands[g_drawing.player].pose, vertices);
    W32(kVertexBuffers + gun.held.vertex_buffer * 0x24 + 4, vertices);
    uint32_t own = R32(kMeshes + mesh * 4);
    W32(kMeshes + mesh * 4, gun.held.data);
    W32(gun.held.data + 0x10, g_drawing.arms ? gun.own_groups : l.groups);
    g_drawing.inside = true;
    kernel::CallGuest(ctx, kDrawMesh, {item, EyeMatrix(gun, g_drawing.figure), 0});
    g_drawing.inside = false;
    W32(kMeshes + mesh * 4, own);
    return !g_drawing.arms;  // which the game draws next
}

uint32_t game::WorldGun(X86Context& ctx, uint32_t mesh) {
    if (!g_active || !mesh) return 0;
    for (Gun& gun : g_guns) {
        if (!gun.record) continue;
        if (!gun.world_mesh) {
            uint32_t found = kernel::CallGuest(ctx, kFindResource, {R32(Record(gun.record) + kRecordWorldMesh)});
            gun.world_mesh = found ? R32(found + 4) : kTableSize;
        }
        if (gun.world_mesh == mesh && pcmodel::Build(ctx, gun.world, 1)) return gun.world.data;
    }
    return 0;
}

// Others' hands hold a gun's figure by its origin, the console's at the top of the grip. The P90's is 0.67 long and 0.31
// high beside the MP5K's 0.60 and 0.25, silencer and all, and has its origin low in the grip, so it rode above the hand;
// the silenced MP9 is 0.66 long beside the MAC-11's 0.45; the minigun's barrels passed under the rifle's left hand.
namespace game {
bool DrawingOwnGun();  // gun_look.h, whose PartOf is a name of ours too
}
uint32_t game::WorldGunMatrix(uint32_t item, uint32_t matrix) {
    uint32_t mesh = item && matrix ? R32(item + 4) : 0;
    if (!mesh || game::DrawingOwnGun()) return matrix;
    const Gun* drawn = nullptr;
    for (uint32_t g = 0; g < kGuns; g++) {
        const Gun& gun = g_guns[g];
        if ((g_active && gun.record && gun.world_mesh == mesh) || (g_mission[g].lender && mesh == kMissionSlot + g)) drawn = &gun;
    }
    if (!drawn) return matrix;
    float size = drawn->world_size, shift[3] = {drawn->world_shift[0], drawn->world_shift[1], drawn->world_shift[2]};
    if (size == 1 && !shift[0] && !shift[1] && !shift[2]) return matrix;
    constexpr uint32_t kMatrixBytes = 0x3C, kRing = 64;
    static const uint32_t ring = mem::AllocSystem(0x40 * kRing);
    static uint32_t next = 0;
    uint32_t out = ring + (next++ % kRing) * 0x40;
    for (uint32_t at = 0; at < kMatrixBytes; at += 4) {
        float v = G<float>(matrix + at);
        G<float>(out + at) = at < 0x30 && at % 16 < 12 ? v * size : v;
    }
    // the figure's own point at shift goes where its origin was: the grip into the hand
    for (uint32_t c = 0; c < 3; c++)
        for (uint32_t r = 0; r < 3; r++) G<float>(out + 0x30 + c * 4) += shift[r] * G<float>(matrix + r * 16 + c * 4);
    return out;
}

uint32_t game::PcGunText(uint32_t id) {
    constexpr uint32_t kTextSize = 0x40;
    if (id < kFirstText || id >= kFirstText + kGuns * 2) return 0;
    static uint32_t texts = 0;
    if (!texts) {
        texts = mem::AllocSystem(uint32_t(kGuns) * 2 * kTextSize);
        for (uint32_t i = 0; i < kGuns * 2; i++) {
            const Traits& t = g_guns[i / 2].traits;
            strcpy_s(&G<char>(texts + i * kTextSize), kTextSize, i % 2 ? t.brief : t.name);
        }
    }
    return texts + (id - kFirstText) * kTextSize;
}

uint32_t game::PcGunName(size_t gun) { return PcGunText(kFirstText + uint32_t(gun) * 2); }

bool game::PcGunsOffered() { return PcContent() & kPcGunsToo; }

bool game::FamasOffered() { return PcContent() & kFamasToo; }

bool game::PcGunOffered(size_t gun) { return gun == kFamas ? FamasOffered() : PcGunsOffered(); }

bool game::FamasHere() {
    if (!g_guns[kFamas].read) Read(g_guns[kFamas]);
    return g_guns[kFamas].good;
}

bool game::PcGunsHere() {
    for (size_t g = 0; g < kGuns; g++) {
        if (g == kFamas) continue;
        if (!g_guns[g].read) Read(g_guns[g]);
        if (!g_guns[g].good) return false;
    }
    return true;
}

uint32_t game::OwnWeaponWord(uint32_t weapon, uint32_t offset) { return OwnWord(weapon, offset); }

void game::TakeBackPcGuns() {
    TakeBack();
    TakeBackKnife();
}

// (weapon): the stance a computer player in a match takes with it (0x1F370 keeps it in its own +0xBE). The game tells it
// by the weapon's number, so a gun lent a pistol's record was held as a pistol: a lent record is held as its own lender
X86_EXTERN_FUNC(__imp__sub_0001EDB0);
X86_FUNC(sub_0001EDB0) {
    const uint32_t arg = ctx.esp + 4;
    const uint32_t weapon = kernel::R32(arg);
    // the FAMAS's second mode too, the record after its own, which the game would hold as that record's own weapon
    const int gun = game::PcGunAt(uint16_t(weapon));
    if (gun >= 0 && g_active) W32(arg, (weapon & 0xFFFF0000u) | g_guns[gun].lender);
    if (uint16_t(weapon) == game::kKnifeRecord && game::KnifeInPlay()) W32(arg, (weapon & 0xFFFF0000u) | 1);  // the fists'
    __imp__sub_0001EDB0(ctx, base);
    W32(arg, weapon);
}

void game::LendPcGuns(std::span<uint32_t> weapons) {
    auto taken = [&](uint32_t record) {
        uint32_t mesh = R32(Record(record) + kRecordWorldMesh);
        for (uint32_t w : weapons)
            if (w == record || (w < kPcGun && R32(Record(w) + kRecordWorldMesh) == mesh)) return true;
        return std::ranges::any_of(g_guns, [&](const Gun& gun) { return gun.record == record; });
    };
    constexpr size_t kOrder[] = {kFamas, 0, 1, 2};  // the one with the fewest to choose from first
    static_assert(std::size(kOrder) == kGuns);
    for (size_t g : kOrder) {
        Gun& gun = g_guns[g];
        if (!PcGunOffered(g) || std::ranges::find(weapons, kPcGun + uint32_t(g)) == weapons.end()) continue;
        uint32_t record = gun.lender;
        for (uint32_t other : gun.in_parts ? std::span<const uint32_t>(kTwoModeLenders) : kOtherLenders)
            if (taken(record)) record = other;
        // the mesh on the ground tells whose it is, so it stays the lender's
        uint32_t mesh = R32(Record(record) + kRecordWorldMesh);
        if (gun.in_parts) LendModes(gun, record);
        else LendRecord(gun, record, gun.traits.like);
        W32(Record(record) + kRecordWorldMesh, mesh);
        std::ranges::replace(weapons, kPcGun + uint32_t(g), record);
        g_active = true;
        LOGR("pc guns: %s in play as weapon %X", gun.traits.name, record);
    }
    LendKnife(weapons);
}

void game::FreePcGuns(X86Context& ctx) {
    for (Gun& gun : g_guns) {
        for (Model* m : ModelsOf(gun)) {
            FreeMeshBuffers(ctx, m->vertex_buffer, m->index_buffer);
            m->vertex_buffer = m->index_buffer = 0;
            m->tried = false;
        }
        gun.world_mesh = 0;
    }
    for (Hands& hands : g_hands) hands.gun = nullptr;
    g_rounds = 0;
    if (!MissionGuns()) return;
    for (uint32_t g = 0; g < kGuns; g++)
        if (g_mission[g].lender) W32(kMeshes + (kMissionSlot + g) * 4, 0);
    TakeBack();
}

void game::ForgetPcGunBuffers() {
    for (Gun& gun : g_guns)
        for (Model* m : ModelsOf(gun)) m->vertex_buffer = m->index_buffer = 0;
}

namespace {

// the lender whose figure and mesh the level has, and that mesh's resource; null if none
const Lender* LenderOf(X86Context& ctx, size_t gun, uint32_t& resource) {
    constexpr uint32_t kAims = 0x1A, kAimsGrenade = 0x1B, kReloading = 0xA4;  // what LendModes takes of them
    auto loaded = [&](uint32_t id) { return kernel::CallGuest(ctx, kFindResource, {id}) != 0; };
    if (g_guns[gun].in_parts && !(Loaded(ctx, kAims) && loaded(R32(Record(kAimsGrenade) + kReloading)))) return nullptr;
    for (const Lender& lender : kMissions[gun].lenders) {
        resource = kernel::CallGuest(ctx, kFindResource, {R32(Record(lender.mesh) + kRecordWorldMesh)});
        if (resource && Loaded(ctx, lender.weapon)) return &lender;
    }
    return nullptr;
}

}  // namespace

void game::LendMissionGuns(X86Context& ctx) {
    constexpr uint32_t kLevel = 0x1F6588, kShot = 0x60, kAmmo = 0x90;
    TakeBackKnife();  // whose record is one of theirs
    TakeBack();
    if (R32(kMultiplayer)) return;
    for (uint32_t g = 0; g < kGuns; g++) {
        Gun& gun = g_guns[g];
        const Mission& mission = kMissions[g];
        if (!mission.levels.empty() && std::ranges::find(mission.levels, R32(kLevel)) == mission.levels.end()) continue;
        if (!gun.read) Read(gun);
        uint32_t theirs = 0, slot = kMissionSlot + g;
        const Lender* lender = gun.good ? LenderOf(ctx, g, theirs) : nullptr;
        if (!lender || R32(kMeshes + slot * 4) || !pcmodel::Build(ctx, gun.world, 1)) continue;
        uint32_t& resource = g_mission[g].resource;
        if (!resource) resource = mem::AllocSystem(kResourceSize);
        for (uint32_t i = 0; i < kResourceSize; i += 4) W32(resource + i, R32(theirs + i));
        W32(resource + 4, slot);
        W32(kMeshes + slot * 4, gun.world.data);
        if (gun.in_parts) LendModes(gun, mission.record);
        else LendRecord(gun, mission.record, lender->weapon);
        for (uint32_t record : {mission.record, mission.record + gun.in_parts}) {
            W32(Record(record) + kRecordWorldMesh, kMissionMesh + g);
            W32(Record(record) + kShot, kMissionShot + g);
            G<uint8_t>(Record(record) + kAmmo) = mission.ammo;
        }
        g_mission[g].lender = lender->weapon;
        LOGR("pc guns: %s in the mission as weapon %X, like %X", gun.traits.name, mission.record, lender->weapon);
    }
}

bool game::MissionGuns() {
    return std::ranges::any_of(g_mission, [](const InMission& mission) { return mission.lender != 0; });
}

uint32_t game::MissionRecord(size_t gun) { return kMissions[gun].record; }

uint32_t game::MissionGunLender(size_t gun) { return g_mission[gun].lender; }

uint32_t game::MissionGunMesh(size_t gun) { return g_mission[gun].resource; }

game::ShotAsLender::ShotAsLender(uint32_t contact) {
    constexpr uint32_t kContactObject = 0x4C, kObjectType = 0xDB, kObjectData = 0xBC, kShotRecord = 0x38;
    constexpr uint8_t kShot = 5;
    if (!contact || R32(kMultiplayer) || !MissionGuns()) return;
    uint32_t shot = R32(contact + kContactObject);
    if (!shot || G<uint8_t>(shot + kObjectType) != kShot) return;
    uint32_t data = R32(shot + kObjectData), r = data ? R32(data + kShotRecord) : 0;
    if (r < kRecords || (r - kRecords) % kRecordSize) return;
    int gun = PcGunAt((r - kRecords) / kRecordSize);
    if (gun < 0 || !g_mission[gun].lender) return;
    record = r;
    own = G<uint16_t>(r);
    G<uint16_t>(r) = uint16_t(g_mission[gun].lender);
}

game::ShotAsLender::~ShotAsLender() {
    if (record) G<uint16_t>(record) = own;
}

game::HeldGun game::PcGunHeldBy(uint32_t object) {
    constexpr uint32_t kHandState = 0xD0;  // word, in the first-person figure
    for (uint32_t i = 0; object && i < 4; i++) {
        if (R32(kPlayers + i * 4) != object) continue;
        uint32_t character = R32(object + kPlayerCharacter), controller = R32(object + kPlayerController);
        uint32_t figure = controller ? R32(controller + kControllerHand) : 0;
        int weapon = character ? G<int8_t>(character + kWeaponInHand) : 0;
        return {weapon > 0 ? PcGunAt(uint32_t(weapon)) : -1, figure ? G<int16_t>(figure + kHandState) : int16_t(0)};
    }
    return {};
}

void game::ShowPcGunRounds(X86Context& ctx, uint32_t panel, uint32_t player) {
    constexpr uint32_t kItemCount = 0x18, kItems = 8;       // in the panel
    constexpr uint32_t kRoundsLeft = 5, kRoundsOfClip = 6;  // items
    constexpr uint32_t kItemTexture = 0x0C;                 // in an item: a slot of the texture table
    if (R32(kMultiplayer) || G<uint16_t>(panel + kItemCount) <= kRoundsOfClip) return;
    uint32_t character = R32(player + kPlayerCharacter);
    int gun = character && MissionGuns() ? PcGunAt(G<uint8_t>(character + kWeaponInHand)) : -1;
    if (gun >= 0 && g_guns[gun].spins) {  // no sheet has that many: the number alone
        constexpr uint32_t kLayer = 0x38;
        for (uint32_t i : {kRoundsLeft, kRoundsOfClip})
            if (uint32_t item = R32(R32(panel + kItems) + i * 4)) G<uint8_t>(item + kLayer) = 0xFF;
    }
    bool held = gun == int(kP90);
    if (!held && !g_rounds) return;
    for (uint32_t i : {kRoundsLeft, kRoundsOfClip}) {
        uint32_t item = R32(R32(panel + kItems) + i * 4), sheet = item ? R32(item + kItemTexture) : 0;
        if (!sheet || sheet >= kTableSize || held == (sheet == g_rounds)) continue;
        if (held && !g_rounds) {
            g_rounds = MakeRounds(ctx, sheet);
            if (!g_rounds) return;
            g_game_rounds = sheet;
        }
        W32(item + kItemTexture, held ? g_rounds : g_game_rounds);
    }
}

// what a resource is loaded as, cdecl (id)
X86_EXTERN_FUNC(__imp__sub_0006B610);
X86_FUNC(sub_0006B610) {
    if (uint32_t knife = game::KnifeResource(ctx, R32(ctx.esp + 4))) return kernel::Return(ctx, knife, 0);
    uint32_t gun = R32(ctx.esp + 4) - kMissionMesh;
    if (gun < kGuns && g_mission[gun].lender) return kernel::Return(ctx, g_mission[gun].resource, 0);
    __imp__sub_0006B610(ctx, base);
}

// a player gets a weapon, cdecl (its own, weapon, rounds): the first FAMAS of a match comes with two magazines to spare
X86_EXTERN_FUNC(__imp__sub_000BA5E0);
X86_FUNC(sub_000BA5E0) {
    constexpr uint32_t kMagazines = 3;
    int gun = R32(kMultiplayer) ? game::PcGunAt(R32(ctx.esp + 8) & 0xFFFF) : -1;
    if (gun == int(game::kFamas)) {
        uint32_t rounds = ctx.esp + 12, carried = R32(ctx.esp + 4) + kRounds + g_guns[gun].record * 12;
        if (!G<uint8_t>(carried + 2)) W32(rounds, std::max(R32(rounds) & 0xFFFF, g_guns[gun].traits.clip * kMagazines));
    }
    game::AutoSwitchRule rule(R32(ctx.esp + 4), R32(ctx.esp + 8) & 0xFFFF);
    __imp__sub_000BA5E0(ctx, base);
}

namespace {

// the game stops a burst when the trigger is let go: the FAMAS's goes on to its third round
void HoldBurst(X86Context& ctx, uint16_t player) {
    constexpr ULONGLONG kBurst = 170;  // ms
    static struct {
        bool down = false;
        ULONGLONG since = 0;
    } triggers[4];
    uint32_t figure = R32(kPlayers + player * 4), character = figure ? R32(figure + kPlayerCharacter) : 0;
    int weapon = character ? G<int8_t>(character + kWeaponInHand) : 0;
    uint32_t famas = g_guns[game::kFamas].record;
    auto& trigger = triggers[player];
    bool down = (ctx.eax & 0xFFFF) != 0;
    if (!famas || weapon != int(famas)) {
        trigger = {down, 0};
        return;
    }
    ULONGLONG now = GetTickCount64();
    if (down && !trigger.down) trigger.since = now;
    trigger.down = down;
    if (!down && now - trigger.since < kBurst) ctx.eax = (ctx.eax & 0xFFFF0000) | 1;
}

}  // namespace

void game::HoldFire(X86Context& ctx, uint16_t player, uint32_t action, uint32_t which) {
    constexpr uint32_t kFireAction = 9;
    if (!InPlay() || action != kFireAction || player >= 4) return;
    Hands& hands = g_hands[player];
    if (which == 1) HoldBurst(ctx, player);
    if (!hands.gun || !hands.gun->spins) return;
    // Not drawn of late: the player is at a turret or driving a mini-vehicle, whose own gun fires as the game's does. The
    // minigun stays the weapon in hand all the while, its barrels still.
    constexpr auto kUnseen = std::chrono::milliseconds(250);
    if (std::chrono::steady_clock::now() - hands.last > kUnseen) return;
    if (which == 1) hands.trigger = (ctx.eax & 0xFFFF) != 0;
    if (hands.rounds <= 0) return;
    // the press was before the barrels were ready: it counts for as long as it is held
    ctx.eax = (ctx.eax & 0xFFFF0000) | (hands.spin == 1 && hands.trigger ? 1 : 0);
}

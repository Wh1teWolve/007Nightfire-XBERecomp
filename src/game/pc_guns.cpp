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
#include <vector>

#include "common/save_keep.h"
#include "core/log.h"
#include "game/bones.h"
#include "game/pc_guns.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The PC version's guns in first person. A console weapon lends its record and the game runs its figure as ever; the
// figure's gun parts are not drawn, and the PC's gun is drawn where the figure stands. The figure's arms, which are the
// character's own, are put on the bones of the PC's hands; a file that doesn't say how has the PC's hands drawn instead.
// Which PC animation shows, and how far in, follows the console animation the figure plays, so reloads, weapon changes
// and shots keep the game's own timing. The mesh is skinned here each draw, into the next of a ring of vertex copies:
// the renderer reads the vertices after the draw is recorded.
namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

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
constexpr uint32_t kMakeVertexBuffer = 0xE4680;  // (count, data, skinned, 0)
constexpr uint32_t kMakeIndexBuffer = 0xE4890;   // (count, data)
constexpr uint32_t kDrawMesh = 0xDDE50;

constexpr uint32_t kHeader = 0x60;
constexpr uint32_t kVertexSize = 28;  // position, packed normal, colour, texture coordinates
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

// a mesh of the file, and where it is in the level
struct Model {
    std::vector<uint8_t> mesh;
    struct Texture {
        uint32_t width, height;
        std::vector<uint8_t> dxt;
    };
    std::vector<Texture> textures;
    uint32_t data = 0;  // its record, indices and copies of its vertices
    uint32_t vertex_buffer = 0, index_buffer = 0;
    bool tried = false;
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
    float reload = 0;  // its animation's speed, 0 for the console weapon's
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
    uint32_t record = 0;  // the weapon it is now, 0 while not in play
    float stand[3] = {};  // where its figure stands from the eyes, at rest
    bool read = false, good = false;
    Model held, world;  // in the player's hands, and in others' or on the ground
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
constexpr float kMinigunReload = 200 / 60.0f / 6.0f;  // its 200 frames in 6 s, not 2.5; its sound is made for that
Gun g_guns[] = {
    {L"p90.pcg", 0x14, {0x15, "P90", "P90", kAuto, 3.5f, 12.0f, kUntilReleased, 50, 0x427, 4},
     {3, 1, {-0.03f, -0.01f, 0.03f}}},
    {L"mp9s.pcg", 0x12, {0x12, "MP9 Silenced", "MP9", kAuto, 2.0f, 10.0f, kUntilReleased, 32, 0x426, 5, true},
     {6, 1, {-0.09f, 0, -0.06f}}},
    {L"minigun.pcg", 0x19, {0x19, "Minigun", "Minigun", kAuto, 6.0f, 24.0f, kUntilReleased, 100, 0x430, 3, false, kMinigunReload},
     {4, 1, {-0.05f, -0.02f, 0}}, true},
};
constexpr size_t kGuns = std::size(g_guns);
static_assert(kGuns == game::kPcGuns);
// for a gun whose own lender is in the match as itself: loaded in every match, and none a gun starts as
constexpr uint32_t kOtherLenders[] = {0x16, 0x0E, 0x10, 0x1C};

// the P90 in the missions: a weapon of its own beside the console's, in the record of a second Korsakov K5 which the
// game never hands out. It lends the figure, animations and ammunition of a gun the level has loaded.
struct Lender {
    uint32_t weapon;
    uint32_t mesh;  // the weapon whose mesh the level has for it
} constexpr kMissionLenders[] = {{0x15, 0x15}, {0x15, 0x14}, {0x12, 0x12}, {0x16, 0x16}, {0x19, 0x19}};
constexpr uint32_t kMissionMesh = 0x02000FF0;               // a resource of ours
constexpr uint32_t kMissionSlot = 0x7F0;                    // of the mesh table, far past a level's
constexpr uint32_t kResourceSize = 0x60;
Gun& g_mission_gun = g_guns[0];
uint32_t g_mission_lender = 0;    // 0 while it is not in the level
uint32_t g_rounds = 0;            // the mission gun's sheet of rounds, once it was in hand in the level
uint32_t g_game_rounds = 0;       // the one it is made from
uint32_t g_mission_resource = 0;  // the lender's mesh resource, with our mesh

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

struct Drawing {
    Gun* gun = nullptr;
    uint32_t figure = 0, player = 0;
    bool drawn = false, inside = false;
    bool arms = false;  // the figure's own arms are drawn, on the PC's bones
} g_drawing;

struct Reader {
    std::vector<uint8_t> b;
    size_t p = 0;
    bool ok = true;

    bool Take(void* to, size_t n) {
        if (!ok || n > b.size() - p) return ok = false;
        std::memcpy(to, b.data() + p, n);
        p += n;
        return true;
    }
    uint32_t Word() {
        uint32_t v = 0;
        Take(&v, 4);
        return v;
    }
    template <class T>
    void Many(std::vector<T>& v, size_t n) {
        if (!ok || n > (b.size() - p) / sizeof(T)) {
            ok = false;
            return;
        }
        v.resize(n);
        Take(v.data(), n * sizeof(T));
    }
};

// the mesh record's size and bytes; the texture count and each: width, height, size, DXT1
bool ReadModel(Reader& r, Model& m) {
    r.Many(m.mesh, r.Word());
    uint32_t textures = r.Word();
    for (uint32_t t = 0; r.ok && t < textures; t++) {
        Model::Texture x{r.Word(), r.Word(), {}};
        r.Many(x.dxt, r.Word());
        m.textures.push_back(std::move(x));
    }
    uint32_t head[5] = {};
    if (m.mesh.size() >= kHeader) std::memcpy(head, m.mesh.data(), sizeof head);
    return r.ok && head[2] && head[4] == textures &&
           m.mesh.size() >= kHeader + size_t(head[2]) * kVertexSize + size_t(head[3]) * 2 + size_t(textures) * 12;
}

uint32_t Word(const Model& m, uint32_t at) {
    uint32_t v;
    std::memcpy(&v, m.mesh.data() + at, 4);
    return v;
}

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

// "PCG3"; the model in hand; its vertices' count, places at rest and weights, and bones; the bone and place of the
// muzzle and of the spent shells; the bone count, the animation count and each: frames, frames a second, every bone's
// matrix by frame, from the place at rest; the model for others' hands and the ground. Then, if it has them, "ARMS", how
// many of the first model's groups are the gun, and the console arms' bones
void Read(Gun& gun) {
    gun.read = true;
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring s = path;
    std::ifstream in(s.substr(0, s.find_last_of(L"\\/") + 1) + L"xray\\" + gun.file, std::ios::binary);
    if (!in) return;
    Reader r;
    r.b.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    if (r.Word() != 0x33474350) return;
    if (!ReadModel(r, gun.held)) return;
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
    }
    bool bones = gun.muzzle.bone < gun.bones && gun.shells.bone < gun.bones &&
                 std::all_of(gun.vertex_bones.begin(), gun.vertex_bones.end(), [&](uint8_t b) { return b < gun.bones; });
    gun.good = whole && bones && count == Word(gun.held, 8) && ReadModel(r, gun.world);
    constexpr uint32_t kArms = 0x534D5241;
    if (gun.good && r.b.size() - r.p >= 12 && r.Word() == kArms) {
        gun.own_groups = r.Word();
        r.Many(gun.arms, r.Word());
        bool fits = r.ok && gun.arms.size() == kArmBones && gun.own_groups && gun.own_groups <= Word(gun.held, 16) &&
                    std::all_of(gun.arms.begin(), gun.arms.end(), [&](const ArmBone& a) { return a.bone < gun.bones; });
        if (!fits) gun.arms.clear();
    }
    LOGR("pc guns: %ls %s", gun.file, gun.good ? "read" : "is not a gun for this version");
}

uint32_t AnyTexture() {
    for (uint32_t i = 1; i < 0x800; i++)
        if (uint32_t record = R32(kTextures + i * 4)) return record;
    return 0;
}

// where the parts of a model are in its memory
struct Layout {
    uint32_t count, indices, groups, table_at, copies_at, copy_size;
    explicit Layout(const Model& m) : count(Word(m, 8)), indices(Word(m, 12)), groups(Word(m, 16)) {
        table_at = (kHeader + indices * 2 + 3) & ~3u;
        copies_at = (table_at + groups * 12 + 15) & ~15u;
        copy_size = (count * kVertexSize + 15) & ~15u;
    }
};

bool Build(X86Context& ctx, Model& m, uint32_t copies) {
    if (m.tried) return m.vertex_buffer && m.index_buffer;
    m.tried = true;
    std::vector<uint16_t> slots;
    uint32_t like = AnyTexture();
    for (const auto& t : m.textures) {
        uint32_t slot = like ? game::MakePictureSlot(ctx, t.width, t.height, t.dxt, like) : 0;
        if (!slot) return false;
        slots.push_back(uint16_t(slot));
    }
    Layout l(m);
    if (!m.data) m.data = mem::AllocSystem(l.copies_at + l.copy_size * copies, 0x1000);
    uint32_t r = m.data;
    if (!r) return false;
    const uint8_t* from = m.mesh.data();
    size_t file_indices = kHeader + size_t(l.count) * kVertexSize + 1;
    std::memcpy(&G<uint8_t>(r), from, kHeader);
    std::memcpy(&G<uint8_t>(r + kHeader), from + file_indices, l.indices * 2);
    std::memcpy(&G<uint8_t>(r + l.table_at), from + file_indices + l.indices * 2 + 3, l.groups * 12);
    for (uint32_t i = 0; i < copies; i++)
        std::memcpy(&G<uint8_t>(r + l.copies_at + i * l.copy_size), from + kHeader, l.count * kVertexSize);
    m.vertex_buffer = kernel::CallGuest(ctx, kMakeVertexBuffer, {l.count, r + l.copies_at, 0, 0});
    m.index_buffer = kernel::CallGuest(ctx, kMakeIndexBuffer, {l.indices, r + kHeader});
    if (!m.vertex_buffer || !m.index_buffer) return false;
    W32(kVertexBuffers + m.vertex_buffer * 0x24 + 4, r + l.copies_at);  // the engine keeps 28 bits of it
    W32(r + 0x4C, m.vertex_buffer);
    W32(r + 0x50, m.index_buffer);
    W32(r + 0x54, r + l.table_at);
    W32(r + 0x58, 0);
    W32(r + 0x5C, 0);
    for (uint32_t g = 0; g < l.groups; g++) G<uint16_t>(r + l.table_at + g * 12) = slots[g];
    return true;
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

constexpr float kSpinUpTime = 0.7f;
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

uint32_t Record(uint32_t weapon) { return kRecords + weapon * kRecordSize; }

// the records lent, as they were
struct Lent {
    uint32_t record;
    std::vector<uint8_t> own;
};
std::vector<Lent> g_lent;
save::Keep g_keep{g_mission_lender, g_rounds, g_game_rounds, g_mission_resource, g_hands, g_active, g_lent};

void TakeBack() {
    for (const Lent& l : g_lent) std::memcpy(&G<uint8_t>(Record(l.record)), l.own.data(), kRecordSize);
    g_lent.clear();
    for (Gun& gun : g_guns) gun.record = 0;
    g_active = false;
    g_mission_lender = 0;
}

// the record becomes the PC weapon's, otherwise as the console weapon it is like
void LendRecord(Gun& gun, uint32_t record, uint32_t like) {
    const Traits& t = gun.traits;
    uint32_t r = Record(record), name = kFirstText + uint32_t(&gun - g_guns) * 2;
    const uint8_t* at = &G<uint8_t>(r);
    g_lent.push_back({record, {at, at + kRecordSize}});
    gun.record = record;
    std::memmove(&G<uint8_t>(r), &G<uint8_t>(Record(like)), kRecordSize);
    G<uint16_t>(r) = G<uint16_t>(r + 2) = uint16_t(record);
    W32(r + 4, (R32(Record(like) + 4) & 0xFF0000) | 1);  // no other mode
    G<float>(r + 0x0C) = t.damage;
    G<float>(r + 0x24) = t.spread;
    G<uint16_t>(r + 0x28) = uint16_t(t.burst);
    W32(r + 0x30, t.mode);
    W32(r + 0x38, name);
    W32(r + 0x3C, name + 1);
    W32(r + 0x60, t.sound);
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

// the level has the weapon's figure and its animations
bool Loaded(X86Context& ctx, uint32_t weapon) {
    for (uint32_t field : {0xA0u, 0xA4u, 0xB0u, 0xC0u, 0xC4u, 0xC8u, 0xCCu, 0xDCu})
        if (!kernel::CallGuest(ctx, kFindResource, {R32(Record(weapon) + field)})) return false;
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

bool game::HidesPart(uint32_t object) {
    if (!object) return false;
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t player = R32(kPlayers + i * 4);
        uint32_t controller = player ? R32(player + kPlayerController) : 0;
        uint32_t figure = controller ? R32(controller + kControllerHand) : 0;
        uint32_t body = g_hands[i].gun && figure ? R32(figure + kFigure) : 0;
        uint32_t rig = body ? R32(body + kFigureRig) : 0, parts = rig ? R32(body + kFigureParts) : 0;
        uint32_t count = parts ? G<uint8_t>(rig + kRigPartCount) : 0;
        for (uint32_t k = 0; k < count; k++)
            if (R32(parts + k * 4) == object) return true;
    }
    return false;
}

void game::BeginHeldGun(X86Context& ctx, uint32_t object) {
    g_drawing = {};
    uint32_t i = PlayerOf(object);
    if (i == 4) return;
    uint32_t player = R32(kPlayers + i * 4), controller = R32(player + kPlayerController);
    int weapon = G<int8_t>(R32(player + kPlayerCharacter) + kWeaponInHand);
    for (Gun& gun : g_guns) {
        if (weapon <= 0 || uint32_t(weapon) != gun.record) continue;
        if (!Build(ctx, gun.held, kCopies)) return;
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
        if (g_guns[g].record == record) return int(g);
    return -1;
}

void game::SlowPcGunReload(uint32_t player) {
    constexpr uint32_t kHandState = 0xD0, kRecordReload = 0xA4;
    constexpr int16_t kLoading = 6;
    uint32_t character = player ? R32(player + kPlayerCharacter) : 0;
    uint32_t controller = player ? R32(player + kPlayerController) : 0;
    uint32_t figure = controller ? R32(controller + kControllerHand) : 0;
    if (!character || !figure || G<int16_t>(figure + kHandState) != kLoading) return;
    int record = G<int8_t>(character + kWeaponInHand);
    int gun = record > 0 ? PcGunAt(uint32_t(record)) : -1;
    if (gun < 0 || g_guns[gun].traits.reload == 0) return;
    uint32_t body = R32(figure + kFigure), animation = body ? R32(body + kFigureAnimation) : 0;
    if (!animation || R32(animation + kAnimationId) != R32(Record(uint32_t(record)) + kRecordReload)) return;
    G<float>(animation + kAnimationSpeed) = g_guns[gun].traits.reload;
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
            if (weapon > 0 && uint32_t(weapon) == g_guns[g].record) return int(g);
    }
    return -1;
}

void game::PlaceGunPoint(uint32_t object, uint32_t point, uint32_t position, uint32_t matrix) {
    constexpr uint32_t kShells = 2;  // 0 and 4 are muzzles
    constexpr float kFlashAway = 1.6f;  // the PC's guns are shorter: as far as the console's, or the flash looks too big
    uint32_t i = point <= 4 ? PlayerOf(object) : 4;
    if (i == 4 || !g_hands[i].gun || g_hands[i].pose.empty()) return;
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

bool game::PosesHeldArms(uint32_t object) { return g_drawing.arms && g_drawing.figure == object; }

void game::PoseHeldArms(uint32_t instance) {
    const Gun& gun = *g_drawing.gun;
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

bool game::DrawHeldGun(X86Context& ctx, uint32_t item) {
    if (!g_drawing.gun || g_drawing.inside) return false;
    uint32_t mesh = item ? R32(item + 4) : 0;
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
        if (gun.world_mesh == mesh && Build(ctx, gun.world, 1)) return gun.world.data;
    }
    return 0;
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

bool game::PcGunsOffered() {
    for (Gun& gun : g_guns) {
        if (!gun.read) Read(gun);
        if (!gun.good) return false;
    }
    return true;
}

uint32_t game::OwnWeaponWord(uint32_t weapon, uint32_t offset) {
    for (const Lent& l : g_lent)
        if (l.record == weapon) return *reinterpret_cast<const uint32_t*>(l.own.data() + offset);
    return R32(Record(weapon) + offset);
}

void game::TakeBackPcGuns() { TakeBack(); }

void game::LendPcGuns(std::span<uint32_t> weapons) {
    if (!PcGunsOffered()) return;
    auto taken = [&](uint32_t record) {
        uint32_t mesh = R32(Record(record) + kRecordWorldMesh);
        for (uint32_t w : weapons)
            if (w == record || (w < kPcGun && R32(Record(w) + kRecordWorldMesh) == mesh)) return true;
        return std::ranges::any_of(g_guns, [&](const Gun& gun) { return gun.record == record; });
    };
    for (size_t g = 0; g < kGuns; g++) {
        Gun& gun = g_guns[g];
        if (std::ranges::find(weapons, kPcGun + uint32_t(g)) == weapons.end()) continue;
        uint32_t record = gun.lender;
        for (uint32_t other : kOtherLenders)
            if (taken(record)) record = other;
        // the mesh on the ground tells whose it is, so it stays the lender's
        uint32_t mesh = R32(Record(record) + kRecordWorldMesh);
        LendRecord(gun, record, gun.traits.like);
        W32(Record(record) + kRecordWorldMesh, mesh);
        std::ranges::replace(weapons, kPcGun + uint32_t(g), record);
        g_active = true;
        LOGR("pc guns: %s in play as weapon %X", gun.traits.name, record);
    }
}

void game::FreePcGuns(X86Context& ctx) {
    for (Gun& gun : g_guns) {
        for (Model* m : {&gun.held, &gun.world}) {
            FreeMeshBuffers(ctx, m->vertex_buffer, m->index_buffer);
            m->vertex_buffer = m->index_buffer = 0;
            m->tried = false;
        }
        gun.world_mesh = 0;
    }
    for (Hands& hands : g_hands) hands.gun = nullptr;
    g_rounds = 0;
    if (!g_mission_lender) return;
    W32(kMeshes + kMissionSlot * 4, 0);
    TakeBack();
}

void game::ForgetPcGunBuffers() {
    for (Gun& gun : g_guns)
        for (Model* m : {&gun.held, &gun.world}) m->vertex_buffer = m->index_buffer = 0;
}

uint32_t game::LendMissionGun(X86Context& ctx) {
    TakeBack();
    Gun& gun = g_mission_gun;
    if (!gun.read) Read(gun);
    if (!gun.good || R32(kMultiplayer)) return 0;
    for (const Lender& lender : kMissionLenders) {
        uint32_t theirs = kernel::CallGuest(ctx, kFindResource, {R32(Record(lender.mesh) + kRecordWorldMesh)});
        if (!theirs || !Loaded(ctx, lender.weapon)) continue;
        if (R32(kMeshes + kMissionSlot * 4) || !Build(ctx, gun.world, 1)) return 0;
        if (!g_mission_resource) g_mission_resource = mem::AllocSystem(kResourceSize);
        for (uint32_t i = 0; i < kResourceSize; i += 4) W32(g_mission_resource + i, R32(theirs + i));
        W32(g_mission_resource + 4, kMissionSlot);
        W32(kMeshes + kMissionSlot * 4, gun.world.data);
        LendRecord(gun, kMissionGun, lender.weapon);
        W32(Record(kMissionGun) + kRecordWorldMesh, kMissionMesh);
        W32(Record(kMissionGun) + 0x60, kMissionShot);
        constexpr uint32_t kAmmo = 0x90, k9mm = 2;  // whose rounds in the corner of the screen are enough for its clip
        G<uint8_t>(Record(kMissionGun) + kAmmo) = k9mm;
        g_mission_lender = lender.weapon;
        return g_mission_resource;
    }
    return 0;
}

uint32_t game::MissionGunLender() { return g_mission_lender; }

bool game::MissionGunInHand() { return g_mission_lender && g_hands[0].gun == &g_mission_gun; }

void game::ShowPcGunRounds(X86Context& ctx, uint32_t panel, uint32_t player) {
    constexpr uint32_t kItemCount = 0x18, kItems = 8;       // in the panel
    constexpr uint32_t kRoundsLeft = 5, kRoundsOfClip = 6;  // items
    constexpr uint32_t kItemTexture = 0x0C;                 // in an item: a slot of the texture table
    if (R32(kMultiplayer) || G<uint16_t>(panel + kItemCount) <= kRoundsOfClip) return;
    uint32_t character = R32(player + kPlayerCharacter);
    bool held = g_mission_lender && character && G<uint8_t>(character + kWeaponInHand) == kMissionGun;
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
    if (g_mission_lender && R32(ctx.esp + 4) == kMissionMesh) return kernel::Return(ctx, g_mission_resource, 0);
    __imp__sub_0006B610(ctx, base);
}

void game::HoldFire(X86Context& ctx, uint16_t player, uint32_t action, uint32_t which) {
    constexpr uint32_t kFireAction = 9;
    if (!g_active || action != kFireAction || player >= 4) return;
    Hands& hands = g_hands[player];
    if (!hands.gun || !hands.gun->spins) return;
    if (which == 1) hands.trigger = (ctx.eax & 0xFFFF) != 0;
    if (hands.rounds <= 0) return;
    // the press was before the barrels were ready: it counts for as long as it is held
    ctx.eax = (ctx.eax & 0xFFFF0000) | (hands.spin == 1 && hands.trigger ? 1 : 0);
}

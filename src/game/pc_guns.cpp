#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "core/log.h"
#include "game/pc_guns.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The PC version's guns in first person. A console weapon lends its record and the game runs its figure as ever; the
// figure's hands and gun parts are not drawn, and one mesh of the PC's gun and hands is drawn where the figure stands.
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
constexpr uint32_t kAnimationFrames = 0xAC;

constexpr uint32_t kGameState = 0x1F662C;
constexpr uint32_t kPaused = 0x29;  // byte

constexpr uint32_t kRecords = 0x18CFA0;
constexpr uint32_t kRecordSize = 0x10C;
constexpr uint32_t kRecordFigure = 0xDC;

constexpr uint32_t kMeshes = 0x2A0E68;
constexpr uint32_t kTextures = 0x2ABE80;
constexpr uint32_t kVertexBuffers = 0x2DECEC;    // 0x24 apart, the data's address at +4
constexpr uint32_t kMakeVertexBuffer = 0xE4680;  // (count, data, skinned, 0)
constexpr uint32_t kMakeIndexBuffer = 0xE4890;   // (count, data)
constexpr uint32_t kDrawMesh = 0xDDE50;

constexpr uint32_t kHeader = 0x60;
constexpr uint32_t kVertexSize = 28;  // position, packed normal, colour, texture coordinates
constexpr uint32_t kCopies = 24;      // of the vertices: four players' draws over the frames the renderer may be behind

enum Role { kIdle, kIdle2, kIdle3, kFire, kReload, kReloadEmpty, kDraw, kHolster, kRoles };

struct Bone {
    float m[3][4];
};

struct Sequence {
    uint32_t frames = 0;
    float rate = 0;
    std::vector<Bone> bones;  // a frame's together
};

struct SkinVertex {
    float at[3], normal[3], weight[4];
};

struct Gun {
    const wchar_t* file;
    uint32_t record;    // the console weapon that lends itself
    float stand[3];  // where its figure stands from the eyes, at rest
    bool read = false, good = false;
    std::vector<uint8_t> mesh;
    struct Texture {
        uint32_t width, height;
        std::vector<uint8_t> dxt;
    };
    std::vector<Texture> textures;
    std::vector<SkinVertex> vertices;
    std::vector<uint8_t> vertex_bones;  // 4 each
    struct Point {
        uint32_t bone;
        float at[3];
    } muzzle{}, shells{};  // where the flash and the spent shells come from, at rest
    uint32_t bones = 0;
    Sequence sequences[kRoles];
    // in the level
    bool tried = false;
    uint32_t data = 0, copy = 0;
    uint32_t vertex_buffer = 0, index_buffer = 0;
};
Gun g_guns[] = {{L"p90.pcg", 0x12, {0.028f, 0.267f, -0.945f}}};

// what a player's hands show
struct Hands {
    const Gun* gun = nullptr;
    Role role = kIdle;
    std::vector<Bone> pose, from;
    float since = 0;  // seconds in this animation
    float part = 0;   // of the figure's done
    std::chrono::steady_clock::time_point last;
};
Hands g_hands[4];

struct Drawing {
    Gun* gun = nullptr;
    uint32_t figure = 0, player = 0;
    bool drawn = false, inside = false;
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

// "PCG2"; the mesh record's size and bytes; the texture count and each: width, height, size, DXT1; the vertex count,
// their places at rest with their weights, their bones; the bone and place of the muzzle and of
// the spent shells; the bone count, the animation count and each: frames, frames a
// second, every bone's matrix by frame, from the place at rest
void Read(Gun& gun) {
    gun.read = true;
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring s = path;
    std::ifstream in(s.substr(0, s.find_last_of(L"\\/") + 1) + L"xray\\" + gun.file, std::ios::binary);
    if (!in) return;
    Reader r;
    r.b.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    if (r.Word() != 0x32474350) return;
    r.Many(gun.mesh, r.Word());
    uint32_t textures = r.Word();
    for (uint32_t t = 0; r.ok && t < textures; t++) {
        Gun::Texture x{r.Word(), r.Word(), {}};
        r.Many(x.dxt, r.Word());
        gun.textures.push_back(std::move(x));
    }
    uint32_t count = r.Word();
    r.Many(gun.vertices, count);
    r.Many(gun.vertex_bones, size_t(count) * 4);
    r.Take(&gun.muzzle, sizeof gun.muzzle);
    r.Take(&gun.shells, sizeof gun.shells);
    gun.bones = r.Word();
    uint32_t sequences = r.Word();
    for (uint32_t q = 0; r.ok && q < sequences && q < kRoles; q++) {
        Sequence& seq = gun.sequences[q];
        seq.frames = r.Word();
        r.Take(&seq.rate, 4);
        r.Many(seq.bones, size_t(seq.frames) * gun.bones);
    }
    uint32_t head[5] = {};
    if (gun.mesh.size() >= kHeader) std::memcpy(head, gun.mesh.data(), sizeof head);
    bool bones = std::all_of(gun.vertex_bones.begin(), gun.vertex_bones.end(), [&](uint8_t b) { return b < gun.bones; });
    bones = bones && gun.muzzle.bone < gun.bones && gun.shells.bone < gun.bones;
    gun.good = r.ok && bones && sequences == kRoles && count && head[2] == count && head[4] == textures &&
               gun.mesh.size() >= kHeader + size_t(count) * kVertexSize + head[3] * 2 + textures * 12;
    LOGR("pc guns: %ls %s", gun.file, gun.good ? "read" : "is not a gun for this version");
}

uint32_t AnyTexture() {
    for (uint32_t i = 1; i < 0x800; i++)
        if (uint32_t record = R32(kTextures + i * 4)) return record;
    return 0;
}

bool Build(X86Context& ctx, Gun& gun) {
    if (gun.tried) return gun.vertex_buffer && gun.index_buffer;
    gun.tried = true;
    uint32_t count = uint32_t(gun.vertices.size()), indices, groups = uint32_t(gun.textures.size());
    std::memcpy(&indices, gun.mesh.data() + 12, 4);
    std::vector<uint16_t> slots;
    uint32_t like = AnyTexture();
    for (const auto& t : gun.textures) {
        uint32_t slot = like ? game::MakePictureSlot(ctx, t.width, t.height, t.dxt, like) : 0;
        if (!slot) return false;
        slots.push_back(uint16_t(slot));
    }
    uint32_t index_at = kHeader, table_at = (index_at + indices * 2 + 3) & ~3u;
    uint32_t copies_at = (table_at + groups * 12 + 15) & ~15u, copy_size = (count * kVertexSize + 15) & ~15u;
    if (!gun.data) gun.data = mem::AllocSystem(copies_at + copy_size * kCopies, 0x1000);
    uint32_t r = gun.data;
    if (!r) return false;
    const uint8_t* from = gun.mesh.data();
    size_t file_indices = kHeader + size_t(count) * kVertexSize + 1;
    std::memcpy(&G<uint8_t>(r), from, kHeader);
    std::memcpy(&G<uint8_t>(r + index_at), from + file_indices, indices * 2);
    std::memcpy(&G<uint8_t>(r + table_at), from + file_indices + indices * 2 + 3, groups * 12);
    for (uint32_t i = 0; i < kCopies; i++)
        std::memcpy(&G<uint8_t>(r + copies_at + i * copy_size), from + kHeader, count * kVertexSize);
    gun.vertex_buffer = kernel::CallGuest(ctx, kMakeVertexBuffer, {count, r + copies_at, 0, 0});
    gun.index_buffer = kernel::CallGuest(ctx, kMakeIndexBuffer, {indices, r + index_at});
    if (!gun.vertex_buffer || !gun.index_buffer) return false;
    W32(r + 0x4C, gun.vertex_buffer);
    W32(r + 0x50, gun.index_buffer);
    W32(r + 0x54, r + table_at);
    W32(r + 0x58, 0);
    W32(r + 0x5C, 0);
    for (uint32_t g = 0; g < groups; g++) G<uint16_t>(r + table_at + g * 12) = slots[g];
    LOGR("pc guns: %ls built", gun.file);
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
    if (role == kFire && part < hands.part) hands.since = 0;
    hands.part = part;
    if (role == kFire) part = hands.since * gun.sequences[kFire].rate / float(gun.sequences[kFire].frames - 1);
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
        if (weapon < 0 || uint32_t(weapon) != gun.record) continue;
        if (!gun.read) Read(gun);
        if (!gun.good || !Build(ctx, gun)) return;
        Follow(g_hands[i], gun, kRecords + gun.record * kRecordSize, object,
               G<int16_t>(controller + kRounds + gun.record * kRoundsSize));
        g_drawing = {&gun, object, i, false, false};
        return;
    }
    g_hands[i].gun = nullptr;
}

void game::PlaceGunPoint(uint32_t object, uint32_t point, uint32_t position, uint32_t matrix) {
    constexpr uint32_t kShells = 2;  // 0 and 4 are muzzles
    uint32_t i = point <= 4 ? PlayerOf(object) : 4;
    if (i == 4 || !g_hands[i].gun || g_hands[i].pose.empty()) return;
    const Gun& gun = *g_hands[i].gun;
    const Gun::Point& p = point == kShells ? gun.shells : gun.muzzle;
    const auto& m = g_hands[i].pose[p.bone].m;
    uint32_t eyes = EyeMatrix(gun, object);
    float local[3], at[3];
    for (int r = 0; r < 3; r++) local[r] = m[r][0] * p.at[0] + m[r][1] * p.at[1] + m[r][2] * p.at[2] + m[r][3];
    for (uint32_t k = 0; k < 3; k++) {
        at[k] = G<float>(eyes + 48 + k * 4);
        for (uint32_t axis = 0; axis < 3; axis++) at[k] += local[axis] * G<float>(eyes + axis * 16 + k * 4);
    }
    for (uint32_t k = 0; k < 3; k++) G<float>(position + k * 4) = at[k];
    if (!matrix) return;
    for (uint32_t k = 0; k < 3; k++) G<float>(matrix + 48 + k * 4) = at[k];
}

void game::EndHeldGun() { g_drawing = {}; }

bool game::DrawHeldGun(X86Context& ctx, uint32_t item) {
    if (!g_drawing.gun || g_drawing.inside) return false;
    uint32_t mesh = item ? R32(item + 4) : 0;
    if (g_drawing.drawn || !mesh) return true;
    g_drawing.drawn = true;
    Gun& gun = *g_drawing.gun;
    gun.copy = (gun.copy + 1) % kCopies;
    uint32_t count = uint32_t(gun.vertices.size()), copy_size = (count * kVertexSize + 15) & ~15u;
    uint32_t indices = R32(gun.data + 12), groups = R32(gun.data + 16);
    uint32_t copies = gun.data + ((((kHeader + indices * 2 + 3) & ~3u) + groups * 12 + 15) & ~15u);
    uint32_t vertices = copies + gun.copy * copy_size;
    Skin(gun, g_hands[g_drawing.player].pose, vertices);
    W32(kVertexBuffers + gun.vertex_buffer * 0x24 + 4, vertices);
    uint32_t own = R32(kMeshes + mesh * 4);
    W32(kMeshes + mesh * 4, gun.data);
    g_drawing.inside = true;
    kernel::CallGuest(ctx, kDrawMesh, {item, EyeMatrix(gun, g_drawing.figure), 0});
    g_drawing.inside = false;
    W32(kMeshes + mesh * 4, own);
    return true;
}

void game::FreePcGuns(X86Context& ctx) {
    for (Gun& gun : g_guns) {
        FreeMeshBuffers(ctx, gun.vertex_buffer, gun.index_buffer);
        gun.vertex_buffer = gun.index_buffer = 0;
        gun.tried = false;
    }
    for (Hands& hands : g_hands) hands.gun = nullptr;
}

void game::ForgetPcGunBuffers() {
    for (Gun& gun : g_guns) gun.vertex_buffer = gun.index_buffer = 0;
}

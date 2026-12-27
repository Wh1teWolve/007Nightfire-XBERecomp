// A character's vertices name two of the skeleton's bones each, and at rest every bone lies straight, so a bone's turn and
// place are all that seats him. The lorry's mesh says where: the column on its left, a black box of a cab from -0.42 (the floor) to 1.21 and from -0.35 to 0.35 along it.
#include "game/lorry_driver.h"

#include <array>
#include <cmath>
#include <cstring>
#include <numbers>
#include <vector>

#include "common/save_keep.h"
#include "core/log.h"
#include "game/bones.h"
#include "game/gadget_body.h"
#include "game/mission_bodies.h"
#include "game/pc_guns.h"
#include "game/pc_model.h"
#include "kernel/memory.h"

namespace {

using bones::M;
using bones::V;
using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kLevel = 0x1F658C, kExchangeGate = 0x07000005;  // the one level with the lorry
constexpr uint32_t kVertexBuffers = 0x2DECEC;  // 0x24 apart, the data's address at +4

// a mesh's record
constexpr uint32_t kVertexCount = 0x08, kIndexCount = 0x0C, kGroupCount = 0x10, kPaletteCount = 0x1C;
constexpr uint32_t kShapeCount = 0x24, kShapeVertices = 0x28, kGroups = 0x54;
constexpr uint32_t kSkinnedSize = 32, kBonesOf = 28, kFirstWeight = 30;
constexpr uint32_t kGroupSize = 12, kGroupTriangles = 4, kGroupPalette = 11;
constexpr uint32_t kPaletteSize = 0x36, kPlaces = 0x35;
constexpr uint32_t kBoneConstants = 0x1B5208, kFirstConstant = 0x60;  // the shader's constant of each place in a palette

struct Known {
    const char* name;
    uint32_t vertices, indices, groups;
};
constexpr Known kLorry{"OBJECT_wine_truck", 5242, 8237, 49};
constexpr uint32_t kColumn = 30;  // the lorry's group that is its steering column and dashboard

// the old man in a cap whom the second part has at its start
constexpr char kManFile[] = "07000006.bin", kManItem[] = "010000ed", kManMesh[] = "polySurface2";
constexpr uint32_t kManVertices = 1333;

bool Is(uint32_t record, const Known& k) {
    return record && R32(record + kVertexCount) == k.vertices && R32(record + kIndexCount) == k.indices &&
           R32(record + kGroupCount) == k.groups && game::MeshNamed(record, k.name);
}

// ---- the pose, in the lorry's space

constexpr V kSeat{0.41f, 0.385f, -0.15f};  // of the pelvis
constexpr uint8_t kNone = 0xFF;

// the bones his mesh has, a parent before its own; the turns were fitted by eye and the hands to the wheel
struct Joint {
    uint8_t bone, parent;
    V at;           // at rest
    uint8_t child;  // it is turned to have this bone along the way, then about it; none: only turned about it
    V way;
    float degrees;
};
constexpr Joint kJoints[] = {
    {0, kNone, {0, 0, 0}, kNone, {1, 0, 0}, -6},
    {1, 0, {0, 0.051f, 0.036f}, kNone, {1, 0, 0}, 2},
    {2, 1, {0, 0.167f, 0.007f}, kNone, {0, 0, 0}, 0},
    {3, 2, {0, 0.295f, -0.01f}, kNone, {0, 0, 0}, 0},
    {4, 3, {0, 0.507f, 0.029f}, kNone, {1, 0, 0}, 2},
    {5, 4, {0, 0.568f, 0.066f}, kNone, {1, 0, 0}, 4},
    {18, 3, {0.046f, 0.394f, 0.008f}, kNone, {0, 0, 0}, 0},
    {19, 18, {0.216f, 0.391f, 0.008f}, 20, {0.336f, -0.871f, 0.358f}, 0},
    {20, 19, {0.508f, 0.383f, -0.018f}, 21, {-0.394f, 0.448f, 0.802f}, 11.4847},
    {21, 20, {0.789f, 0.371f, 0.004f}, 22, {-0.122f, 0.224f, 0.967f}, 11.4847},
    {22, 21, {0.886f, 0.396f, 0.022f}, kNone, {0.551f, -0.795f, 0.254f}, 35},
    {23, 22, {0.931f, 0.393f, 0.022f}, kNone, {0.551f, -0.795f, 0.254f}, 60},
    {24, 21, {0.888f, 0.396f, -0.017f}, kNone, {0.551f, -0.795f, 0.254f}, 35},
    {25, 24, {0.932f, 0.395f, -0.019f}, kNone, {0.551f, -0.795f, 0.254f}, 60},
    {26, 21, {0.851f, 0.348f, 0.04f}, kNone, {-0.022f, 0.079f, 0.997f}, 12},
    {27, 26, {0.889f, 0.338f, 0.044f}, kNone, {0.452f, -0.633f, 0.629f}, 12},
    {30, 3, {-0.047f, 0.395f, 0.009f}, kNone, {0, 0, 0}, 0},
    {31, 30, {-0.213f, 0.401f, 0.009f}, 32, {-0.336f, -0.873f, 0.353f}, 0},
    {32, 31, {-0.513f, 0.382f, -0.017f}, 35, {0.397f, 0.448f, 0.801f}, -10.5513},
    {35, 32, {-0.792f, 0.369f, 0.014f}, 38, {0.122f, 0.224f, 0.967f}, -10.5513},
    {36, 35, {-0.847f, 0.35f, 0.053f}, kNone, {-0.003f, -0.05f, -0.999f}, 12},
    {37, 36, {-0.887f, 0.339f, 0.059f}, kNone, {0.454f, 0.637f, -0.623f}, 12},
    {38, 35, {-0.886f, 0.39f, 0.035f}, kNone, {0.551f, 0.795f, -0.254f}, 35},
    {39, 38, {-0.929f, 0.391f, 0.037f}, kNone, {0.551f, 0.795f, -0.254f}, 60},
    {40, 35, {-0.89f, 0.391f, -0.012f}, kNone, {0.551f, 0.795f, -0.254f}, 35},
    {41, 40, {-0.932f, 0.392f, -0.011f}, kNone, {0.551f, 0.795f, -0.254f}, 60},
    {49, 0, {-0.136f, -0.125f, 0.06f}, 50, {-0.1f, -0.17f, 0.96f}, 0},
    {50, 49, {-0.145f, -0.56f, 0.068f}, 51, {-0.02f, -1, -0.12f}, 0},
    {51, 50, {-0.158f, -1.063f, 0.009f}, kNone, {1, 0, 0}, 0},
    {52, 51, {-0.176f, -1.127f, 0.133f}, kNone, {0, 0, 0}, 0},
    {53, 0, {0.136f, -0.125f, 0.06f}, 54, {0.1f, -0.17f, 0.96f}, 0},
    {54, 53, {0.155f, -0.559f, 0.068f}, 55, {0.02f, -1, -0.05f}, 0},
    {55, 54, {0.174f, -1.061f, 0.003f}, kNone, {1, 0, 0}, 0},
    {56, 55, {0.193f, -1.131f, 0.124f}, kNone, {0, 0, 0}, 0},
};

// the turn about an axis through the middle
M About(V axis, float degrees) {
    M m = bones::kSame;
    axis = bones::Unit(axis);
    const float a = degrees * std::numbers::pi_v<float> / 180, c = std::cos(a), s = std::sin(a);
    for (V& row : m.r) row = row * c + bones::Cross(axis, row) * s + axis * (bones::Dot(axis, row) * (1 - c));
    return m;
}

// a bone's matrix takes what lies about its place at rest to where it is in the lorry
struct Pose {
    std::array<M, bones::kBones> bone{};
    std::array<V, bones::kBones> rest{};
    std::array<bool, bones::kBones> has{};
};

Pose Seated() {
    Pose p;
    for (const Joint& j : kJoints) p.rest[j.bone] = j.at, p.has[j.bone] = true;
    for (const Joint& j : kJoints) {
        M turn = bones::kSame;
        V place = kSeat;
        if (j.parent != kNone) {
            turn = p.bone[j.parent];
            place = turn.t + bones::Turned(j.at - p.rest[j.parent], turn);
            turn.t = {};
        }
        if (j.child != kNone)
            turn = bones::Then(turn, bones::TurnAbout(bones::Unit(bones::Turned(p.rest[j.child] - j.at, turn)), bones::Unit(j.way), {}));
        if (j.degrees != 0) turn = bones::Then(turn, About(j.way, j.degrees));
        turn.t = place;
        p.bone[j.bone] = turn;
    }
    return p;
}

// ---- the mesh

struct Vertex {
    V at;
    uint32_t normal, colour;
    float u, v;
};
static_assert(sizeof(Vertex) == pcmodel::kVertexSize);

// 11, 11 and 10 bits, signed
uint32_t Packed(V n) {
    n = bones::Unit(n);
    const auto part = [](float v, int most) { return uint32_t(int(std::lround(v * float(most)))); };
    return (part(n.x, 1023) & 0x7FF) | (part(n.y, 1023) & 0x7FF) << 11 | (part(n.z, 511) & 0x3FF) << 22;
}
V Unpacked(uint32_t n) {
    return {float(int32_t(n << 21) >> 21) / 1023, float(int32_t(n << 10) >> 21) / 1023, float(int32_t(n) >> 22) / 511};
}

constexpr uint32_t kCabColour = 0xFF7F7F7F;  // all of the lorry's vertices'
constexpr uint32_t kOwnColour = 0xFFC0C0C0;  // the same light falls on him, a little more: the panes are nearly black
constexpr uint32_t kWarmColour = 0xFFFFFFFF;

struct Shape {
    std::vector<Vertex> vertices;
    std::vector<uint16_t> strip;
    std::vector<std::array<uint8_t, kGroupSize>> groups;
    std::vector<uint16_t> slots;  // the groups' textures
};

bool Sit(const game::MissionFigure& man, Shape& out) {
    const auto read = [&](size_t at, auto& to) { std::memcpy(&to, man.mesh.data() + at, sizeof to); };
    uint32_t indices = 0, groups = 0;
    read(kIndexCount, indices), read(kGroupCount, groups);
    // the parts lie one after the other in the file, three bytes between some
    const size_t strip = pcmodel::kHeader + size_t(kManVertices) * kSkinnedSize + 3, table = strip + size_t(indices) * 2 + 3;
    const uint8_t* palette = man.mesh.data() + table + size_t(groups) * kGroupSize;
    std::array<uint8_t, 256> place;
    place.fill(kNone);
    for (uint32_t i = 0; i < kPlaces; i++) place[uint8_t(R32(kBoneConstants + i * 4) + kFirstConstant)] = uint8_t(i);
    const Pose pose = Seated();
    for (uint32_t i = 0; i < kManVertices; i++) {
        const size_t from = pcmodel::kHeader + size_t(i) * kSkinnedSize;
        Vertex v;
        uint8_t bone_of[2];
        uint16_t weight_of;
        read(from, v), read(from + kBonesOf, bone_of), read(from + kFirstWeight, weight_of);
        const V at = v.at, normal = Unpacked(v.normal);
        V sum, faces;
        const float first = float(weight_of) / 65535;
        for (uint32_t b = 0; b < 2; b++) {
            const float weight = b ? 1 - first : first;
            if (weight <= 0) continue;
            const uint8_t slot = place[bone_of[b]], bone = slot < kPlaces ? palette[slot] : kNone;
            if (bone >= bones::kBones || !pose.has[bone]) return false;
            const M& m = pose.bone[bone];
            sum = sum + (bones::Turned(at - pose.rest[bone], m) + m.t) * weight;
            faces = faces + bones::Turned(normal, m) * weight;
        }
        v.at = sum, v.normal = Packed(faces), v.colour = kOwnColour;
        out.vertices.push_back(v);
    }
    out.strip.resize(indices);
    std::memcpy(out.strip.data(), man.mesh.data() + strip, size_t(indices) * 2);
    for (const uint16_t i : out.strip)
        if (i >= kManVertices) return false;
    for (uint32_t i = 0; i < groups; i++) {
        std::array<uint8_t, kGroupSize> group;
        uint16_t texture;
        read(table + size_t(i) * kGroupSize, group), read(table + size_t(i) * kGroupSize, texture);
        if (texture >= man.slots.size()) return false;
        group[kGroupPalette] = 0;  // his bones are done with
        out.groups.push_back(group);
        out.slots.push_back(man.slots[texture]);
    }
    return true;
}

// The wheel the column has not: a rim and three spokes, in the dark of the picture of one that the column wears
void AddWheel(uint32_t lorry, Shape& out) {
    constexpr V kMiddle{0.41f, 0.575f, 0.225f}, kHub{0.41f, 0.535f, 0.25f};
    constexpr V kRight{1, 0, 0};
    constexpr float kAcross = 0.185f, kThick = 0.013f, kSpokeWide = 0.014f, kSpokeThick = 0.005f;
    constexpr uint32_t kAround = 24, kSides = 6;
    constexpr float kU = 0.1f, kV = 0.55f;
    const V axis = bones::Unit({0, 0.06f, -0.24f}), up = bones::Cross(kRight, axis);  // the axis is to the driver
    const size_t start = out.strip.size();
    const auto add = [&](V at, V normal) {
        out.vertices.push_back({at, Packed(normal), kCabColour, kU, kV});
        return uint16_t(out.vertices.size() - 1);
    };
    // bands of an even length, joined by triangles of no size, so that all face the same way
    const auto band = [&](const std::vector<uint16_t>& b) {
        if (out.strip.size() > start) out.strip.push_back(out.strip.back()), out.strip.push_back(b.front());
        out.strip.insert(out.strip.end(), b.begin(), b.end());
    };
    const auto out_at = [&](float turn) { return kRight * std::cos(turn) + up * std::sin(turn); };
    constexpr float kFull = 2 * std::numbers::pi_v<float>;
    const uint16_t first = uint16_t(out.vertices.size());
    for (uint32_t i = 0; i <= kAround; i++) {
        const V outward = out_at(kFull * float(i) / kAround);
        for (uint32_t k = 0; k <= kSides; k++) {
            const float a = kFull * float(k) / kSides;
            const V normal = outward * std::cos(a) + axis * std::sin(a);
            add(kMiddle + outward * kAcross + normal * kThick, normal);
        }
    }
    for (uint32_t i = 0; i < kAround; i++) {
        std::vector<uint16_t> b;
        for (uint32_t k = 0; k <= kSides; k++)
            for (uint32_t ring : {i, i + 1}) b.push_back(uint16_t(first + ring * (kSides + 1) + k));
        band(b);
    }
    for (const float turn : {0.0f, kFull / 2, kFull * 3 / 4}) {
        const V outward = out_at(turn), side = bones::Cross(axis, outward);
        for (const float face : {1.0f, -1.0f}) {  // to the driver, and away
            const V normal = axis * face, over = normal * kSpokeThick, wide = side * (kSpokeWide * face);
            const V end = kMiddle + outward * kAcross;
            band({add(kHub + over + wide, normal), add(end + over + wide, normal), add(kHub + over - wide, normal), add(end + over - wide, normal)});
        }
    }
    auto group = G<std::array<uint8_t, kGroupSize>>(R32(lorry + kGroups) + kColumn * kGroupSize);
    const uint32_t triangles = uint32_t(out.strip.size() - start) - 2;
    std::memcpy(group.data() + kGroupTriangles, &triangles, sizeof triangles);
    out.groups.push_back(group);
    out.slots.push_back(G<uint16_t>(R32(lorry + kGroups) + kColumn * kGroupSize));
}

// as the files of pc_model.h have one
std::vector<uint8_t> Bytes(uint32_t lorry, const Shape& s) {
    std::vector<uint8_t> out(pcmodel::kHeader);
    std::memcpy(out.data(), &G<uint8_t>(lorry), pcmodel::kHeader);
    const auto put = [&](uint32_t at, uint32_t word) { std::memcpy(out.data() + at, &word, sizeof word); };
    put(kVertexCount, uint32_t(s.vertices.size()));
    put(kIndexCount, uint32_t(s.strip.size()));
    put(kGroupCount, uint32_t(s.groups.size()));
    put(kPaletteCount, 0), put(kShapeCount, 0), put(kShapeVertices, 0);
    const auto append = [&](const auto& v) {
        const auto* from = reinterpret_cast<const uint8_t*>(v.data());
        out.insert(out.end(), from, from + v.size() * sizeof v[0]);
    };
    append(s.vertices);
    out.resize(out.size() + 1);
    append(s.strip);
    out.resize(out.size() + 3);
    append(s.groups);
    return out;
}

// ---- in the level

constexpr uint32_t kCopies = 2;  // of the vertices: as the cab is lit, and warm
struct Level {
    uint32_t lorry = 0;  // the record he was made for, or was tried for
    uint32_t ours = 0;
    uint32_t vertex = 0, index = 0;
} g_level;
save::Keep g_keep{g_level};
pcmodel::Model g_model;  // its memory is kept from level to level

void Make(X86Context& ctx, uint32_t lorry) {
    g_level = {.lorry = lorry};
    game::MissionFigure man;
    Shape shape;
    if (!game::ReadMissionFigure(ctx, kManFile, kManItem, kManMesh, kManVertices, man) || !Sit(man, shape))
        return LOGW("lorry's driver: his mesh is not in the game's files, or not as expected");
    AddWheel(lorry, shape);
    g_model.mesh = Bytes(lorry, shape);
    g_model.tried = false, g_model.vertex_buffer = g_model.index_buffer = 0;
    const bool made = pcmodel::Build(ctx, g_model, kCopies, shape.slots);
    g_level.vertex = g_model.vertex_buffer, g_level.index = g_model.index_buffer;
    if (!made) return LOGW("lorry's driver: no room for him");
    const pcmodel::Layout l(g_model);
    for (uint32_t i = 0; i < l.count; i++)
        G<Vertex>(g_model.data + l.copies_at + l.copy_size + i * pcmodel::kVertexSize).colour = kWarmColour;
    g_level.ours = g_model.data;
    LOGR("lorry's driver: at the wheel");
}

}  // namespace

void game::NoteLorry(X86Context& ctx, uint32_t record) {
    if (!Is(record, kLorry)) return;
    const X86Context before = ctx;
    FetchMissionFigure(ctx, kManFile, kManItem);
    ctx = before;
}

uint32_t game::LorryDriver(X86Context& ctx, uint32_t mesh, bool warm) {
    if (R32(kLevel) != kExchangeGate) return 0;
    const uint32_t record = MeshRecord(mesh);
    if (!Is(record, kLorry)) return 0;
    if (g_level.lorry != record) {
        const X86Context before = ctx;
        FreeLorryDriver(ctx);
        Make(ctx, record);
        ctx = before;
    }
    if (!g_level.ours || !g_level.vertex) return 0;
    const pcmodel::Layout l(g_model);
    W32(kVertexBuffers + g_level.vertex * 0x24 + 4, g_level.ours + l.copies_at + (warm ? l.copy_size : 0));
    return g_level.ours;
}

void game::FreeLorryDriver(X86Context& ctx) {
    if (g_level.vertex || g_level.index) FreeMeshBuffers(ctx, g_level.vertex, g_level.index);
    g_level = {};
}

void game::ForgetLorryDriverBuffers() { g_level.vertex = g_level.index = 0; }

// Where bullets meet characters. A character's model is posed here as the game draws it (0x16C20) and the bullet's
// path tried against its triangles.
//
// The object's instance (+0xB8, +0x58 in) has the pose: a matrix a bone (+0x40, 0x3C apart, rows 0x10 apart), which
// 0xDD290 brings up to date. The model (+0x1C) has the bones' parents (+0x20, a byte a bone, its top bit set if the
// bone is used), their places at rest (+0x24) and the meshes (+4, count +0x28; the instance's +0x30 in the first's
// place). A mesh's record (from 0x2A0E68) has vertices of 32 bytes, a triangle strip for each of its groups, and the
// bones each group's vertices mean by their two numbers, which are places in the vertex shader's constants.
#include "game/character_hit.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "common/guest_call.h"
#include "core/log.h"
#include "game/bones.h"
#include "game/mp_bodies.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kObjects = 0x1DF34C;
constexpr uint32_t kNext = 0x14;
constexpr uint32_t kPosition = 0x24;  // the character's middle
constexpr uint32_t kInstanceHolder = 0xB8;
constexpr uint32_t kInstance = 0x58;  // in the holder
constexpr uint32_t kObjectData = 0xBC;
constexpr uint32_t kObjectType = 0xDB;
constexpr uint8_t kCharacter = 2;  // an NPC or a bot
constexpr uint8_t kPlayer = 3;
constexpr uint8_t kDeadPlayer = 0x12;
constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kHealth = 0x90;   // float, in the character's data
constexpr uint32_t kShooter = 0x24;  // in the shot's data
constexpr uint32_t kPlayers = 0x1F6654;
constexpr uint32_t kPlayerViews = 0x1F661C;
constexpr uint32_t kMostPlayers = 4;
constexpr uint32_t kViewPosition = 0xB8;
constexpr uint32_t kContactNormal = 0x10;
constexpr uint32_t kContactPosition = 0x38;
constexpr float kEyeHeight = 0.7f;  // over the middle

constexpr uint32_t kPose = 0xDD290;  // cdecl (object, instance, the skin's matrices too)
constexpr uint32_t kSkeletons = 0x1D7578;
constexpr uint32_t kMeshRecords = 0x2A0E68;
constexpr uint32_t kBoneConstants = 0x1B5208;  // the shader constant of each place in a group's bones
constexpr uint32_t kFirstConstant = 0x60;
constexpr uint32_t kPlaces = 53;
constexpr uint32_t kPaletteSize = 0x36;
constexpr uint32_t kVertices = 0x60;
constexpr uint32_t kVertexSize = 32;
constexpr uint32_t kMatrixSize = 0x3C;
constexpr uint32_t kMostBones = 128;

struct V {
    float x, y, z;
};
V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V operator*(V a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V Cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Length(V a) { return std::sqrt(Dot(a, a)); }
void Put(float out[3], V v) { out[0] = v.x, out[1] = v.y, out[2] = v.z; }

struct Path {
    V from, way;  // way is unit
    float length;
};

struct Crossing {
    float first = 1e9f, last = -1.0f;  // along the path
    V normal{};                        // where it goes in
};

// a vertex's first or second bone, as a number of the shader's, to its place in the group's bones; 0xFF for none
const uint8_t* PlaceOfConstant() {
    static uint8_t places[256];
    static const bool made = [] {
        std::fill(std::begin(places), std::end(places), uint8_t(0xFF));
        for (uint32_t i = 0; i < kPlaces; i++) places[uint8_t(R32(kBoneConstants + i * 4) + kFirstConstant)] = uint8_t(i);
        return true;
    }();
    (void)made;
    return places;
}

void TryTriangle(const Path& p, V a, V b, V c, Crossing& out) {
    V ab = b - a, ac = c - a;
    V h = Cross(p.way, ac);
    float det = Dot(ab, h);
    if (std::abs(det) < 1e-12f) return;
    V s = p.from - a;
    float u = Dot(s, h) / det;
    if (u < 0.0f || u > 1.0f) return;
    V q = Cross(s, ab);
    float v = Dot(p.way, q) / det;
    if (v < 0.0f || u + v > 1.0f) return;
    float t = Dot(ac, q) / det;
    if (t < 0.0f || t > p.length) return;
    out.last = std::max(out.last, t);
    if (t >= out.first) return;
    out.first = t;
    V n = Cross(ab, ac);
    n = n * (1.0f / std::max(Length(n), 1e-12f));
    out.normal = Dot(n, p.way) > 0.0f ? n * -1.0f : n;
}

struct Posed {
    V at;
    float u, v;
    uint16_t index;
};

// each(group, number, a, b, c) for a mesh's triangles as posed, all wound the same way; false if the mesh isn't laid out as characters' are
template <typename Each>
bool MeshTriangles(uint32_t record, uint32_t world, uint32_t rest, uint32_t bones, const Each& each) {
    uint32_t count = R32(record + 8), indices = R32(record + 0xC), groups = R32(record + 0x10);
    uint32_t group_table = R32(record + 0x54), palettes = R32(record + 0x58);
    uint32_t index_at = record + kVertices + count * kVertexSize;
    if (!count || count > 0x10000 || !groups || groups > 256 || !palettes) return false;
    if (group_table - (index_at + indices * 2) > 64) return false;
    const uint8_t* place = PlaceOfConstant();
    static std::vector<Posed> posed;
    uint32_t palette = 0, at = 0;
    for (uint32_t g = 0; g < groups; g++) {
        uint32_t group = group_table + g * 12;
        uint32_t strip = R32(group + 4) + 2;  // triangles and two
        if (uint8_t which = G<uint8_t>(group + 11)) palette = palettes + (which - 1u) * kPaletteSize;
        if (!palette || at + strip > indices) return false;
        posed.clear();
        for (uint32_t i = 0; i < strip; i++) {
            uint32_t v = G<uint16_t>(index_at + (at + i) * 2);
            if (v >= count) return false;
            uint32_t vertex = record + kVertices + v * kVertexSize;
            V local = G<V>(vertex), sum{};
            float first = float(G<uint16_t>(vertex + 30)) / 65535.0f;
            for (uint32_t b = 0; b < 2; b++) {
                float weight = b ? 1.0f - first : first;
                if (weight <= 0.0f) continue;
                uint8_t slot = place[G<uint8_t>(vertex + 28 + b)];
                uint32_t bone = slot < kPlaces ? G<uint8_t>(palette + slot) : 0xFFu;
                if (bone >= bones) return false;
                uint32_t m = world + bone * kMatrixSize;
                V q = local + G<V>(rest + bone * kMatrixSize + 0x30);
                sum = sum + (G<V>(m) * q.x + G<V>(m + 0x10) * q.y + G<V>(m + 0x20) * q.z + G<V>(m + 0x30)) * weight;
            }
            posed.push_back({sum, G<float>(vertex + 20), G<float>(vertex + 24), uint16_t(v)});
        }
        for (uint32_t i = 0; i + 2 < strip; i++) each(g, i, posed[i], posed[i + 1 + (i & 1)], posed[i + 2 - (i & 1)]);
        at += strip;
    }
    return true;
}

// the bones as rods, for a model the triangles couldn't be had from
void TryBones(const Path& p, uint32_t world, uint32_t parents, uint32_t bones, Crossing& out) {
    constexpr float kThick = 0.11f;
    for (uint32_t i = 0; i < bones; i++) {
        uint8_t parent = G<uint8_t>(parents + i);
        if (!(parent & 0x80) || (parent & 0x7F) >= bones) continue;
        V a = G<V>(world + i * kMatrixSize + 0x30), b = G<V>(world + (parent & 0x7Fu) * kMatrixSize + 0x30);
        for (int k = 0; k <= 4; k++) {
            V middle = a + (b - a) * (float(k) / 4.0f);
            float t = Dot(middle - p.from, p.way);
            V off = p.from + p.way * t - middle;
            float d2 = Dot(off, off);
            if (d2 > kThick * kThick) continue;
            float half = std::sqrt(kThick * kThick - d2);
            if (t - half < 0.0f || t - half > p.length) continue;
            out.last = std::max(out.last, t + half);
            if (t - half >= out.first) continue;
            out.first = t - half;
            out.normal = (p.from + p.way * out.first - middle) * (1.0f / kThick);
        }
    }
}

struct Pose {
    uint32_t instance, model, world, bones;
};

bool PoseOf(X86Context& ctx, uint32_t object, Pose& out) {
    uint32_t holder = R32(object + kInstanceHolder);
    if (!holder) return false;
    uint32_t instance = holder + kInstance;
    if (!(G<uint8_t>(instance + 0x50) & 1)) return false;
    uint32_t model = R32(instance + 0x1C), world = R32(instance + 0x40);
    uint32_t skeleton = model ? R32(kSkeletons + G<uint8_t>(model + 0x2C) * 4u) : 0;
    uint32_t bones = skeleton ? G<uint8_t>(skeleton + 2) : 0;
    if (!world || !bones || bones > kMostBones) return false;
    kernel::CallGuest(ctx, kPose, {object, instance, 0});
    out = {instance, model, world, bones};
    return true;
}

// each(mesh, group, number, a, b, c) for all of a character's triangles; false if none could be had
template <typename Each>
bool Triangles(const Pose& p, const Each& each) {
    bool any = false;
    for (uint32_t i = 0; i < G<uint8_t>(p.model + 0x28); i++) {
        uint32_t mesh = R32(R32(p.model + 4) + i * 4);
        if (i == 0 && R32(p.instance + 0x30)) mesh = R32(p.instance + 0x30);
        uint32_t record = mesh ? R32(kMeshRecords + R32(mesh + 4) * 4) : 0;
        if (!record) continue;
        auto with_mesh = [&](uint32_t g, uint32_t n, const Posed& a, const Posed& b, const Posed& c) {
            each(mesh, g, n, a, b, c);
        };
        if (MeshTriangles(record, p.world, R32(p.model + 0x24), p.bones, with_mesh)) any = true;
    }
    return any;
}

bool TryCharacter(X86Context& ctx, uint32_t object, const Path& path, Crossing& out) {
    Pose pose;
    if (!PoseOf(ctx, object, pose)) return false;
    bool meshes = Triangles(pose, [&](uint32_t, uint32_t, uint32_t, const Posed& a, const Posed& b, const Posed& c) {
        TryTriangle(path, a.at, b.at, c.at, out);
    });
    if (!meshes) {
        static int logged = 0;
        if (logged++ < 4) LOGR("character hit: model %08X has no triangles to try, its bones are used", pose.model);
        TryBones(path, pose.world, R32(pose.model + 0x20), pose.bones, out);
    }
    return out.last >= 0.0f;
}

// from the shooter's eye to the contact; false if who shot isn't known
bool PathOf(uint32_t shot, uint32_t contact, Path& path, uint32_t& shooter) {
    uint32_t data = shot ? R32(shot + kObjectData) : 0;
    shooter = data ? R32(data + kShooter) : 0;
    if (!shooter) return false;
    uint32_t view = 0;
    for (uint32_t i = 0; i < kMostPlayers; i++) {
        if (shooter == R32(kPlayers + i * 4)) view = R32(kPlayerViews + i * 4);
    }
    path.from = view ? G<V>(view + kViewPosition) : G<V>(shooter + kPosition) + V{0.0f, kEyeHeight, 0.0f};
    V way = G<V>(contact + kContactPosition) - path.from;
    path.length = Length(way);
    if (path.length < 0.01f) return false;
    path.way = way * (1.0f / path.length);
    return true;
}

void Fill(game::Wound& wound, const Path& path, const Crossing& c) {
    Put(wound.at, path.from + path.way * c.first);
    Put(wound.normal, c.normal);
    Put(wound.shot, path.way);
    wound.through = c.last > c.first + 0.02f;
    Put(wound.exit, path.from + path.way * c.last);
}

}  // namespace

bool game::IsCharacter(uint32_t object) {
    uint8_t type = G<uint8_t>(object + kObjectType);
    return type == kCharacter || (R32(kMultiplayer) && (type == kPlayer || type == kDeadPlayer));
}

bool game::IsDeadCharacter(uint32_t object) {
    uint8_t type = G<uint8_t>(object + kObjectType);
    if (type == kDeadPlayer) return R32(kMultiplayer) != 0;
    uint32_t data = R32(object + kObjectData);
    return type == kCharacter && data && G<float>(data + kHealth) <= 0.0f;
}

game::Wound game::WoundOf(X86Context& ctx, uint32_t shot, uint32_t contact, uint32_t character) {
    constexpr float kPast = 0.9f;  // the contact may be short of the model
    V normal = G<V>(contact + kContactNormal);
    Wound wound{};
    Put(wound.at, G<V>(contact + kContactPosition));
    Put(wound.normal, normal);
    Put(wound.shot, normal * -1.0f);
    Path path;
    uint32_t shooter;
    if (!PathOf(shot, contact, path, shooter)) return wound;
    Put(wound.shot, path.way);
    path.length += kPast;
    Crossing c;
    if (TryCharacter(ctx, character, path, c)) Fill(wound, path, c);
    return wound;
}

bool game::ShotLine(uint32_t shot, uint32_t contact, float from[3], float way[3], float& length) {
    Path path;
    uint32_t shooter;
    if (!contact || !PathOf(shot, contact, path, shooter)) return false;
    Put(from, path.from);
    Put(way, path.way);
    length = path.length;
    return true;
}

bool game::ShotThroughBody(X86Context& ctx, uint32_t shot, uint32_t contact, Wound& wound, uint32_t& struck) {
    constexpr float kReach = 1.5f;   // a body's furthest from its middle
    constexpr float kSunk = 0.04f;   // a body lies a little into the floor
    Path path;
    uint32_t shooter;
    if (!PathOf(shot, contact, path, shooter)) return false;
    path.length += kSunk;
    Crossing best;
    uint32_t body = 0;
    auto look = [&](uint32_t object) {
        V place = G<V>(object + kPosition);
        BodyPlace(object, &place.x);
        V middle = place - path.from;
        V off = middle - path.way * std::clamp(Dot(middle, path.way), 0.0f, path.length);
        if (Dot(off, off) > kReach * kReach) return;
        Crossing c;
        if (!TryCharacter(ctx, object, path, c) || c.first >= best.first) return;
        best = c;
        body = object;
    };
    for (uint32_t object = R32(kObjects); object; object = R32(object + kNext)) {
        if (object != shooter && IsDeadCharacter(object)) look(object);
    }
    EachPlayerBody(look);
    if (!body) return false;
    wound = {};
    Fill(wound, path, best);
    wound.body = true;
    struck = body;
    return true;
}

int game::FirstMeeting(X86Context& ctx, uint32_t character, const float from[3], std::span<const std::array<float, 3>> ways,
                       float reach, Wound& wound) {
    Pose pose;
    if (ways.empty() || !PoseOf(ctx, character, pose)) return -1;
    struct Tri {
        V a, b, c;
    };
    static std::vector<Tri> tris;
    tris.clear();
    bool meshes = Triangles(pose, [&](uint32_t, uint32_t, uint32_t, const Posed& a, const Posed& b, const Posed& c) {
        tris.push_back({a.at, b.at, c.at});
    });
    for (size_t i = 0; i < ways.size(); i++) {
        Path path{{from[0], from[1], from[2]}, {ways[i][0], ways[i][1], ways[i][2]}, reach};
        Crossing c;
        if (meshes) {
            for (const Tri& t : tris) TryTriangle(path, t.a, t.b, t.c, c);
        } else {
            TryBones(path, pose.world, R32(pose.model + 0x20), pose.bones, c);
        }
        if (c.last < 0.0f) continue;
        wound = {};
        Fill(wound, path, c);
        wound.through = false;
        return int(i);
    }
    return -1;
}

bool game::PlaceOnBone(X86Context& ctx, uint32_t character, const float at[3], const float normal[3], BonePlace& out) {
    Pose pose;
    if (!PoseOf(ctx, character, pose)) return false;
    const uint32_t parents = R32(pose.model + 0x20);
    const bones::V p{at[0], at[1], at[2]}, n{normal[0], normal[1], normal[2]};
    float nearest = 1e9f;
    for (uint32_t i = 0; i < pose.bones; i++) {
        if (!(G<uint8_t>(parents + i) & 0x80)) continue;
        const bones::M m = bones::Load(pose.world + i * kMatrixSize);
        const float d = bones::Length(p - m.t);
        bones::M inverse;
        if (d >= nearest || !bones::Inverse(m, inverse)) continue;
        nearest = d;
        const bones::V local = bones::Turned(p, inverse) + inverse.t, way = bones::Turned(n, inverse);
        out = {i, {local.x, local.y, local.z}, {way.x, way.y, way.z}};
    }
    return nearest < 1e9f;
}

bool game::PlaceNow(X86Context& ctx, uint32_t character, const BonePlace& place, float at[3], float normal[3]) {
    Pose pose;
    if (!PoseOf(ctx, character, pose) || place.bone >= pose.bones) return false;
    const bones::M m = bones::Load(pose.world + place.bone * kMatrixSize);
    const bones::V p = bones::Turned({place.at[0], place.at[1], place.at[2]}, m) + m.t;
    const bones::V n = bones::Unit(bones::Turned({place.normal[0], place.normal[1], place.normal[2]}, m));
    if (!bones::Finite(p) || !bones::Finite(n)) return false;
    at[0] = p.x, at[1] = p.y, at[2] = p.z;
    normal[0] = n.x, normal[1] = n.y, normal[2] = n.z;
    return true;
}

void game::TrianglesNear(X86Context& ctx, uint32_t character, const float at[3], float reach,
                         const std::function<void(const SkinTriangle&)>& each) {
    Pose pose;
    if (!PoseOf(ctx, character, pose)) return;
    V middle{at[0], at[1], at[2]};
    Triangles(pose, [&](uint32_t mesh, uint32_t group, uint32_t number, const Posed& a, const Posed& b, const Posed& c) {
        auto outside = [&](float m, float x, float y, float z) {
            return std::max({x, y, z}) < m - reach || std::min({x, y, z}) > m + reach;
        };
        if (outside(middle.x, a.at.x, b.at.x, c.at.x) || outside(middle.y, a.at.y, b.at.y, c.at.y) ||
            outside(middle.z, a.at.z, b.at.z, c.at.z)) {
            return;
        }
        SkinTriangle t{.mesh = mesh, .group = group, .number = number};
        const Posed* corners[] = {&a, &b, &c};
        for (int i = 0; i < 3; i++) {
            Put(t.at[i], corners[i]->at);
            t.index[i] = corners[i]->index;
            t.uv[i][0] = corners[i]->u, t.uv[i][1] = corners[i]->v;
        }
        each(t);
    });
}

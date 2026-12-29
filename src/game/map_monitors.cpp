// The glasses are found in the meshes as they are loaded, by their textures' names: a whole flat patch of a texture that is
// a screen, or the parts of one that has a whole console on it. Which textures, and which parts, were read off the levels'
// own files.
#include "game/map_monitors.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iterator>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "common/options.h"
#include "d3d/wall_light.h"
#include "game/broken_draws.h"
#include "game/countdown_screens.h"
#include "game/drawn_texture.h"
#include "game/gadget_body.h"
#include "game/level_start.h"
#include "game/pc_maps.h"
#include "game/pc_sight.h"
#include "game/screen_breaks.h"
#include "kernel/memory.h"

namespace {

using bones::V;
using game::Broken;
using game::BrokenLayer;
using game::Pane;
using kernel::G;
using kernel::R32;

constexpr uint32_t kLevel = 0x1F658C, kBorrowed = 0x07000026;  // the level that maps from elsewhere are played as
constexpr uint32_t kItemMesh = 4, kMeshCount = 0x800;
constexpr uint32_t kVertexCount = 0x08, kIndexCount = 0x0C, kGroupCount = 0x10, kGroups = 0x54, kVertices = 0x60;
constexpr uint32_t kGroupSize = 12, kGroupTriangles = 4;

// ---- the textures

struct Part {
    float left, top, right, bottom;
};
struct Kind {
    std::string_view name;
    uint32_t first, last;     // levels, 0 for the maps from elsewhere
    std::span<const Part> parts = {};  // none: a patch of it is a screen
    float round = 0;          // its corners, of its height
    bool domed = false;       // old glass, not quite flat
    bool consoles = false;    // Sub Pen's: those in a desk's top as well, and one narrower at its head
};

constexpr Part kWallA[] = {{.12f, .045f, .475f, .25f}, {.515f, .045f, .885f, .25f}};
constexpr Part kWallG[] = {{.12f, .085f, .475f, .29f}, {.525f, .085f, .885f, .29f}, {.12f, .455f, .475f, .66f}, {.525f, .455f, .885f, .66f}};
constexpr Part kIsle13[] = {{.245f, .165f, .45f, .315f}, {.541f, .03f, .63f, .105f}, {.655f, .03f, .80f, .115f}};
constexpr Part kIsle21[] = {{.092f, .054f, .295f, .235f}, {.658f, .054f, .86f, .235f}};
constexpr Part kIsle27[] = {{.067f, .047f, .377f, .267f}, {.631f, .047f, .941f, .267f}};
constexpr Part kIsle31[] = {{.065f, .052f, .36f, .268f}, {.635f, .052f, .935f, .268f}};
constexpr Part kMissile[] = {{.033f, .040f, .204f, .154f}, {.348f, .040f, .517f, .154f}, {.666f, .040f, .837f, .154f}};
constexpr Part kServer[] = {{.331f, .195f, .502f, .283f}};
constexpr Part kNotebook[] = {{.046f, .067f, .617f, .433f}};
constexpr Part kPc[] = {{.047f, .55f, .532f, .97f}};
constexpr Part kOldServer[] = {{.036f, .544f, .302f, .728f}};
constexpr Part kWallTv[] = {{.01f, .01f, .99f, .55f}};

constexpr Kind kKinds[] = {
    {"ANIM1", 0x23, 0x23},
    {"ice_static", 0x09, 0x13},
    {"glass_phoenix_compscreen", 0x09, 0x13},
    {"ICE_screen", 0x09, 0x13},
    {"GLASS_screen02", 0x0D, 0x0D},
    {"GLASS_laptop", 0x0C, 0x0D},
    {"GENERIC_worldsmall", 0x04, 0x04},
    {"GENERIC_sub", 0x25, 0x25, {}, 0, false, true},
    {"GENERIC_subRED", 0x25, 0x25, {}, 0, false, true},
    {"GENERIC_subcharts", 0x25, 0x25, {}, 0, false, true},
    {"GENERIC_subchartsRED", 0x25, 0x25, {}, 0, false, true},
    {"GENERIC_bluescreen", 0x25, 0x25},
    {"ice_monitor_exitdoorlocked", 0x09, 0x13},
    {"ice_monitor_exitdoorunlocked", 0x09, 0x13},
    {"ice_monitor_liftclosed", 0x09, 0x13},
    {"ice_monitor_liftopen", 0x09, 0x13},
    {"ice_monitor_shutterclosed", 0x09, 0x13},
    {"ice_monitor_shutteropen", 0x09, 0x13},
    // the PC version's maps
    {"flat_monitor_screen", 0, 0},
    {"flat_monitor_screen_02", 0, 0},
    {"pc_screen04", 0, 0},
    {"security_mon_a", 0, 0, kWallA, .1f},
    {"security_mon_g", 0, 0, kWallG},
    {"isle_console1_3", 0, 0, kIsle13, .08f},
    {"isle_console2_1", 0, 0, kIsle21, .12f},
    {"isle_console2_7", 0, 0, kIsle27},
    {"isle_console3_1", 0, 0, kIsle31},
    {"misslieconsole", 0, 0, kMissile, .25f},
    {"server", 0, 0, kServer},
    // RetroWars's
    {"ob_notebook", 0, 0, kNotebook},
    {"ob_fm105_pc", 0, 0, kPc},
    {"fm105_server", 0, 0, kOldServer, .15f, true},
    {"ob_pdplcd", 0, 0, kWallTv},
};

// a map's walls that light lies on have a number before their own names (wall_light.h)
std::string_view WithoutNumber(std::string_view name) {
    const std::string_view lit = gpu::wall_light::kName;
    if (!name.starts_with(lit)) return name;
    const size_t end = name.find('_', lit.size());
    return end == name.npos ? name : name.substr(end + 1);
}

bool Lit(uint16_t slot) {
    const uint32_t record = R32(game::kTextureRecords + slot * 4);
    return gpu::wall_light::Loaded() && game::TextureName(record).starts_with(gpu::wall_light::kName);
}

const Kind* KindOf(uint16_t slot) {
    if (slot >= game::kTextureRecordCount) return nullptr;
    const std::string_view name = WithoutNumber(game::TextureName(R32(game::kTextureRecords + slot * 4)));
    if (name.empty()) return nullptr;
    const uint32_t now = R32(kLevel);
    const bool elsewhere = now == kBorrowed && (game::PcMapNumber() || game::OnCustomMap());
    for (const Kind& k : kKinds) {
        if (k.name != name) continue;
        if (k.first ? !elsewhere && now >> 24 == kBorrowed >> 24 && (now & 0xFFFFFF) >= k.first && (now & 0xFFFFFF) <= k.last : elsewhere) return &k;
    }
    return nullptr;
}

// ---- the glasses of a mesh

struct Uv {
    double u, v;
};
struct Corner {
    V at;
    uint32_t normal, colour;
    float u, v;
};
static_assert(sizeof(Corner) == 28);
using Triangle = std::array<Corner, 3>;

struct D3 {
    double x, y, z;
};
D3 Wide(V a) { return {a.x, a.y, a.z}; }

// how a texture lies on a flat patch of a mesh
struct Laid {
    D3 u, v, from;  // where a step across and down the picture goes, and where its corner is
    V normal;       // to the side it is seen from

    V At(double a, double b) const {
        return {float(from.x + u.x * a + v.x * b), float(from.y + u.y * a + v.y * b), float(from.z + u.z * a + v.z * b)};
    }
};

bool LaidOf(const Triangle& t, Laid& out) {
    const V n = bones::Cross(t[1].at - t[0].at, t[2].at - t[0].at);
    const double a = double(t[1].u) - t[0].u, b = double(t[1].v) - t[0].v, c = double(t[2].u) - t[0].u, d = double(t[2].v) - t[0].v;
    const double area = a * d - b * c;
    if (bones::Length(n) < 1e-7f || std::abs(area) < 1e-9) return false;
    const D3 p = Wide(t[0].at), q = Wide(t[1].at), r = Wide(t[2].at);
    const auto along = [&](double p0, double q0, double r0, double& u, double& v, double& from) {
        const double e = q0 - p0, f = r0 - p0;
        u = (d * e - b * f) / area, v = (a * f - c * e) / area;
        from = p0 - u * t[0].u - v * t[0].v;
    };
    along(p.x, q.x, r.x, out.u.x, out.v.x, out.from.x);
    along(p.y, q.y, r.y, out.u.y, out.v.y, out.from.y);
    along(p.z, q.z, r.z, out.u.z, out.v.z, out.from.z);
    out.normal = bones::Unit(n) * -1.0f;
    return true;
}

struct Patch {
    Laid laid;
    std::vector<Triangle> triangles;
};

// how much of each corner a place in the picture has, if it is in the triangle
bool Shares(const Triangle& t, double u, double v, double (&share)[3]) {
    const double a = double(t[1].u) - t[0].u, b = double(t[1].v) - t[0].v, c = double(t[2].u) - t[0].u, d = double(t[2].v) - t[0].v;
    const double area = a * d - b * c, x = u - t[0].u, y = v - t[0].v;
    if (std::abs(area) < 1e-12) return false;
    share[1] = (x * d - y * c) / area, share[2] = (a * y - b * x) / area, share[0] = 1 - share[1] - share[2];
    constexpr double kEdge = -1e-4;
    return share[0] >= kEdge && share[1] >= kEdge && share[2] >= kEdge;
}
const Triangle* On(const Patch& p, double u, double v, double (&share)[3]) {
    for (const Triangle& t : p.triangles)
        if (Shares(t, u, v, share)) return &t;
    return nullptr;
}

struct Glass {
    Pane pane;
    uint32_t group = 0;            // of the mesh: its texture is asked for each time
    uint32_t vertex = 0;           // one of its own, and where that was in the picture: the terminals' pages move some
    float u = 0, v = 0;
    uint32_t triangle = 0;         // where one of its own is in the mesh's indices
    float round = 0;               // its corners, of its height
    bool wraps = false;            // nothing else is beside its picture
    size_t screen = size_t(-1);    // screen_breaks.h's, where it was last
};

uint32_t LightOn(const Patch& p, double u, double v, bool lit) {
    double share[3];
    const Triangle* t = On(p, u, v, share);
    if (!t) return p.triangles[0][0].colour;
    if (lit) {  // the corners' colours are places in the light's picture
        float x = 0, y = 0;
        for (size_t i = 0; i < 3; i++) {
            const uint32_t c = (*t)[i].colour;
            x += float(share[i]) * float(c >> 8 & 0xFFFF) / 65535.0f;
            y += float(share[i]) * float((c & 0xFF) << 8 | c >> 24) / 65535.0f;
        }
        return gpu::wall_light::At(x, y);
    }
    uint32_t mixed = 0;
    for (int b = 0; b < 32; b += 8) {
        double c = 0;
        for (size_t i = 0; i < 3; i++) c += share[i] * double((*t)[i].colour >> b & 0xFF);
        mixed |= uint32_t(std::clamp(c, 0.0, 255.0)) << b;
    }
    return mixed;
}

// a part of the picture as a glass, if it is one's size
void Put(std::vector<Glass>& to, const Patch& p, Part r, uint32_t group, uint32_t vertex, uint32_t triangle, bool wraps, const Kind& kind, bool lit) {
    constexpr float kLeast = 0.12f, kMost = 3, kOver = 0.0015f, kDome = 0.03f, kSame = 0.05f;
    const bool domed = kind.domed;
    Glass g{.group = group, .vertex = vertex, .u = p.triangles[0][0].u, .v = p.triangles[0][0].v, .triangle = triangle, .round = kind.round, .wraps = wraps};
    std::array<V, 4>& c = g.pane.corners;
    c = {p.laid.At(r.left, r.top), p.laid.At(r.right, r.top), p.laid.At(r.right, r.bottom), p.laid.At(r.left, r.bottom)};
    if (kind.consoles) {  // the picture's own corners
        const Uv at[] = {{r.left, r.top}, {r.right, r.top}, {r.right, r.bottom}, {r.left, r.bottom}};
        for (size_t i = 0; i < 4; i++)
            for (const Triangle& t : p.triangles)
                for (const Corner& corner : t)
                    if (std::abs(corner.u - at[i].u) + std::abs(corner.v - at[i].v) < 1e-3) c[i] = corner.at;
    }
    if (domed) {  // each corner where its own part of the glass has it
        const float in = 0.03f * (r.right - r.left);
        const Uv at[] = {{r.left + in, r.top + in}, {r.right - in, r.top + in}, {r.right - in, r.bottom - in}, {r.left + in, r.bottom - in}};
        for (size_t i = 0; i < 4; i++) {
            double share[3];
            const Triangle* t = On(p, at[i].u, at[i].v, share);
            if (!t) return;
            c[i] = (*t)[0].at * float(share[0]) + (*t)[1].at * float(share[1]) + (*t)[2].at * float(share[2]);
        }
        r = {r.left + in, r.top + in, r.right - in, r.bottom - in};
    }
    const float wide = bones::Length(c[1] - c[0]), high = bones::Length(c[3] - c[0]);
    if (std::min(wide, high) < kLeast || std::max(wide, high) > kMost) return;
    V facing = bones::Unit(bones::Cross(c[1] - c[0], c[0] - c[3]));
    if (bones::Dot(facing, p.laid.normal) < 0) {  // the level has its picture turned over
        std::swap(c[0], c[1]), std::swap(c[2], c[3]), std::swap(r.left, r.right);
        facing = facing * -1.0f;
    }
    for (V& corner : c) corner = corner + facing * (domed ? kDome : kOver);
    g.pane.picture = {r.left, r.top, r.right, r.bottom};
    g.pane.normal = p.triangles[0][0].normal;
    g.pane.colour = LightOn(p, (r.left + r.right) / 2, (r.top + r.bottom) / 2, lit);
    // of a picture and the static over it, the one in front
    const V middle = (c[0] + c[2]) * 0.5f;
    for (Glass& other : to) {
        const V apart = middle - (other.pane.corners[0] + other.pane.corners[2]) * 0.5f;
        if (bones::Length(apart) > kSame) continue;
        if (bones::Dot(apart, facing) > 0) other = g;
        return;
    }
    to.push_back(g);
}

void Glasses(std::vector<Glass>& to, const Patch& p, const Kind& kind, uint32_t group, uint32_t vertex, uint32_t triangle, bool lit) {
    constexpr float kLies = 0.8f;
    if (!kind.consoles && std::abs(p.laid.normal.y) > kLies) return;
    float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f, covered = 0;
    for (const Triangle& t : p.triangles) {
        for (const Corner& c : t) left = std::min(left, c.u), right = std::max(right, c.u), top = std::min(top, c.v), bottom = std::max(bottom, c.v);
        covered += std::abs((t[1].u - t[0].u) * (t[2].v - t[0].v) - (t[1].v - t[0].v) * (t[2].u - t[0].u)) / 2;
    }
    if (kind.parts.empty()) {
        constexpr float kFills = 0.6f, kAll = 0.9f;
        if (covered > kFills * (right - left) * (bottom - top)) Put(to, p, {left, top, right, bottom}, group, vertex, triangle, right - left > kAll, kind, lit);
        return;
    }
    for (const Part& part : kind.parts) {
        for (float u = std::floor(left - part.left); u <= right - part.left; u++) {
            for (float v = std::floor(top - part.top); v <= bottom - part.top; v++) {
                const Part r{part.left + u, part.top + v, part.right + u, part.bottom + v};
                int in = 0;
                double share[3];
                for (int i = 1; i < 6; i++)
                    for (int j = 1; j < 6; j++) in += On(p, r.left + (r.right - r.left) * float(i) / 6, r.top + (r.bottom - r.top) * float(j) / 6, share) != nullptr;
                if (in >= 13) Put(to, p, r, group, vertex, triangle, false, kind, lit);  // the most of it, and only once
            }
        }
    }
}

// where a mesh keeps its indices, 0 for one that does not keep them as the levels' do
uint32_t StripOf(uint32_t record) {
    const uint32_t table = R32(record + kGroups), strip = table - 2 - R32(record + kIndexCount) * 2;
    return table && strip - (record + kVertices + R32(record + kVertexCount) * uint32_t(sizeof(Corner))) <= 16 ? strip : 0;
}

std::vector<Glass> Find(uint32_t record) {
    std::vector<Glass> found;
    const uint32_t vertices = R32(record + kVertexCount), indices = R32(record + kIndexCount), groups = R32(record + kGroupCount), table = R32(record + kGroups);
    const uint32_t strip = StripOf(record);
    if (!strip || !indices || groups > 0x400) return found;
    // what cannot be seen from here is left out of them now
    const std::span<const uint16_t> whole = game::WholeIndices(record);
    const auto index = [&](uint32_t i) { return uint32_t(i < whole.size() ? whole[i] : G<uint16_t>(strip + i * 2)); };
    uint32_t next = 0;
    for (uint32_t i = 0; i < groups; i++) {
        const uint32_t group = table + i * kGroupSize, triangles = R32(group + kGroupTriangles), first = next;
        next += triangles + 2;
        const uint16_t slot = G<uint16_t>(group);
        const Kind* kind = KindOf(slot);
        if (!kind) continue;
        if (next > indices) break;
        std::vector<Patch> patches;
        std::vector<std::array<uint32_t, 2>> of;  // a vertex and a triangle of each
        for (uint32_t t = first; t < first + triangles; t++) {
            uint32_t n[3] = {index(t), index(t + 1), index(t + 2)};
            if ((t - first) % 2) std::swap(n[1], n[2]);
            if (n[0] >= vertices || n[1] >= vertices || n[2] >= vertices) continue;
            Triangle tri;
            for (size_t c = 0; c < 3; c++) tri[c] = G<Corner>(record + kVertices + n[c] * uint32_t(sizeof(Corner)));
            Laid laid;
            if (!LaidOf(tri, laid)) continue;
            const float near = kind->consoles ? 0.3f : kind->domed ? 0.08f : 0.01f, turned = kind->domed ? 0.9f : 0.99f;
            Patch* p = nullptr;
            for (Patch& q : patches) {
                if (bones::Dot(q.laid.normal, laid.normal) < turned) continue;
                if (!std::ranges::all_of(tri, [&](const Corner& c) { return bones::Length(q.laid.At(c.u, c.v) - c.at) < near; })) continue;
                p = &q;
                break;
            }
            if (!p) p = &patches.emplace_back(Patch{laid, {}}), of.push_back({n[0], t});
            p->triangles.push_back(tri);
        }
        for (size_t p = 0; p < patches.size(); p++) Glasses(found, patches[p], *kind, i, of[p][0], of[p][1], Lit(slot));
    }
    return found;
}

struct Mesh {
    uint32_t record = 0;
    std::vector<Glass> glasses;
};
std::vector<Mesh> g_meshes;
std::unordered_set<uint32_t> g_games;  // the items that the game itself breaks
uint32_t g_level = 0;                  // LevelStarts() of both

void Fresh() {
    if (g_level == game::LevelStarts() && !g_meshes.empty()) return;
    constexpr uint32_t kFirstThing = 0x1DF34C, kNextThing = 0x14, kThingKind = 0xDB, kThingItem = 0xB4;
    constexpr uint8_t kGlass = 0x20, kExplodes = 0x21;
    g_level = game::LevelStarts();
    g_meshes.assign(kMeshCount, {});
    g_games.clear();
    for (uint32_t t = R32(kFirstThing); t; t = R32(t + kNextThing))
        if (const uint8_t kind = G<uint8_t>(t + kThingKind); kind == kGlass || kind == kExplodes) g_games.insert(R32(t + kThingItem));
}

const Corner& VertexOf(const Mesh& m, const Glass& g) { return G<Corner>(m.record + kVertices + g.vertex * uint32_t(sizeof(Corner))); }

// whether it is left out of the mesh now, being out of sight
bool LeftOut(const Mesh& m, const Glass& g) {
    const uint32_t at = StripOf(m.record) + g.triangle * 2;
    return G<uint16_t>(at) == G<uint16_t>(at + 2);
}

// a layer of strips across a glass, cut to its round corners
void Round(BrokenLayer& layer, const Glass& g) {
    if (!g.round) return;
    const std::array<V, 4>& c = g.pane.corners;
    const V across = c[1] - c[0], down = c[3] - c[0];
    const float high = bones::Length(down), radius = g.round * high, wide = bones::Length(across);
    const auto in = [&](float y) {  // how far the edge is from the side there, of the width
        const float off = radius - std::min(y, 1 - y) * high;
        return off <= 0 ? 0 : (radius - std::sqrt(std::max(radius * radius - off * off, 0.0f))) / wide;
    };
    for (size_t q = 0; q + 3 < layer.vertices.size(); q += 4) {  // lower left, upper left, lower right, upper right
        for (size_t i = 0; i < 2; i++) {
            BrokenLayer::Vertex &left = layer.vertices[q + i], &right = layer.vertices[q + i + 2];
            const float part = in(std::clamp(bones::Dot(left.at - c[0], down) / bones::Dot(down, down), 0.0f, 1.0f));
            const V step = (right.at - left.at) * part;
            const float u = (right.u - left.u) * part, v = (right.v - left.v) * part;
            left.at = left.at + step, right.at = right.at - step;
            left.u += u, right.u -= u, left.v += v, right.v -= v;
        }
    }
}

// a dead glass, in strips where its corners are round
BrokenLayer Dead(const Glass& g) {
    const Pane whole{.corners = g.pane.corners, .normal = g.pane.normal, .colour = 0xFF808080};
    BrokenLayer one = game::Whole(whole, 0);
    if (!g.round || one.vertices.size() != 4) return one;
    constexpr float kEdges[] = {0, 0.1f, 0.35f, 1};  // of the round part
    std::vector<float> at;
    for (const float e : kEdges) at.push_back(e * g.round);
    for (size_t i = std::size(kEdges); i-- > 0;) at.push_back(1 - kEdges[i] * g.round);
    BrokenLayer all;
    const auto between = [](const BrokenLayer::Vertex& a, const BrokenLayer::Vertex& b, float t) {
        return BrokenLayer::Vertex{bones::Mix(a.at, b.at, t), a.normal, a.colour, a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t};
    };
    const auto& v = one.vertices;
    for (size_t i = 0; i + 1 < at.size(); i++)
        for (const auto& corner : {between(v[1], v[0], at[i + 1]), between(v[1], v[0], at[i]), between(v[3], v[2], at[i + 1]), between(v[3], v[2], at[i])}) all.vertices.push_back(corner);
    Round(all, g);
    return all;
}

// ---- drawing: all the broken screens of a mesh together, as many quads a record as it takes

struct Draws {
    X86Context& ctx;
    std::vector<uint32_t>& records;

    struct Batch {
        BrokenLayer layer;
        game::Blend blend;
        uint16_t slot;
    };
    std::vector<Batch> batches = {};

    void Add(const BrokenLayer& l, game::Blend blend, uint16_t slot) {
        if (l.vertices.empty()) return;
        for (Batch& b : batches) {
            if (b.blend != blend || b.slot != slot || b.layer.vertices.size() + l.vertices.size() > BrokenLayer::kVertices) continue;
            b.layer.vertices.insert(b.layer.vertices.end(), l.vertices.begin(), l.vertices.end());
            return;
        }
        batches.push_back({l, blend, slot});
    }
    void Finish() {
        for (const game::Blend blend : {game::Blend::Opaque, game::Blend::Taken, game::Blend::Added})
            for (const Batch& b : batches)
                if (b.blend == blend)
                    if (const uint32_t ours = game::BrokenRecord(ctx, b.layer, blend, b.slot, records.size())) records.push_back(ours);
    }
};

}  // namespace

std::span<const uint32_t> game::MapMonitors(X86Context& ctx, uint32_t item, uint32_t matrix, std::span<const uint32_t> before) {
    if (!item || !Opt().modern_terminals) return {};
    const uint32_t mesh = R32(item + kItemMesh);
    if (mesh >= kMeshCount) return {};
    Fresh();
    Mesh& m = g_meshes[mesh];
    if (const uint32_t record = MeshRecord(mesh); m.record != record) m = {record, record ? Find(record) : std::vector<Glass>{}};
    if (m.glasses.empty() || !BrokenPicturesHere() || g_games.contains(item)) return {};
    const Glass& first = m.glasses[0];
    if (const Corner& now = VertexOf(m, first); now.u != first.u || now.v != first.v) m.glasses = Find(m.record);
    bool any = false;
    for (Glass& g : m.glasses) any |= StateOf(g.screen = SeeScreen(g.pane, matrix, item, g.screen, true)) != Broken::No;
    if (!any) return {};

    constexpr float kDarkOver = 0.004f, kLightOver = 0.005f;
    static std::vector<uint32_t> records;
    records.assign(1, m.record);
    if (!before.empty()) records.assign(before.begin(), before.end());
    StartBroken(m.record);
    Draws draws{ctx, records};
    for (const Glass& g : m.glasses) {
        const Broken state = StateOf(g.screen);
        if (state == Broken::No || LeftOut(m, g)) continue;
        const bool dead = state == Broken::Dead;
        if (dead) {
            draws.Add(Dead(g), Blend::Opaque, BrokenPicture(ctx, BrokenShows::Dead));
        } else {
            BrokenLayer torn = Torn(g.screen, g.pane, g.pane);
            const auto [left, right] = std::minmax(g.pane.picture[0], g.pane.picture[2]);
            if (!g.wraps) for (auto& v : torn.vertices) v.u = std::clamp(v.u, left, right);  // something else is beside it
            Round(torn, g);
            draws.Add(torn, Blend::Opaque, G<uint16_t>(R32(m.record + kGroups) + g.group * kGroupSize));
        }
        draws.Add(Cracks(g.screen, g.pane, kDarkOver, dead ? 0.35f : 1), Blend::Taken, BrokenPicture(ctx, BrokenShows::Dark));
        draws.Add(Cracks(g.screen, g.pane, kLightOver, dead ? 0.62f : 0.9f), Blend::Added, BrokenPicture(ctx, BrokenShows::Light));
    }
    draws.Finish();
    return records;
}

void game::ForgetMapMonitors() { g_meshes.clear(); }

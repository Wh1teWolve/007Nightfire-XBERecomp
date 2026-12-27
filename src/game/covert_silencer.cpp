#include "game/covert_silencer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <cstddef>
#include <map>
#include <string_view>
#include <utility>
#include <vector>

#include "common/save_keep.h"
#include "core/log.h"
#include "game/pc_guns.h"
#include "game/pc_model.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using pcmodel::kHeader;
using pcmodel::kVertexSize;

constexpr uint32_t kMeshes = 0x2A0E68, kTableSize = 0x800;
constexpr uint32_t kCount = 0x08, kIndexCount = 0x0C, kGroupCount = 0x10, kName = 0x2C, kGroups = 0x54;  // in a record
constexpr uint32_t kGroupSize = 12, kTriangles = 4;
constexpr uint32_t kNormal = 12;  // in a vertex
constexpr uint32_t kVertices = 1658, kIndices = 2548, kGroupsOfIt = 10;  // in a mission twice, for a pass of shine
constexpr int kMostCopies = 2;

// along the gun, in metres: where the barrel comes out of the rifle, meets the slope and the slope the tube, and the end
constexpr float kRings[] = {0.310f, 0.624f, 0.639f, 1.119f};
constexpr float kAxisHeight = 0.074f, kWidest = 0.05f, kNear = 0.002f;
constexpr int kSides = 8, kOfEach = kSides * 2;  // triangles of the barrel, the slope and the tube

// RetroWars's AI AW parts in place of its own, each all corners in a box: up from, and from the back to the front
struct Box {
    float above, behind, ahead;
    bool Has(float y, float z) const { return y > above && z > behind && z < ahead; }
};
// its own scope, above its rings' stands; the top of the block over its bolt, inside the AI AW's, its black sides below
// staying where the AI AW's green was; and behind that block its bolt channel, which would stand out by the AI AW's bolt,
// but for its floor. Its white frame (its third picture) stays all of it.
constexpr Box kOwnScope{0.12f, -0.6f, 0.4f}, kOwnBlock{0.076f, -0.47f, -0.165f}, kOwnBack{0.055f, -0.47f, -0.4f};
constexpr uint32_t kWhiteFrame = 2;  // of its groups, in each copy
// the AI AW's scope with its rings and their block, and the block over its bolt, in its mesh, which is the tactical
// rifle's measure as this one's is: the scope as high as its own was
constexpr Box kScope{0.097f, -0.6f, 0.4f}, kBlock{0.044f, -0.47f, -0.16f};
constexpr float kGreenBelow = 0.066f;  // the AI AW's green body under its block: faces all below this go
constexpr uint32_t kBoltVertices = 147;  // its bolt's, named Bolt

pcmodel::Model g_models[2][kMostCopies];  // with its own scope and without
pcmodel::Model g_scope;
pcmodel::Model g_bolt_parts[2];  // the AI AW's bolt and what is behind it
bool g_scope_made = false;

struct Level {
    uint32_t record = 0;  // the mesh looked at
    uint32_t ours = 0;
    uint32_t vertex = 0, index = 0;
    bool bare = false;  // without its own scope
    bool scope = false;  // g_scope built for it
} g_level;

struct Bolt {
    uint32_t mesh = 0, item = 0;  // waiting, 0 for none
    bones::M at{};
} g_bolt;
save::Keep g_keep{g_level,
                  g_scope.vertex_buffer, g_scope.index_buffer, g_scope.tried,
                  g_bolt_parts[0].vertex_buffer, g_bolt_parts[0].index_buffer, g_bolt_parts[0].tried,
                  g_bolt_parts[1].vertex_buffer, g_bolt_parts[1].index_buffer, g_bolt_parts[1].tried};

struct Vertex {
    float x, y, z;
    uint32_t normal;
    uint8_t rest[kVertexSize - 16];
};
static_assert(sizeof(Vertex) == kVertexSize);

// which of the rings a corner is on, -1 for none
int RingOf(const Vertex& v) {
    if (std::hypot(v.x, v.y - kAxisHeight) > kWidest) return -1;
    for (int i = 0; i < int(std::size(kRings)); i++)
        if (std::fabs(v.z - kRings[i]) < kNear) return i;
    return -1;
}

// the game's normals point into the model; 11, 11 and 10 bits
uint32_t Pack(float x, float y, float z) {
    auto bits = [](float v, int count) { return uint32_t(std::lround(v * float((1 << (count - 1)) - 1))) & ((1u << count) - 1); };
    return bits(x, 11) | bits(y, 11) << 11 | bits(z, 10) << 22;
}

// the normal of a corner on the part from this ring to the next
uint32_t NormalOn(const Vertex& v, int part, float slope_out, float slope_along) {
    float x = -v.x, y = kAxisHeight - v.y, far = std::hypot(x, y);
    bool slope = part == 1;
    float out = slope ? slope_out : 1.0f, along = slope ? slope_along : 0.0f;
    return Pack(x / far * out, y / far * out, along);
}

bool OwnScope(const Vertex& v, bool white) {
    const bool silencer = v.z > kRings[1] - kNear && std::hypot(v.x, v.y - kAxisHeight) < kWidest;
    return kOwnScope.Has(v.y, v.z) || (!white && (kOwnBlock.Has(v.y, v.z) || kOwnBack.Has(v.y, v.z))) || silencer;
}

// RetroWars's silencer in place of its own, finer and in the AI AW's scope's steel: the same shape, a ring of so many
// sides round the barrel's line. Its profile from the back: how far out and where along, from its back face round the
// barrel (else a ring of sky showed between them) by the slope to the bore.
constexpr int kSilencerSides = 40;
constexpr float kProfile[][2] = {{0.0f, 0.624f}, {0.021f, 0.624f}, {0.0485f, 0.639f}, {0.0485f, 1.111f}, {0.044f, 1.119f},
                                 {0.012f, 1.119f}, {0.012f, 1.09f},   {0.0f, 1.09f}};
// where on the scope's picture: its tube runs along u, round v there and back; the bore's inside is black
constexpr float kTubeFrom = 0.02f, kTubeTo = 0.22f, kRound = 0.37f, kBlackU = 0.03f, kBlackV = 0.92f;
constexpr size_t kSteelPicture = 0;

// added to a group's vertices and strip as the outside of the AI AW's own: corners in the order whose normal and turn
// point into it
void AddSilencer(std::vector<Vertex>& vertices, std::vector<uint16_t>& strip, const Vertex& like) {
    constexpr float kTwoPi = 6.2831853f;
    for (size_t k = 0; k + 1 < std::size(kProfile); k++) {
        const float r0 = kProfile[k][0], z0 = kProfile[k][1], r1 = kProfile[k + 1][0], z1 = kProfile[k + 1][1];
        const float dr = r1 - r0, dz = z1 - z0, length = std::hypot(dr, dz);
        const float out = dz / length, along = -dr / length;  // the side seen: out from the line, and ahead
        const bool tube = k < 4;
        const uint16_t first = uint16_t(vertices.size());
        for (int i = 0; i <= kSilencerSides; i++) {
            const float a = kTwoPi * float(i) / kSilencerSides, cx = std::cos(a), cy = std::sin(a);
            const float round = kRound * (1 - std::fabs(1 - 2 * float(i) / kSilencerSides));
            for (int end = 0; end < 2; end++) {
                Vertex v = like;
                const float r = end ? r1 : r0, z = end ? z1 : z0;
                v.x = cx * r, v.y = kAxisHeight + cy * r, v.z = z;
                v.normal = Pack(-cx * out, -cy * out, -along);
                const float uv[2] = {tube ? kTubeFrom + (z - kProfile[0][1]) / (kProfile[4][1] - kProfile[0][1]) * (kTubeTo - kTubeFrom) : kBlackU,
                                     tube ? round : kBlackV};
                std::memcpy(v.rest + 4, uv, 8);
                vertices.push_back(v);
            }
        }
        for (int i = 0; i < kSilencerSides; i++) {
            const uint16_t a = uint16_t(first + i * 2), b = uint16_t(a + 1), c = uint16_t(a + 2), d = uint16_t(a + 3);
            for (const std::array<uint16_t, 3>& t : {std::array<uint16_t, 3>{a, b, c}, std::array<uint16_t, 3>{c, b, d}}) {
                // into it: the turn of the corners against the side seen
                const Vertex &p = vertices[t[0]], &q = vertices[t[1]], &w = vertices[t[2]];
                const float e1[3] = {q.x - p.x, q.y - p.y, q.z - p.z}, e2[3] = {w.x - p.x, w.y - p.y, w.z - p.z};
                const float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
                const float mid = std::atan2(p.y + q.y + w.y - 3 * kAxisHeight, p.x + q.x + w.x);
                const float seen = n[0] * std::cos(mid) * out + n[1] * std::sin(mid) * out + n[2] * along;
                std::array<uint16_t, 3> o = seen > 0 ? std::array<uint16_t, 3>{t[0], t[2], t[1]} : t;
                if (!strip.empty()) strip.insert(strip.end(), {strip.back(), o[0], o[0]});
                strip.insert(strip.end(), o.begin(), o.end());
            }
        }
    }
}

// the mesh as a file of ours has it, with the corners apart, and bare without its scope; empty if it is another
std::vector<uint8_t> Mend(uint32_t record, int copies, bool bare) {
    uint32_t count = kVertices * copies, index_count = kIndices * copies, group_count = kGroupsOfIt * copies;
    uint32_t table = R32(record + kGroups), index_at = table - 2 - index_count * 2;
    if (index_at - (record + kHeader + count * kVertexSize) > 16) return {};
    std::vector<Vertex> vertices(count);
    std::memcpy(vertices.data(), &G<uint8_t>(record + kHeader), count * kVertexSize);
    std::vector<uint8_t> groups(group_count * kGroupSize);
    std::memcpy(groups.data(), &G<uint8_t>(table), groups.size());

    float slope_out = 0, slope_along = 0;
    {
        float small = 0, big = 0;
        for (const Vertex& v : vertices) {
            float r = std::hypot(v.x, v.y - kAxisHeight);
            if (RingOf(v) == 1) small = std::max(small, r);
            if (RingOf(v) == 2) big = std::max(big, r);
        }
        float length = std::hypot(kRings[2] - kRings[1], big - small);
        slope_out = (kRings[2] - kRings[1]) / length;
        slope_along = (big - small) / length;
    }

    std::vector<uint16_t> strips;
    int found[3] = {};
    uint32_t at = 0;
    for (uint32_t g = 0; g < group_count; g++) {
        uint32_t triangles;
        std::memcpy(&triangles, &groups[g * kGroupSize + kTriangles], 4);
        if (triangles + 2 > index_count - at) return {};
        std::vector<uint16_t> strip(triangles + 2);
        std::memcpy(strip.data(), &G<uint8_t>(index_at + at * 2), strip.size() * 2);
        at += triangles + 2;
        std::vector<std::array<uint16_t, 3>> all;
        std::map<std::pair<uint16_t, int>, uint16_t> apart;
        bool dropped = false;
        for (uint32_t i = 0; i < triangles; i++) {
            std::array<uint16_t, 3> t{strip[i], strip[i + 1 + (i & 1)], strip[i + 2 - (i & 1)]};
            if (t[0] >= count || t[1] >= count || t[2] >= count) return {};
            if (t[0] == t[1] || t[1] == t[2] || t[0] == t[2]) continue;
            const bool white = g % kGroupsOfIt == kWhiteFrame;
            if (bare && OwnScope(vertices[t[0]], white) && OwnScope(vertices[t[1]], white) && OwnScope(vertices[t[2]], white)) {
                dropped = true;
                continue;
            }
            int low = 9, high = -1;
            for (uint16_t v : t) {
                int ring = RingOf(vertices[v]);
                low = std::min(low, ring);
                high = std::max(high, ring);
            }
            if (low >= 0 && high == low + 1) {
                found[low]++;
                for (uint16_t& v : t) {
                    auto [it, fresh] = apart.try_emplace({v, low}, uint16_t(vertices.size()));
                    if (fresh) {
                        Vertex own = vertices[v];
                        own.normal = NormalOn(own, low, slope_out, slope_along);
                        vertices.push_back(own);
                    }
                    v = it->second;
                }
            }
            all.push_back(t);
        }
        if (!apart.empty() || dropped) {
            strip.clear();
            if (all.empty()) all.push_back({0, 0, 0});  // a group of none
            for (size_t i = 0; i < all.size(); i++) {
                const auto& t = all[i];
                strip.insert(strip.end(), {t[0], t[1], t[2]});
                if (i + 1 < all.size()) strip.insert(strip.end(), {t[2], all[i + 1][0], all[i + 1][0]});
            }
            triangles = uint32_t(strip.size()) - 2;
            std::memcpy(&groups[g * kGroupSize + kTriangles], &triangles, 4);
        }
        strips.insert(strips.end(), strip.begin(), strip.end());
    }
    for (int i = 0; i < 3; i++)
        if (found[i] != kOfEach * copies && !(bare && i > 0)) return {};  // bare, its slope and tube are RetroWars's

    std::vector<uint8_t> mesh(kHeader);
    std::memcpy(mesh.data(), &G<uint8_t>(record), kHeader);
    uint32_t sizes[] = {uint32_t(vertices.size()), uint32_t(strips.size())};
    std::memcpy(&mesh[kCount], sizes, sizeof sizes);
    auto add = [&](const void* from, size_t size) { mesh.insert(mesh.end(), (const uint8_t*)from, (const uint8_t*)from + size); };
    add(vertices.data(), vertices.size() * kVertexSize);
    mesh.resize(mesh.size() + 1);  // as in our files
    add(strips.data(), strips.size() * 2);
    mesh.resize(mesh.size() + 3);
    add(groups.data(), groups.size());
    return mesh;
}

// whole: all of it, for its bolt and what is behind it
// Its bolt's handle and knob, pieces apart from the bolt's pipe and all behind kHandleBehind, so far further back and in
// toward the pipe, over the notch this one's white frame has for its own handle (his ask); the pipe stays
constexpr float kHandleBack = 0.034f, kHandleIn = 0.008f, kHandleBehind = -0.3f;

// pieces: corners at one place, or of one triangle (each group's strip apart: its links join nothing)
void MoveHandle(std::vector<Vertex>& vertices, const std::vector<uint16_t>& indices, const std::vector<uint32_t>& strips,
                float back, float in) {
    std::vector<uint16_t> root(vertices.size());
    for (size_t i = 0; i < root.size(); i++) root[i] = uint16_t(i);
    auto find = [&](uint16_t a) {
        while (root[a] != a) a = root[a] = root[root[a]];
        return a;
    };
    std::map<std::array<int, 3>, uint16_t> at_place;
    for (size_t i = 0; i < vertices.size(); i++) {
        const Vertex& v = vertices[i];
        auto [it, fresh] = at_place.try_emplace({int(std::lround(v.x * 1e4f)), int(std::lround(v.y * 1e4f)), int(std::lround(v.z * 1e4f))}, uint16_t(i));
        if (!fresh) root[find(uint16_t(i))] = find(it->second);
    }
    size_t at = 0;
    for (uint32_t triangles : strips) {
        for (size_t i = at; i < at + triangles && i + 2 < indices.size(); i++) {
            const uint16_t a = indices[i], b = indices[i + 1], c = indices[i + 2];
            if (a == b || b == c || a == c || a >= root.size() || b >= root.size() || c >= root.size()) continue;
            root[find(a)] = find(b), root[find(b)] = find(c);
        }
        at += triangles + 2;
    }
    std::map<uint16_t, float> most;  // of each piece, how far ahead it goes
    for (size_t i = 0; i < vertices.size(); i++) {
        auto [it, fresh] = most.try_emplace(find(uint16_t(i)), vertices[i].z);
        it->second = std::max(it->second, vertices[i].z);
    }
    for (size_t i = 0; i < vertices.size(); i++)
        if (most[find(uint16_t(i))] < kHandleBehind) vertices[i].z -= back, vertices[i].x -= in;
}

pcmodel::Model Cut(const pcmodel::Model& look, bool whole, float handle_back = 0) {
    if (look.mesh.size() < kHeader) return {};
    pcmodel::Layout l(look);
    size_t file_indices = kHeader + size_t(l.count) * kVertexSize + 1, file_groups = file_indices + l.indices * 2 + 3;
    if (look.mesh.size() < file_groups + l.groups * kGroupSize || look.textures.size() != l.groups) return {};
    std::vector<Vertex> from(l.count);
    std::memcpy(from.data(), look.mesh.data() + kHeader, l.count * kVertexSize);
    std::vector<uint16_t> indices(l.indices);
    std::memcpy(indices.data(), look.mesh.data() + file_indices, l.indices * 2);
    if (handle_back != 0) {
        std::vector<uint32_t> strips(l.groups);
        for (uint32_t g = 0; g < l.groups; g++)
            std::memcpy(&strips[g], look.mesh.data() + file_groups + g * kGroupSize + kTriangles, 4);
        MoveHandle(from, indices, strips, handle_back, kHandleIn);
    }
    auto in = [&](const Vertex& v) { return whole || kScope.Has(v.y, v.z) || kBlock.Has(v.y, v.z); };

    pcmodel::Model m;
    std::vector<Vertex> vertices;
    std::map<uint16_t, uint16_t> own;  // the look's corner, ours
    std::vector<uint16_t> strips;
    std::vector<uint8_t> groups;
    uint32_t at = 0;
    for (uint32_t g = 0; g < l.groups; g++) {
        uint8_t group[kGroupSize];
        std::memcpy(group, look.mesh.data() + file_groups + g * kGroupSize, kGroupSize);
        uint32_t triangles;
        std::memcpy(&triangles, group + kTriangles, 4);
        if (triangles + 2 > l.indices - at) return {};
        std::vector<uint16_t> strip;
        for (uint32_t i = 0; i < triangles; i++) {
            std::array<uint16_t, 3> t{indices[at + i], indices[at + i + 1 + (i & 1)], indices[at + i + 2 - (i & 1)]};
            if (t[0] >= l.count || t[1] >= l.count || t[2] >= l.count) return {};
            if (t[0] == t[1] || t[1] == t[2] || t[0] == t[2] || !in(from[t[0]]) || !in(from[t[1]]) || !in(from[t[2]])) continue;
            if (!whole && from[t[0]].y < kGreenBelow && from[t[1]].y < kGreenBelow && from[t[2]].y < kGreenBelow) continue;
            for (uint16_t& v : t) {
                auto [it, fresh] = own.try_emplace(v, uint16_t(vertices.size()));
                if (fresh) {
                    vertices.push_back(from[v]);
                }
                v = it->second;
            }
            if (!strip.empty()) strip.insert(strip.end(), {strip.back(), t[0], t[0]});
            strip.insert(strip.end(), t.begin(), t.end());
        }
        at += triangles + 2;
        if (!whole && g == kSteelPicture && !own.empty()) AddSilencer(vertices, strip, vertices.front());
        if (strip.empty()) continue;
        triangles = uint32_t(strip.size()) - 2;
        std::memcpy(group + kTriangles, &triangles, 4);
        groups.insert(groups.end(), group, group + kGroupSize);
        strips.insert(strips.end(), strip.begin(), strip.end());
        m.textures.push_back(look.textures[g]);  // as they are: its glass is the AI AW's (d3d/glass.cpp)
    }
    if (vertices.empty() || vertices.size() > 0xFFFF) return {};

    m.mesh.assign(look.mesh.begin(), look.mesh.begin() + kHeader);
    uint32_t sizes[] = {uint32_t(vertices.size()), uint32_t(strips.size()), uint32_t(m.textures.size())};
    std::memcpy(&m.mesh[kCount], sizes, sizeof sizes);
    auto add = [&](const void* data, size_t size) { m.mesh.insert(m.mesh.end(), (const uint8_t*)data, (const uint8_t*)data + size); };
    add(vertices.data(), vertices.size() * kVertexSize);
    m.mesh.resize(m.mesh.size() + 1);
    add(strips.data(), strips.size() * 2);
    m.mesh.resize(m.mesh.size() + 3);
    add(groups.data(), groups.size());
    return m;
}

int CopiesIn(uint32_t record) {
    for (int n = 1; n <= kMostCopies; n++)
        if (R32(record + kCount) == kVertices * n && R32(record + kIndexCount) == kIndices * n && R32(record + kGroupCount) == kGroupsOfIt * n)
            return std::string_view(&G<char>(record + kName)) == "Case" ? n : 0;
    return 0;
}

}  // namespace

uint32_t game::CovertRifle(X86Context& ctx, uint32_t mesh) {
    uint32_t record = mesh && mesh < kTableSize ? R32(kMeshes + mesh * 4) : 0;
    int copies = record ? CopiesIn(record) : 0;
    if (!copies) return 0;
    const pcmodel::Model* look = game::AiAwLook();
    if (look && !g_scope_made) {
        g_scope_made = true;
        g_scope = Cut(*look, false);
        for (size_t k = 0; k < 2; k++)
            if (const pcmodel::Model* part = game::AiAwLook(3 + k)) g_bolt_parts[k] = Cut(*part, true, k == 0 ? kHandleBack : 0);
        LOGR("covert rifle: %s", g_scope.mesh.empty() ? "the AI AW's scope not found" : "the AI AW's scope taken");
    }
    const bool bare = look && !g_scope.mesh.empty() && !g_bolt_parts[0].mesh.empty() && !g_bolt_parts[1].mesh.empty();
    if (g_level.record == record && g_level.bare == bare) return g_level.vertex && g_level.index ? g_level.ours : 0;
    FreeCovertRifle(ctx);
    g_level.record = record;
    g_level.bare = bare;
    pcmodel::Model& m = g_models[bare][copies - 1];
    if (m.mesh.empty()) {
        m.mesh = Mend(record, copies, bare);
        LOGR("covert rifle: %s", m.mesh.empty() ? "not the mesh known" : bare ? "its silencer mended, its scope off" : "its silencer mended");
    }
    if (m.mesh.empty()) return 0;
    std::vector<uint16_t> slots;
    for (uint32_t g = 0; g < kGroupsOfIt * copies; g++) slots.push_back(G<uint16_t>(R32(record + kGroups) + g * kGroupSize));
    // the picture its shine goes by is this level's too: the mesh is kept from level to level, and another level's number
    // named none here (a crash in The Exchange as the rifle was drawn)
    const size_t groups_at = m.mesh.size() - slots.size() * kGroupSize;
    for (size_t g = 0; g < slots.size(); g++)
        std::memcpy(&m.mesh[groups_at + g * kGroupSize + 2], &G<uint8_t>(R32(record + kGroups) + uint32_t(g) * kGroupSize + 2), 2);
    m.tried = false;
    pcmodel::Build(ctx, m, 1, slots);
    g_level.ours = m.data;
    g_level.vertex = m.vertex_buffer;
    g_level.index = m.index_buffer;
    if (bare) {
        g_scope.tried = false;
        for (pcmodel::Model& part : g_bolt_parts) part.tried = false;
        g_level.scope = pcmodel::Build(ctx, g_scope, 1) && pcmodel::Build(ctx, g_bolt_parts[0], 1) &&
                        pcmodel::Build(ctx, g_bolt_parts[1], 1);
    }
    return g_level.vertex && g_level.index ? g_level.ours : 0;
}

bool game::HoldCovertBolt(uint32_t mesh, uint32_t item, uint32_t matrix) {
    if (!g_level.bare || !item || !matrix || !mesh || mesh >= kTableSize) return false;
    uint32_t record = R32(kMeshes + mesh * 4);
    if (!record || R32(record + kCount) % kBoltVertices || R32(record + kCount) > kBoltVertices * kMostCopies ||
        std::string_view(&G<char>(record + kName)) != "Bolt")
        return false;
    g_bolt = {mesh, item, bones::Load(matrix)};
    return true;
}

// As pc_guns.cpp draws the AI AW's on the tactical rifle: the console's walk and turn put its bolt centimetres off the
// case, so the bolt is drawn from the case, turned about its own line as the console's is and slid back only when turned,
// as a bolt is; what is behind it slides with it and does not turn.
std::vector<game::CovertPart> game::CovertBolt(X86Context&, uint32_t matrix) {
    constexpr float kBoltLine = 0.069f;                 // above the case's
    constexpr float kTurnFrom = 0.7f, kTurned = 1.05f;  // radians: no slide before, all of it after
    constexpr float kSlideMost = 0.16f;                 // metres back
    const Bolt bolt = g_bolt;
    g_bolt = {};
    const pcmodel::Model *slide = &g_bolt_parts[0], *cap = &g_bolt_parts[1];
    if (!bolt.item || !g_level.bare || !g_level.scope) return {};
    const bones::M g = bones::Load(matrix), &at = bolt.at;
    const bones::V x = bones::Unit(g.r[0]), y = bones::Unit(g.r[1]), z = bones::Unit(g.r[2]);
    const float turn = std::atan2(bones::Dot(at.r[0], y), bones::Dot(at.r[0], x));
    const float c = std::cos(turn), n = std::sin(turn);
    float w = std::clamp((std::abs(turn) - kTurnFrom) / (kTurned - kTurnFrom), 0.0f, 1.0f);
    w = w * w * (3 - 2 * w);
    const bones::V slid = z * (w * std::clamp(bones::Dot(at.t - g.t, z), -kSlideMost, 0.0f));
    bones::M m = g, behind = g;
    m.r[0] = g.r[0] * c + g.r[1] * n, m.r[1] = g.r[1] * c - g.r[0] * n;
    m.t = g.t + x * (n * kBoltLine) + y * ((1 - c) * kBoltLine) + slid;
    behind.t = g.t + slid;
    return {{bolt.item, bolt.mesh, slide->data, m}, {bolt.item, bolt.mesh, cap->data, behind}};
}

uint32_t game::CovertScope(X86Context&) {
    return g_level.bare && g_level.scope && g_level.vertex && g_level.index && g_scope.vertex_buffer && g_scope.index_buffer ? g_scope.data : 0;
}

void game::FreeCovertRifle(X86Context& ctx) {
    if (g_level.vertex || g_level.index) FreeMeshBuffers(ctx, g_level.vertex, g_level.index);
    for (pcmodel::Model* m : {&g_scope, &g_bolt_parts[0], &g_bolt_parts[1]}) {
        if (m->vertex_buffer || m->index_buffer) FreeMeshBuffers(ctx, m->vertex_buffer, m->index_buffer);
        m->vertex_buffer = m->index_buffer = 0;
    }
    g_level = {};
    g_bolt = {};
}

void game::ForgetCovertRifleBuffers() {
    g_level.vertex = g_level.index = 0;
    for (pcmodel::Model* m : {&g_scope, &g_bolt_parts[0], &g_bolt_parts[1]}) m->vertex_buffer = m->index_buffer = 0;
}

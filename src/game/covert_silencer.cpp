#include "game/covert_silencer.h"

#include <array>
#include <cmath>
#include <cstring>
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

pcmodel::Model g_models[kMostCopies];

struct Level {
    uint32_t record = 0;  // the mesh looked at
    uint32_t ours = 0;
    uint32_t vertex = 0, index = 0;
} g_level;
save::Keep g_keep{g_level};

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

// the mesh as a file of ours has it, with the corners apart; empty if it is another
std::vector<uint8_t> Mend(uint32_t record, int copies) {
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
        for (uint32_t i = 0; i < triangles; i++) {
            std::array<uint16_t, 3> t{strip[i], strip[i + 1 + (i & 1)], strip[i + 2 - (i & 1)]};
            if (t[0] >= count || t[1] >= count || t[2] >= count) return {};
            if (t[0] == t[1] || t[1] == t[2] || t[0] == t[2]) continue;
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
        if (!apart.empty()) {
            strip.clear();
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
    for (int n : found)
        if (n != kOfEach * copies) return {};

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
    if (g_level.record == record) return g_level.vertex && g_level.index ? g_level.ours : 0;
    FreeCovertRifle(ctx);
    g_level.record = record;
    pcmodel::Model& m = g_models[copies - 1];
    if (m.mesh.empty()) {
        m.mesh = Mend(record, copies);
        LOGR("covert rifle: %s", m.mesh.empty() ? "not the mesh known" : "its silencer mended");
    }
    if (m.mesh.empty()) return 0;
    std::vector<uint16_t> slots;
    for (uint32_t g = 0; g < kGroupsOfIt * copies; g++) slots.push_back(G<uint16_t>(R32(record + kGroups) + g * kGroupSize));
    m.tried = false;
    pcmodel::Build(ctx, m, 1, slots);
    g_level.ours = m.data;
    g_level.vertex = m.vertex_buffer;
    g_level.index = m.index_buffer;
    return g_level.vertex && g_level.index ? g_level.ours : 0;
}

void game::FreeCovertRifle(X86Context& ctx) {
    if (g_level.vertex || g_level.index) FreeMeshBuffers(ctx, g_level.vertex, g_level.index);
    g_level = {};
}

void game::ForgetCovertRifleBuffers() { g_level.vertex = g_level.index = 0; }

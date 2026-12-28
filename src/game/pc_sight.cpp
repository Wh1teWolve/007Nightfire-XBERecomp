// What the PC version draws of its maps depends on where one stands: its levels list, for each small part of the map, the
// parts that can be seen from it. Its walls are seen through from behind, so drawing everything shows the insides of
// buildings from their backs and roofs that float in the sky. Here the triangles of what cannot be seen are taken out of
// the meshes' indices before each view is drawn (0xDD950 puts a view in place); the draw calls copy them.
//
// maps\NAME.vis, made along with the map by tools\pc_maps: the planes that part the map (a side below 0 is leaf -1 - it), a
// row of bits for each leaf (bit 0 is leaf 1), lists of leaves, and of each mesh the runs of its indices with the list
// each belongs to. How the map's props break may follow (pc_props.h).
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "core/log.h"
#include "game/pc_props.h"
#include "game/pc_sight.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMeshes = 0x2A0E68, kMeshCount = 0x800;  // the meshes in memory
constexpr uint32_t kMeshCorners = 0x08, kMeshIndices = 0x0C, kMeshKind = 0x20, kMeshName = 0x2C, kMeshBuffer = 0x50;
// A window breaks into shards made from its mesh's indices (0x1FC90), so those stay whole: shards of triangles taken out
// here came out of uncleared memory, drawn with no texture or cut up without end, and the game crashed.
constexpr uint8_t kBreakable = 0x20;
constexpr uint32_t kBuffers = 0x2F0D04, kBufferSize = 0x1C;  // where an index buffer's data is
constexpr uint32_t kViewEye = 0x138;
constexpr uint32_t kNameSize = 32;
constexpr float kBeside = 0.3f;

struct Node {
    float n[3], d;
    int32_t side[2];
};
struct Run {
    uint32_t first, count, list;
};
struct Mesh {
    char name[kNameSize];
    uint32_t corners = 0, indices = 0, number = 0, record = 0, data = 0;
    std::vector<Run> runs;
    std::vector<uint16_t> whole;
};

std::vector<Node> g_nodes;
std::vector<int32_t> g_rows;  // of each leaf, -1: everything is seen from it
std::vector<uint8_t> g_bits;
uint32_t g_row = 0;
std::vector<uint32_t> g_ends, g_leaves;  // of the lists
std::vector<Mesh> g_meshes;
std::vector<uint8_t> g_seen;  // of the lists, from the row below
constexpr int32_t kNothingYet = -2, kNone = -3;
using Rows = std::array<int32_t, 6>;  // what is drawn is what is seen from any of these, kNone where there are fewer
constexpr Rows kNothingDrawn = {kNothingYet, kNone, kNone, kNone, kNone, kNone};
Rows g_from = kNothingDrawn;

uint32_t DataOf(uint32_t record) { return R32(kBuffers + R32(record + kMeshBuffer) * kBufferSize); }

bool Is(const Mesh& m, uint32_t record) {
    return record && R32(record + kMeshCorners) == m.corners && R32(record + kMeshIndices) == m.indices &&
           !std::strncmp(&G<char>(record + kMeshName), m.name, kNameSize - 1);
}

// Finds the meshes once they are loaded. Those of one name can have the same counts only if they are the same.
bool Find() {
    bool all = true;
    for (Mesh& m : g_meshes) {
        if (m.record && R32(kMeshes + m.number * 4) == m.record && Is(m, m.record) && DataOf(m.record) == m.data) continue;
        m.record = 0;
        for (uint32_t i = 0; i < kMeshCount && !m.record; i++) {
            uint32_t record = R32(kMeshes + i * 4);
            if (!Is(m, record) || !DataOf(record)) continue;
            m.number = i, m.record = record, m.data = DataOf(record);
            const uint16_t* at = &G<uint16_t>(m.data);
            m.whole.assign(at, at + m.indices);
            g_from = kNothingDrawn;
        }
        all &= m.record != 0;
    }
    return all;
}

int32_t RowOf(const float* eye) {
    int32_t i = 0;
    while (i >= 0) {
        const Node& n = g_nodes[i];
        i = n.side[n.n[0] * eye[0] + n.n[1] * eye[1] + n.n[2] * eye[2] - n.d <= 0];
    }
    return g_rows[-1 - i];
}

// From inside a wall, where a camera can end up, what is seen just beside it, on every side: a passage the converter
// made through a wall (a raised vent or opening) is a wall to the map's own planes, and what is seen from one end of
// it was not all that is seen from the other.
Rows RowsAt(const float* eye) {
    Rows rows = {RowOf(eye), kNone, kNone, kNone, kNone, kNone};
    if (rows[0] >= 0) return rows;
    uint32_t found = 0;
    for (uint32_t i = 0; i < 6; i++) {
        float by[3] = {eye[0], eye[1], eye[2]};
        by[i / 2] += i % 2 ? -kBeside : kBeside;
        int32_t row = RowOf(by);
        if (row >= 0 && std::find(rows.begin(), rows.begin() + found, row) == rows.begin() + found) rows[found++] = row;
    }
    if (found) std::fill(rows.begin() + found, rows.end(), kNone);
    return rows;
}

void Draw(const Rows& rows) {
    g_from = rows;
    for (uint32_t i = 0, at = 0; i < g_ends.size(); i++) {
        bool seen = rows[0] < 0 || at == g_ends[i];
        for (; at < g_ends[i]; at++) {
            uint32_t bit = g_leaves[at] - 1;
            for (int32_t row : rows)
                seen = seen || (row >= 0 && bit / 8 < g_row && (g_bits[size_t(row) * g_row + bit / 8] >> (bit & 7) & 1));
        }
        g_seen[i] = seen;
    }
    for (const Mesh& m : g_meshes) {
        if (!m.record || G<uint8_t>(m.record + kMeshKind) == kBreakable) continue;
        uint16_t* to = &G<uint16_t>(m.data);
        for (const Run& r : m.runs) {
            if (g_seen[r.list]) std::memcpy(to + r.first, &m.whole[r.first], r.count * 2);
            else std::fill_n(to + r.first, r.count, m.whole[r.first]);
        }
    }
}

struct Reader {
    const std::vector<uint8_t>& file;
    size_t at = 0;
    bool ok = true;
    template <class T>
    void Get(T* to, size_t count) {
        if (!ok || count > (file.size() - at) / sizeof(T)) {
            ok = false;
            return;
        }
        std::memcpy(to, file.data() + at, count * sizeof(T));
        at += count * sizeof(T);
    }
    template <class T>
    void Get(std::vector<T>& to, size_t count) {
        if (count > file.size()) ok = false;
        if (!ok) return;
        to.resize(count);
        Get(to.data(), count);
    }
};

bool Good() {
    for (const Node& n : g_nodes)
        for (int32_t s : n.side)
            if (s >= int32_t(g_nodes.size()) || -1 - int64_t(s) >= int64_t(g_rows.size())) return false;
    uint32_t before = 0;
    for (uint32_t e : g_ends) {
        if (e < before) return false;
        before = e;
    }
    for (uint32_t l : g_leaves)
        if (!l) return false;
    for (int32_t r : g_rows)
        if (r >= 0 && (size_t(r) + 1) * g_row > g_bits.size()) return false;
    for (const Mesh& m : g_meshes)
        for (const Run& r : m.runs)
            if (r.list >= g_ends.size() || !r.count || r.first > m.indices || r.count > m.indices - r.first) return false;
    return !g_nodes.empty() && !g_ends.empty() && g_leaves.size() == g_ends.back();
}

}  // namespace

void game::LoadPcSight(const std::wstring& path) {
    g_meshes.clear();
    LoadPcProps({});
    g_from = kNothingDrawn;
    if (path.empty()) return;
    std::ifstream in(path, std::ios::binary);
    std::vector<uint8_t> file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    Reader r{file};
    char magic[4] = {};
    uint32_t h[7] = {};  // version, nodes, leaves, rows, bytes in a row, lists, meshes
    r.Get(magic, 4);
    r.Get(h, 7);
    if (!r.ok || std::memcmp(magic, "NFPV", 4) || h[0] != 1) {
        LOGR("pc maps: no list of what can be seen from where, so everything is drawn");
        return;
    }
    g_row = h[4];
    r.Get(g_nodes, h[1]);
    r.Get(g_rows, h[2]);
    r.Get(g_bits, size_t(h[3]) * h[4]);
    r.at += (4 - r.at % 4) % 4;
    r.Get(g_ends, h[5]);
    r.Get(g_leaves, g_ends.empty() ? 0 : g_ends.back());
    for (uint32_t i = 0; i < h[6] && r.ok; i++) {
        Mesh& m = g_meshes.emplace_back();
        uint32_t runs = 0;
        r.Get(m.name, kNameSize);
        r.Get(&m.corners, 1);
        r.Get(&m.indices, 1);
        r.Get(&runs, 1);
        r.Get(m.runs, runs);
        m.name[kNameSize - 1] = 0;
    }
    g_seen.assign(g_ends.size(), 1);
    if (r.ok) LoadPcProps(std::span(file).subspan(r.at));
    if (r.ok && Good()) return;
    LOGR("pc maps: the list of what can be seen from where is damaged, so everything is drawn");
    g_meshes.clear();
}

std::span<const uint16_t> game::WholeIndices(uint32_t record) {
    for (const Mesh& m : g_meshes)
        if (m.record == record) return m.whole;
    return {};
}

void game::SeeFrom(uint32_t view) {
    if (g_meshes.empty()) return;
    Find();
    Rows rows = RowsAt(&G<float>(view + kViewEye));
    if (rows != g_from) Draw(rows);
}

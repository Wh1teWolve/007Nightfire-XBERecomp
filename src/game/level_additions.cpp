// Two pallets in Chain Reaction's warehouse, from the shelf with a 007 token out towards the stacked crates: Tighter
// Movement's quicker jumps carry the player a fifth less far, and the console's jump from those crates no longer reached
// it. They are copies of the pallet on that shelf, the room's own: its boards, picture and light, as the room's mesh
// has them, made into a model of the level's while it loads, with a box to stand on.
#include "game/level_additions.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <vector>

#include "common/save_keep.h"
#include "core/log.h"
#include "game/jetties.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kLevel = 0x1F6588;
constexpr uint32_t kMultiplayer = 0x260018;

// a thing's record: its model (word), its own number (word), its model by name (or -1), the kind, where it is, its
// turn as angles and as a quaternion (y is minus the sine of half the turn), its size, then the traits: pairs of words
// after the fixed part
constexpr uint32_t kHead = 0x00, kNamed = 0x04, kKind = 0x08, kPlace = 0x0C, kAngles = 0x18, kQuaternion = 0x24,
                   kSize = 0x34;
constexpr uint32_t kTraitCount = 0x48, kFixedSize = 0x4C;
constexpr uint32_t kModel = 0x8019;

// the shelf's pallet as our model calls it by name (models' names are the level's ids, 0x05... and 0x06...)
constexpr uint32_t kShelfPallet = 0x7A11F000, kShortPallet = 0x7A11F001;  // the second cut short at one end

struct Addition {
    uint32_t level;
    uint16_t model;  // the level's own, by number: the record copied is that model's first
    uint16_t number;
    uint32_t named;  // the model it shows, by name, or -1 for the one copied
    float place[3], turn, size[3];
};
// Chain Reaction's second part: two of the shelf's pallets (2.54 m by 2.9 m, 0.41 m high, their place the middle of
// their foot) end to end, the 2.9 m along a line turned 15 degrees from the shelf's edge: the first on the shelf beside
// the token's (top 6.5 m, edge at x 101.03), cut short at its far end so that its corner keeps out of the shelf's side
// wall (z -270.74), the second out from it, its end 3.5 to 4.1 m from the stacked crates (tops 6.6 m)
constexpr float kTurn = 1.8326f;  // 105 degrees: the pallet's length runs along +x, 15 degrees towards -z
constexpr Addition kAdditions[] = {
    {0x0700000D, 151, 0x7A11, kShortPallet, {98.647f, 6.4855f, -272.161f}, kTurn, {1, 1, 1}},
    {0x0700000D, 151, 0x7A12, kShelfPallet, {101.448f, 6.4855f, -272.912f}, kTurn, {1, 1, 1}},
};

uint32_t Record(uint32_t list, uint32_t size, uint16_t model) {
    for (uint32_t r = list + 4, end = list + size; r + kFixedSize <= end;) {
        const uint32_t traits = R32(r + kTraitCount), length = kFixedSize + traits * 8;
        if ((R32(r + kKind) & 0xFFFF) == kModel && G<uint16_t>(r + kHead) == model && r + length <= end) return r;
        r += length;
    }
    return 0;
}

// ---- the shelf's pallet, out of the room's mesh

// the level's loader goes over the level's chunks one a call (0xA6A80): the chunk at [0x274C70], its word the type
// (top byte) and size; a model is a collision chunk (0x2E), a mesh (0x0D) and a closing one (0x04, its box and name),
// all three filling the model at [0x274C80], which the closing one moves on
constexpr uint32_t kChunk = 0x274C70, kChunkMode = 0x274C64, kLastChunk = 0x274C9C, kModelAt = 0x274C80;
constexpr uint32_t kStep = 0xA6A80;
constexpr uint32_t kModelSize = 0x3C;
constexpr uint32_t kMeshMagic = 0x0645584B;  // "KXE", 6
// a mesh: counts of vertices, indices and parts, then its name; vertices (28 bytes: place, normal, colour, u, v) from
// +0x60, the indices (one strip, each part's run between a repeat before and after) 3 bytes after them, the parts 3
// bytes after those: texture (the level's own number), second texture, run, 0, flags, ? (the loader moves the indices
// back to a word's start)
constexpr uint32_t kMeshVertices = 0x08, kMeshIndices = 0x0C, kMeshParts = 0x10, kMeshName = 0x2C, kMeshData = 0x60;
constexpr uint32_t kVertexSize = 28;

const char kRoom[] = "room_ShippingWarehouse4";
const char kAfter[] = "OBJECT_Pallet";  // ours goes in after this model, a whole one
// the shelf's pallet in the room's mesh (the room's coordinates), without the crates on it; the parts drawn as decals
// (the crates' shadows on its boards) are left out
constexpr float kBox[2][3] = {{97.9f, 6.40f, -277.25f}, {100.7f, 6.895f, -274.05f}};
constexpr uint16_t kSolidPart = 0x1E0, kObjectPart = 0x7B;
// the short one: its length (the mesh's z) cut this far at the end that lies to -z in the mesh (towards the wall once
// turned), the boards there moved in to the cut and those wholly past it left out
constexpr float kCut = 1.0f;
constexpr int kModels = 2;

struct Built {
    uint32_t chunks[kModels] = {}, end[kModels] = {};  // ours, in guest memory: collision, mesh, closing chunk each
    uint32_t level = 0;
};
Built g_built;
uint32_t g_built_in = 0;  // the memory they are in
save::Keep g_keep{g_built, g_built_in};
uint32_t g_models[kModels] = {};  // the models they fill

bool Named(uint32_t at, const char* name) {
    return std::memcmp(&G<char>(at), name, std::strlen(name) + 1) == 0;
}

void Put32(std::vector<uint8_t>& out, uint32_t v) { out.insert(out.end(), {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)}); }
void Put16(std::vector<uint8_t>& out, uint16_t v) { out.insert(out.end(), {uint8_t(v), uint8_t(v >> 8)}); }
void PutF(std::vector<uint8_t>& out, float v) { uint32_t u; std::memcpy(&u, &v, 4); Put32(out, u); }
void Chunk(std::vector<uint8_t>& out, size_t start, uint8_t type) {
    while ((out.size() - start) & 3) out.push_back(0xFF);
    const uint32_t word = (uint32_t(type) << 24) | uint32_t(out.size() - start);
    std::memcpy(out.data() + start, &word, 4);
}

// a box to stand on, as the level's collision chunks are: one leaf, its corners and faces' planes in 16-bit steps of
// 1/16384 m from its middle, a triangle's corners and plane given as where in those they start
void Collision(std::vector<uint8_t>& out, const float lo[3], const float hi[3]) {
    const size_t start = out.size();
    Put32(out, 0);
    float mid[3];
    for (int i = 0; i < 3; i++) mid[i] = (lo[i] + hi[i]) / 2;
    std::vector<int16_t> shorts;
    for (int c = 0; c < 8; c++)  // corner c: x from bit 0, y bit 1, z bit 2
        for (int i = 0; i < 3; i++) shorts.push_back(int16_t(std::lround(((c >> i & 1 ? hi : lo)[i] - mid[i]) * 16384)));
    // faces: normal axis and side, corners going round so that the turn of the first three faces out
    struct Face { int axis, side, c[4]; };
    constexpr Face kFaces[] = {{0, -1, {0, 4, 6, 2}}, {0, 1, {1, 3, 7, 5}}, {1, -1, {0, 1, 5, 4}},
                               {1, 1, {2, 6, 7, 3}}, {2, -1, {0, 2, 3, 1}}, {2, 1, {4, 5, 7, 6}}};
    std::vector<uint16_t> rows;
    for (const Face& f : kFaces) {
        const uint16_t plane = uint16_t(shorts.size());
        for (int i = 0; i < 3; i++) shorts.push_back(i == f.axis ? int16_t(16384 * f.side) : 0);
        const float d = -(f.side > 0 ? hi : lo)[f.axis] * f.side;
        uint32_t bits;
        std::memcpy(&bits, &d, 4);
        shorts.push_back(int16_t(bits & 0xFFFF)), shorts.push_back(int16_t(bits >> 16));
        for (const int* t : {&f.c[0], &f.c[1]}) {
            const int a = f.c[0], b = t == &f.c[0] ? f.c[1] : f.c[2], c = t == &f.c[0] ? f.c[2] : f.c[3];
            rows.insert(rows.end(), {uint16_t(a * 3), uint16_t(b * 3), uint16_t(c * 3), plane});
        }
    }
    const uint32_t triangles = uint32_t(rows.size() / 4), blocks = uint32_t((shorts.size() * 2 + 63) / 64);
    shorts.resize(blocks * 32, 0);
    Put32(out, 5), Put16(out, 1), Put16(out, uint16_t(triangles)), Put32(out, blocks);
    Put32(out, blocks * 64 + 48 + triangles * 8 + 16), Put32(out, 0), Put32(out, 0), Put32(out, 0);
    for (int16_t s : shorts) Put16(out, uint16_t(s));
    for (int i = 0; i < 3; i++) PutF(out, lo[i]);
    Put16(out, uint16_t(0x8000 | blocks)), Put16(out, 0);
    for (int i = 0; i < 3; i++) PutF(out, hi[i]);
    Put16(out, uint16_t(triangles)), Put16(out, 0);
    for (int i = 0; i < 3; i++) PutF(out, mid[i]);
    PutF(out, 1.0f / 16384);
    for (uint16_t r : rows) Put16(out, r);
    for (uint32_t i = 0; i < triangles; i++) out.push_back(3);  // what each is made of: wood, as the level's pallet
    Chunk(out, start, 0x2E);
}

// from the room's mesh as it lies in the level's file, before the loader has made it its own
void Build(uint32_t mesh) {
    const uint32_t vertices = R32(mesh + kMeshVertices), indices = R32(mesh + kMeshIndices), parts = R32(mesh + kMeshParts);
    const uint32_t vertex = mesh + kMeshData, index = vertex + vertices * kVertexSize + 3, part = index + indices * 2 + 3;
    auto inside = [&](uint16_t v) {
        if (v >= vertices) return false;
        for (int i = 0; i < 3; i++) {
            const float p = G<float>(vertex + v * kVertexSize + i * 4);
            if (p < kBox[0][i] || p > kBox[1][i]) return false;
        }
        return true;
    };
    struct Part { uint32_t record; std::vector<uint16_t> triangles; };
    std::vector<Part> ours;
    uint32_t at = 0;
    for (uint32_t p = 0; p < parts; p++) {
        const uint32_t record = part + p * 12, run = G<uint16_t>(record + 4);
        Part found{record, {}};
        for (uint32_t i = at; i + 2 < at + run + 2 && i + 2 < indices; i++) {
            const uint16_t a = G<uint16_t>(index + i * 2), b = G<uint16_t>(index + i * 2 + 2), c = G<uint16_t>(index + i * 2 + 4);
            if (a == b || b == c || a == c || !inside(a) || !inside(b) || !inside(c)) continue;
            found.triangles.insert(found.triangles.end(), {a, b, c});
        }
        if (!found.triangles.empty() && G<uint16_t>(record + 8) == kSolidPart) ours.push_back(std::move(found));
        at += run + 2;
    }
    if (ours.empty()) return;
    std::map<uint16_t, uint16_t> renumbered;
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    for (const Part& p : ours)
        for (uint16_t v : p.triangles)
            if (renumbered.emplace(v, uint16_t(renumbered.size())).second)
                for (int i = 0; i < 3; i++) {
                    const float c = G<float>(vertex + v * kVertexSize + i * 4);
                    lo[i] = std::min(lo[i], c), hi[i] = std::max(hi[i], c);
                }
    // its place: the middle of its foot (the short one's too, so that both lie where the whole one would)
    const float origin[3] = {(lo[0] + hi[0]) / 2, lo[1], (lo[2] + hi[2]) / 2};
    std::vector<uint16_t> order(renumbered.size());
    for (const auto& [from, to] : renumbered) order[to] = from;

    std::vector<uint8_t> out;
    size_t starts[kModels + 1] = {};
    for (int model = 0; model < kModels; model++) {
        starts[model] = out.size();
        const float cut = model ? lo[2] - origin[2] + kCut : -1e9f;
        std::vector<std::array<float, 3>> at(order.size());
        float box_lo[3] = {1e9f, 1e9f, 1e9f}, box_hi[3] = {-1e9f, -1e9f, -1e9f};
        for (size_t v = 0; v < order.size(); v++) {
            for (int i = 0; i < 3; i++) at[v][i] = G<float>(vertex + order[v] * kVertexSize + i * 4) - origin[i];
            at[v][2] = std::max(at[v][2], cut);
            for (int i = 0; i < 3; i++) box_lo[i] = std::min(box_lo[i], at[v][i]), box_hi[i] = std::max(box_hi[i], at[v][i]);
        }
        auto flat = [&](uint16_t a, uint16_t b, uint16_t c) {
            float u[3], w[3];
            for (int i = 0; i < 3; i++) u[i] = at[b][i] - at[a][i], w[i] = at[c][i] - at[a][i];
            const float n[3] = {u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]};
            return n[0] * n[0] + n[1] * n[1] + n[2] * n[2] < 1e-10f;
        };
        Collision(out, box_lo, box_hi);

        const size_t start = out.size();
        Put32(out, 0);
        // each triangle twice, a strip's turn going one way and then the other: whichever way the game counts the
        // turns, one of them faces out
        std::vector<uint16_t> strip;
        std::vector<uint16_t> runs;
        std::vector<uint32_t> records;
        for (const Part& p : ours) {
            std::vector<uint16_t> run;
            for (size_t t = 0; t < p.triangles.size(); t += 3) {
                const uint16_t a = renumbered[p.triangles[t]], b = renumbered[p.triangles[t + 1]], c = renumbered[p.triangles[t + 2]];
                if (flat(a, b, c)) continue;
                for (int twice = 0; twice < 2; twice++) run.insert(run.end(), {a, a, b, c, c});
            }
            if (run.empty()) continue;
            strip.push_back(run.front());
            strip.insert(strip.end(), run.begin(), run.end());
            strip.push_back(run.back());
            runs.push_back(uint16_t(run.size()));
            records.push_back(p.record);
        }
        uint32_t total = 0;
        for (uint16_t r : runs) total += r;
        Put32(out, kMeshMagic), Put32(out, 0xFFFFFFFF), Put32(out, uint32_t(order.size())), Put32(out, uint32_t(strip.size()));
        Put32(out, uint32_t(runs.size())), Put32(out, total), Put32(out, uint32_t(order.size())), Put32(out, 0);
        Put32(out, kModel), Put32(out, 0), Put32(out, 0);
        char name[32] = "OBJECT_ShelfPallet";
        if (model) std::strcpy(name, "OBJECT_ShelfPalletShort");
        out.insert(out.end(), name, name + 32);
        out.resize(out.size() + (kMeshData - 0x4C), 0);
        for (size_t v = 0; v < order.size(); v++) {
            const uint32_t from = vertex + order[v] * kVertexSize;
            for (int i = 0; i < 3; i++) PutF(out, at[v][i]);
            for (uint32_t i = 12; i < kVertexSize; i += 4) Put32(out, R32(from + i));
        }
        out.resize(out.size() + 3, 0);
        for (uint16_t i : strip) Put16(out, i);
        out.resize(out.size() + 3, 0);
        for (size_t p = 0; p < records.size(); p++) {
            const uint32_t r = records[p];
            Put16(out, G<uint16_t>(r)), Put16(out, G<uint16_t>(r + 2)), Put16(out, runs[p]), Put16(out, 0);
            // the last field 0x7B on the first part, as the level's objects have it: a room's 0 there draws an
            // object see-through
            Put16(out, G<uint16_t>(r + 8)), Put16(out, p ? G<uint16_t>(r + 10) : kObjectPart);
        }
        Chunk(out, start, 0x0D);

        // the closing chunk: its name for things to find it by, its middle and reach, its box, a name of its own
        const size_t close = out.size();
        Put32(out, 0), Put32(out, model ? kShortPallet : kShelfPallet), Put32(out, 0);
        float reach = 0;
        for (int i = 0; i < 3; i++) reach += (box_hi[i] - box_lo[i]) * (box_hi[i] - box_lo[i]) / 4;
        for (int i = 0; i < 3; i++) PutF(out, (box_lo[i] + box_hi[i]) / 2);
        PutF(out, std::sqrt(reach));
        for (int i = 0; i < 3; i++) PutF(out, box_lo[i]);
        for (int i = 0; i < 3; i++) PutF(out, box_hi[i]);
        char own[16] = "OBJECT_ShelfPal";
        if (model) std::strcpy(own, "OBJECT_ShortPal");
        out.insert(out.end(), own, own + 16);
        Chunk(out, close, 0x04);
        LOGR("level additions: the shelf's pallet%s, %zu vertices, %zu parts, %zu indices, %.2f x %.2f x %.2f m",
             model ? " cut short" : "", order.size(), runs.size(), strip.size(), box_hi[0] - box_lo[0],
             box_hi[1] - box_lo[1], box_hi[2] - box_lo[2]);
    }
    starts[kModels] = out.size();

    // in the console's own memory: the drawing reads a mesh's vertices and indices by their physical address
    constexpr uint32_t kRoomFor = 0x40000;
    if (!g_built_in) g_built_in = mem::AllocContiguous(kRoomFor, 0, 0xFFFFFFFF, 16);
    const uint32_t memory = g_built_in;
    if (!memory || out.size() > kRoomFor) return;
    std::memcpy(&G<uint8_t>(memory), out.data(), out.size());
    for (int model = 0; model < kModels; model++)
        g_built.chunks[model] = memory + uint32_t(starts[model]), g_built.end[model] = memory + uint32_t(starts[model + 1]);
    g_built.level = R32(kLevel);
}

bool Ours(uint32_t level) {
    for (const Addition& a : kAdditions)
        if (a.level == level && (a.named == kShelfPallet || a.named == kShortPallet)) return true;
    return false;
}

}  // namespace

void game::AddLevelThings(uint32_t& list, uint32_t& size) {
    constexpr uint32_t kRoom = 0x40000;
    static const uint32_t copy = mem::AllocSystem(kRoom);
    if (R32(kMultiplayer) || !list || size < 4) return;
    const uint32_t level = R32(kLevel), length = size;
    uint32_t end = length;
    for (const Addition& a : kAdditions) {
        if (a.level != level) continue;
        if ((a.named == kShelfPallet || a.named == kShortPallet) && g_built.level != level) continue;  // not made
        const uint32_t from = Record(list, length, a.model);
        if (!from) continue;
        const uint32_t bytes = kFixedSize + R32(from + kTraitCount) * 8;
        if (end == length) {
            if (length + bytes > kRoom) return;
            std::memcpy(&G<uint8_t>(copy), &G<uint8_t>(list), length);
        } else if (end + bytes > kRoom) {
            break;
        }
        const uint32_t to = copy + end;
        std::memcpy(&G<uint8_t>(to), &G<uint8_t>(from), bytes);
        G<uint16_t>(to + kHead + 2) = a.number;
        W32(to + kNamed, a.named);
        for (uint32_t i = 0; i < 3; i++) {
            G<float>(to + kPlace + i * 4) = a.place[i];
            G<float>(to + kSize + i * 4) = a.size[i];
        }
        G<float>(to + kAngles) = 0, G<float>(to + kAngles + 4) = a.turn, G<float>(to + kAngles + 8) = 0;
        G<float>(to + kQuaternion) = 0, G<float>(to + kQuaternion + 4) = -std::sin(a.turn / 2);  // as the level's own
        G<float>(to + kQuaternion + 8) = 0, G<float>(to + kQuaternion + 12) = std::cos(a.turn / 2);
        end += bytes;
    }
    if (end == length) return;
    W32(copy, (R32(copy) & 0xFF000000u) | ((R32(copy) & 0xFFFFFFu) + end - length));  // the chunk's own header
    LOGR("level additions: %u bytes more in level %08X (list %08X, %u bytes)", end - length, level, list, length);
    list = copy, size = end;
}

// a step of the level's loader: the room's mesh read for the shelf's pallet before the loader makes it its own, and
// after the level's pallet model ours is put through the same steps into a model of its own
X86_EXTERN_FUNC(__imp__sub_000A6A80);
X86_FUNC(sub_000A6A80) {
    static bool inside = false;
    const uint32_t chunk = R32(kChunk);
    bool after = false;
    if (!inside && R32(kChunkMode) != 1 && chunk) game::LengthenJetties(chunk);
    if (!inside && R32(kChunkMode) != 1 && chunk && !R32(kMultiplayer) && Ours(R32(kLevel))) {
        const uint32_t type = R32(chunk) >> 24;
        if (type == 0x0D && R32(chunk + 4) == kMeshMagic && Named(chunk + 4 + kMeshName, kRoom)) {
            g_built = {};
            Build(chunk + 4);
        }
        after = type == 0x04 && g_built.level == R32(kLevel) && Named(chunk + 0x34, kAfter);
    }
    const uint32_t step = R32(ctx.esp + 4);
    __imp__sub_000A6A80(ctx, base);
    if (!after) return;
    const X86Context before = ctx;
    const uint32_t next = R32(kChunk), model = R32(kModelAt), last = R32(kLastChunk);
    inside = true;
    for (int m = 0; m < kModels; m++) {
        if (!g_models[m]) g_models[m] = mem::AllocSystem(kModelSize);
        std::memset(&G<uint8_t>(g_models[m]), 0, kModelSize);
        W32(kModelAt, g_models[m]);
        for (uint32_t c = g_built.chunks[m]; c < g_built.end[m]; c += R32(c) & 0xFFFFFF) {
            W32(kChunk, c);
            kernel::CallGuest(ctx, kStep, {step});
        }
        LOGR("level additions: the shelf's pallet %d made (model %08X, mesh %08X)", m, g_models[m], R32(g_models[m] + 4));
    }
    inside = false;
    W32(kChunk, next), W32(kModelAt, model), W32(kLastChunk, last);
    ctx = before;
}

// the first pass, which makes the level's things: the list at [0x274C70], its size at [0x274B40]
X86_EXTERN_FUNC(__imp__sub_000A6550);
X86_FUNC(sub_000A6550) {
    constexpr uint32_t kList = 0x274C70, kListSize = 0x274B40;
    const uint32_t list = R32(kList), size = R32(kListSize);
    uint32_t ours = list, our_size = size;
    game::AddLevelThings(ours, our_size);
    W32(kList, ours), W32(kListSize, our_size);
    __imp__sub_000A6550(ctx, base);
    W32(kList, list), W32(kListSize, size);
}

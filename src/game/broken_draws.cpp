#include "game/broken_draws.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "common/save_keep.h"
#include "d3d/wall_light.h"
#include "game/countdown_screens.h"
#include "game/pc_guns.h"
#include "game/pc_model.h"
#include "kernel/memory.h"

namespace {

using game::Blend;
using game::BrokenLayer;
using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kGroups = 0x54, kGroupSize = 12;
constexpr uint32_t kOpaque = 0x007B01E0, kAdded = 0x007B01C2, kTaken = 0x007B01C4;  // a group's states
constexpr uint32_t kRing = 1024;  // a wall of them, in every view of a few frames

pcmodel::Model g_quads;
struct Quads {
    uint32_t record = 0, vertex = 0, index = 0;
} g_made;
save::Keep g_keep{g_made};
uint32_t g_ring = 0;
struct Ready {
    size_t which;  // of the records to draw
    uint32_t vertices, states;
    uint16_t slot;
};
std::vector<Ready> g_ready;  // only from StartBroken to BrokenDrawn
uint32_t g_like = 0;         // as long

// the engine's record of so many quads apart, as the screens' files have them of one
void ShapeQuads() {
    constexpr uint32_t kMagic = 0x0645584B, kIndices = BrokenLayer::kQuads * 6 - 2;
    std::vector<uint8_t>& mesh = g_quads.mesh;
    mesh.assign(pcmodel::kHeader + BrokenLayer::kVertices * pcmodel::kVertexSize + 1 + kIndices * 2 + 3 + kGroupSize, 0);
    const uint32_t head[] = {kMagic, 0, uint32_t(BrokenLayer::kVertices), kIndices, 1};
    std::memcpy(mesh.data(), head, sizeof head);
    std::vector<uint16_t> strip;
    for (size_t q = 0; q < BrokenLayer::kQuads; q++) {
        const uint16_t from = uint16_t(q * 4);
        if (q) strip.insert(strip.end(), {uint16_t(from - 1), from});
        for (uint16_t i = 0; i < 4; i++) strip.push_back(uint16_t(from + i));
    }
    uint8_t* at = mesh.data() + pcmodel::kHeader + BrokenLayer::kVertices * pcmodel::kVertexSize + 1;
    std::memcpy(at, strip.data(), strip.size() * 2);
    const uint32_t group[] = {0xFFFF0000, kIndices - 2, kOpaque};
    static_assert(sizeof group == kGroupSize);
    std::memcpy(at + strip.size() * 2 + 3, group, sizeof group);
}

uint32_t QuadsMade(X86Context& ctx, uint16_t slot) {
    if (g_made.record) return g_made.record;
    if (g_quads.mesh.empty()) ShapeQuads();
    g_quads.tried = false, g_quads.vertex_buffer = g_quads.index_buffer = 0;
    const X86Context before = ctx;
    const uint16_t slots[] = {slot};
    const bool made = pcmodel::Build(ctx, g_quads, kRing, slots);
    ctx = before;
    g_made = {made ? g_quads.data : 0, g_quads.vertex_buffer, g_quads.index_buffer};
    return g_made.record;
}

}  // namespace

void game::StartBroken(uint32_t record) { g_ready.clear(), g_like = record; }

uint32_t game::BrokenRecord(X86Context& ctx, const BrokenLayer& layer, Blend blend, uint16_t slot, size_t which) {
    if (layer.vertices.empty() || !slot) return 0;
    const uint32_t record = QuadsMade(ctx, slot);
    if (!record) return 0;
    const pcmodel::Layout l(g_quads);
    const uint32_t at = record + l.copies_at + g_ring * l.copy_size;
    g_ring = (g_ring + 1) % kRing;
    auto* out = &G<BrokenLayer::Vertex>(at);
    for (size_t i = 0; i < BrokenLayer::kVertices; i++) out[i] = layer.vertices[std::min(i, layer.vertices.size() - 1)];
    g_ready.push_back({which, at, blend == Blend::Opaque ? kOpaque : blend == Blend::Added ? kAdded : kTaken, slot});
    return record;
}

size_t game::BrokenGlass(X86Context& ctx, size_t screen, const Pane& glass, uint32_t* draws, size_t count) {
    constexpr float kDarkOver = 0.004f, kLightOver = 0.005f;
    const bool dead = StateOf(screen) == Broken::Dead;
    const auto layer = [&](const BrokenLayer& l, Blend blend, BrokenShows shows) {
        if (const uint32_t ours = BrokenRecord(ctx, l, blend, BrokenPicture(ctx, shows), count)) draws[count++] = ours;
    };
    if (dead) layer(Whole({.corners = glass.corners, .normal = glass.normal, .colour = 0xFF808080}, 0), Blend::Opaque, BrokenShows::Dead);
    layer(Cracks(screen, glass, kDarkOver, dead ? 0.35f : 1), Blend::Taken, BrokenShows::Dark);
    layer(Cracks(screen, glass, kLightOver, dead ? 0.62f : 0.9f), Blend::Added, BrokenShows::Light);
    return count;
}

void game::BrokenPart(size_t which) {
    gpu::wall_light::NoWall(false);
    constexpr uint32_t kVertexBuffers = 0x2DECEC, kVertexBufferSize = 0x24, kLikeFrom = 0x20, kLikeTo = 0x4C;
    for (const Ready& r : g_ready) {
        if (r.which != which) continue;
        gpu::wall_light::NoWall(true);
        W32(kVertexBuffers + g_made.vertex * kVertexBufferSize + 4, r.vertices);
        const uint32_t group = R32(g_made.record + kGroups);
        G<uint16_t>(group) = r.slot;
        W32(group + 8, r.states);
        std::memcpy(&G<uint8_t>(g_made.record + kLikeFrom), &G<uint8_t>(g_like + kLikeFrom), kLikeTo - kLikeFrom);
    }
}

void game::BrokenDrawn() {
    g_ready.clear();
    gpu::wall_light::NoWall(false);
}

void game::FreeBroken(X86Context& ctx) {
    g_ready.clear();
    if (g_made.vertex || g_made.index) FreeMeshBuffers(ctx, g_made.vertex, g_made.index);
    g_made = {};
}

void game::ForgetBrokenBuffers() { g_made.vertex = g_made.index = 0; }

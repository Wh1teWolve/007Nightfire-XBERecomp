#include "game/glock18.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iterator>
#include <string_view>
#include <vector>

#include "common/save_keep.h"
#include "core/log.h"
#include "game/pc_guns.h"
#include "game/pc_model.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

// its longer magazine holds more than the Glock 17's 18
constexpr uint32_t kRoundsHeld = 0x18CFA0 + 0x0C * 0x10C + 0x92;  // u16, in its weapon record
constexpr uint16_t kRounds = 25;
using pcmodel::kHeader;
using pcmodel::kVertexSize;

constexpr uint32_t kMeshes = 0x2A0E68, kTableSize = 0x800;
constexpr uint32_t kCount = 0x08, kIndexCount = 0x0C, kGroupCount = 0x10, kName = 0x2C, kGroups = 0x54;  // in a record
constexpr uint32_t kGroupSize = 12, kTriangles = 4;

struct Vertex {
    float at[3];
    uint32_t normal, colour;
    float u, v;
};
static_assert(sizeof(Vertex) == kVertexSize);

// a block along the gun, z, its edges cut above or below
struct Piece {
    float x, half, low, high, from, to, bevel;
    bool above = true;
    float lean = 0;  // how far back it goes for each length down
};
constexpr float kMiddle = -0.0015f;  // the model in hand is a little aside
// round the barrel: as wide as the slide, with slots in its top
constexpr Piece kCompensator[] = {
    {kMiddle, 0.0235f, 0.089f, 0.117f, 0.240f, 0.290f, 0.005f, false},
    {kMiddle, 0.0235f, 0.117f, 0.1325f, 0.240f, 0.253f, 0.005f},
    {kMiddle, 0.0235f, 0.117f, 0.1325f, 0.260f, 0.270f, 0.005f},
    {kMiddle, 0.0235f, 0.117f, 0.1325f, 0.277f, 0.290f, 0.005f},
};
// slanted cuts in the front of the slide's sides
constexpr Piece kCuts[] = {
    {kMiddle + 0.0238f, 0.0012f, 0.0885f, 0.1255f, 0.084f, 0.234f, 0.0002f},
    {kMiddle - 0.0238f, 0.0012f, 0.0885f, 0.1255f, 0.084f, 0.234f, 0.0002f},
};
// three grooves across the slide's back, inside the game's own outline; only just over it, gold_hlsl.h gives them depth
constexpr Piece kGrooves[] = {
    {kMiddle + 0.0013f, 0.0138f, 0.0945f, 0.0983f, -0.1804f, -0.178f, 0.0002f},
    {kMiddle + 0.0013f, 0.0138f, 0.1035f, 0.1073f, -0.1804f, -0.178f, 0.0002f},
    {kMiddle + 0.0013f, 0.0138f, 0.1125f, 0.1163f, -0.1804f, -0.178f, 0.0002f},
};
// what is lower goes down along the grip
struct Magazine {
    float from, down, behind;
};
// the model in others' hands is the same one smaller
constexpr Piece kSmallMagazine = {0, 0.0108f, -0.137f, -0.0715f, -0.1362f, -0.0822f, 0.001f, true, 0.5236f};  // it has none in the grip
constexpr float kSmaller = 0.596f, kTop = 0.132f, kSmallTop = 0.076f, kBack = -0.18f, kSmallBack = -0.129f;
constexpr float kSmallFurther = 0.0005f;  // its back is a little further out than the rest


struct Part {
    std::string_view name;
    uint32_t vertices;  // a mission has them twice, for a pass of shine
    bool compensator = false, slide = false, small = false;
    Magazine magazine{};
    float lift = 0;  // on the ground, which the model's own lower end stands on
} constexpr kParts[] = {
    {"Grip", 478, true},
    {"Grip1", 478, true},
    {"Slide", 121, false, true},
    {"Slide1", 121, false, true},
    {"Clip", 70, false, false, false, {-0.09f, 0.100f, 0.0527f}},
    {"Glock_3rd_LOD0", 508, true, true, true, {-0.0745f, 0.060f, 0.0314f}},
    {"Glock_3rd_LOD0", 508, true, true, true, {-0.0745f, 0.060f, 0.0314f}, 0.060f},
};
// plain metal of the slide in the gun's texture
// (gold_hlsl.h finds its place on the slide's cut sides from these)
constexpr float kPlainU = 0.40f, kPlainV = 0.014f, kPlainWide = 0.2f, kPlainHigh = 0.07f;
// a finish of its own: whole turns of the texture added to u, which d3d::Detail::Marks tells them by (gold_hlsl.h)
enum class Finish { Plain = 0, Cuts = 32, Groove = 48 };

struct Made {
    uint32_t record = 0;  // the mesh looked at
    uint32_t ours = 0, vertex = 0, index = 0;
} g_made[std::size(kParts)];
save::Keep g_keep{g_made};
pcmodel::Model g_models[std::size(kParts)];
game::Glock18 g_drawn = game::Glock18::None;

// the game's normals point into the model; 11, 11 and 10 bits
uint32_t Pack(const float* n) {
    auto bits = [](float v, int count) { return uint32_t(std::lround(v * float((1 << (count - 1)) - 1))) & ((1u << count) - 1); };
    return bits(n[0], 11) | bits(n[1], 11) << 11 | bits(n[2], 10) << 22;
}

struct Block {
    std::vector<Vertex> vertices;
    Piece piece{};
    Finish finish = Finish::Plain;

    // a flat face seen from outside the middle, as a fan
    void Face(const std::vector<std::array<float, 3>>& corners, const std::array<float, 3>& out) {
        float inward[3] = {-out[0], -out[1], -out[2]};
        float tilt = out[2] * piece.lean;  // a leaning end faces up or down a little
        if (tilt) {
            float length = std::hypot(tilt, out[2]);
            inward[1] = tilt / length, inward[2] = -out[2] / length;
        }
        for (size_t i = 1; i + 1 < corners.size(); i++) {
            std::array<float, 3> t[3] = {corners[0], corners[i], corners[i + 1]};
            float a[3], b[3];
            for (int k = 0; k < 3; k++) a[k] = t[1][k] - t[0][k], b[k] = t[2][k] - t[0][k];
            float along = (a[1] * b[2] - a[2] * b[1]) * inward[0] + (a[2] * b[0] - a[0] * b[2]) * inward[1] +
                          (a[0] * b[1] - a[1] * b[0]) * inward[2];
            if (along < 0) std::swap(t[1], t[2]);
            for (auto at : t) {
                float u = kPlainU + (at[2] - piece.from) / (piece.to - piece.from) * kPlainWide;
                float v = kPlainV + (piece.high - at[1]) / (piece.high - piece.low) * kPlainHigh;
                u += float(finish);
                at[2] -= (piece.high - at[1]) * piece.lean;
                vertices.push_back({{at[0], at[1], at[2]}, Pack(inward), 0xFFFFFFFF, u, v});
            }
        }
    }

    void Add(const Piece& p) {
        piece = p;
        auto [x, h, low, high, back, front, b, above, lean] = p;
        std::vector<std::array<float, 2>> ring;
        if (above) ring = {{x - h, low}, {x + h, low}, {x + h, high - b}, {x + h - b, high}, {x - h + b, high}, {x - h, high - b}};
        else ring = {{x - h, low + b}, {x - h + b, low}, {x + h - b, low}, {x + h, low + b}, {x + h, high}, {x - h, high}};
        for (size_t i = 0; i < ring.size(); i++) {
            auto [x0, y0] = ring[i];
            auto [x1, y1] = ring[(i + 1) % ring.size()];
            float length = std::hypot(x1 - x0, y1 - y0);
            Face({{x0, y0, p.from}, {x1, y1, p.from}, {x1, y1, p.to}, {x0, y0, p.to}}, {(y1 - y0) / length, (x0 - x1) / length, 0});
        }
        for (float z : {p.from, p.to}) {
            std::vector<std::array<float, 3>> end;
            for (auto [side, y] : ring) end.push_back({side, y, z});
            Face(end, {0, 0, z == p.from ? -1.0f : 1.0f});
        }
    }
};

Piece Smaller(Piece p) {
    auto up = [](float y) { return kSmallTop + (y - kTop) * kSmaller; };
    auto along = [](float z) { return kSmallBack + (z - kBack) * kSmaller; };
    return {(p.x - kMiddle) * kSmaller, p.half * kSmaller, up(p.low), up(p.high), along(p.from), along(p.to), p.bevel * kSmaller, p.above};
}

// the mesh as a file of ours has it, with what is this gun's own; empty if it is another
std::vector<uint8_t> Make(uint32_t record, const Part& part) {
    uint32_t count = R32(record + kCount), index_count = R32(record + kIndexCount), group_count = R32(record + kGroupCount);
    uint32_t table = R32(record + kGroups), index_at = table - 2 - index_count * 2;
    if (index_at - (record + kHeader + count * kVertexSize) > 16) return {};
    std::vector<Vertex> vertices(count);
    std::memcpy(vertices.data(), &G<uint8_t>(record + kHeader), count * kVertexSize);
    std::vector<uint8_t> groups(group_count * kGroupSize);
    std::memcpy(groups.data(), &G<uint8_t>(table), groups.size());
    std::vector<uint16_t> strips(index_count);
    std::memcpy(strips.data(), &G<uint8_t>(index_at), index_count * 2);

    if (part.magazine.down)
        for (Vertex& v : vertices)
            if (v.at[1] < part.magazine.from) v.at[1] -= part.magazine.down, v.at[2] -= part.magazine.behind;

    if (part.compensator || part.slide) {
        // into the group with the front end of it, whose texture has the slide
        auto front = std::ranges::max_element(vertices, {}, [](const Vertex& v) { return v.at[2]; });
        uint32_t at = 0, group = 0, triangles = 0;
        for (; group < group_count; group++, at += triangles + 2) {
            std::memcpy(&triangles, &groups[group * kGroupSize + kTriangles], 4);
            if (triangles + 2 > index_count - at) return {};
            auto own = strips.begin() + at;
            if (std::any_of(own, own + triangles + 2, [&](uint16_t i) { return i < count && vertices[i].at[2] > front->at[2] - 0.001f; }))
                break;
        }
        if (group == group_count) return {};
        Block block;
        auto add = [&](const Piece& p) { block.Add(part.small ? Smaller(p) : p); };
        if (part.compensator) std::ranges::for_each(kCompensator, add);
        if (part.small) block.Add(kSmallMagazine);
        if (part.slide) {
            block.finish = Finish::Cuts;
            std::ranges::for_each(kCuts, add);
            block.finish = Finish::Groove;
            for (Piece p : kGrooves) {
                if (part.small) p.from -= kSmallFurther / kSmaller;
                add(p);
            }
        }
        uint32_t end = at + triangles + 2;
        std::vector<uint16_t> more;
        auto last = [&] { return more.empty() ? strips[end - 1] : more.back(); };
        for (size_t i = 0; i < block.vertices.size(); i += 3) {
            auto first = uint16_t(vertices.size() + i);
            more.insert(more.end(), {last(), first});
            if ((triangles + 2 + more.size()) % 2) more.push_back(first);  // each triangle where the strip's winding is even
            more.insert(more.end(), {first, uint16_t(first + 1), uint16_t(first + 2)});
        }
        strips.insert(strips.begin() + end, more.begin(), more.end());
        vertices.insert(vertices.end(), block.vertices.begin(), block.vertices.end());
        triangles += uint32_t(more.size());
        std::memcpy(&groups[group * kGroupSize + kTriangles], &triangles, 4);
    }

    for (Vertex& v : vertices) v.at[1] += part.lift;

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

void Free(X86Context& ctx, Made& made) {
    if (made.vertex || made.index) game::FreeMeshBuffers(ctx, made.vertex, made.index);
    made = {};
}

}  // namespace

void game::DrawsGlock18(Glock18 drawn) { g_drawn = drawn; }

uint32_t game::Glock18Part(X86Context& ctx, uint32_t mesh) {
    if (g_drawn == Glock18::None) return 0;
    uint32_t record = mesh && mesh < kTableSize ? R32(kMeshes + mesh * 4) : 0;
    if (!record) return 0;
    const char* at = &G<char>(record + kName);
    std::string_view name(at, strnlen(at, 0x20));
    uint32_t count = R32(record + kCount);
    for (size_t i = 0; i < std::size(kParts); i++) {
        const Part& part = kParts[i];
        if (name != part.name || (count != part.vertices && count != part.vertices * 2)) continue;
        if (part.small && (g_drawn == Glock18::Lying) != (part.lift > 0)) continue;
        Made& made = g_made[i];
        if (made.record == record) return made.vertex && made.index ? made.ours : 0;
        Free(ctx, made);
        made.record = record;
        pcmodel::Model& m = g_models[i];
        std::vector<uint8_t> own = Make(record, part);
        LOGR("glock 18: %s %s", at, own.empty() ? "is not the mesh known" : "made");
        if (own.empty()) return 0;
        if (own.size() != m.mesh.size()) m.data = 0;  // another level's may be larger
        m.mesh = std::move(own);
        std::vector<uint16_t> slots;
        for (uint32_t g = 0; g < R32(record + kGroupCount); g++) slots.push_back(G<uint16_t>(R32(record + kGroups) + g * kGroupSize));
        m.tried = false;
        pcmodel::Build(ctx, m, 1, slots);
        made.ours = m.data, made.vertex = m.vertex_buffer, made.index = m.index_buffer;
        return made.vertex && made.index ? made.ours : 0;
    }
    return 0;
}

void game::StartGlock18(X86Context& ctx) {
    G<uint16_t>(kRoundsHeld) = kRounds;
    for (Made& made : g_made) Free(ctx, made);
}

void game::ForgetGlock18Buffers() {
    for (Made& made : g_made) made.vertex = made.index = 0;
}

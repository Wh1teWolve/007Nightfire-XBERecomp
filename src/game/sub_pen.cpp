#include "game/sub_pen.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <utility>

#include "common/options.h"
#include "common/save_keep.h"
#include "game/gadget_body.h"
#include "game/scene_pass.h"
#include "game/shot_shape.h"
#include "kernel/memory.h"

namespace {

using bones::V;
using kernel::G;
using kernel::R32;

constexpr uint32_t kLevel = 0x1F658C, kSubPen = 0x07000025, kItemMesh = 4;
constexpr uint32_t kVertexCount = 0x08, kGroupCount = 0x10, kVertices = 0x60, kVertexSize = 28;

struct Run {
    uint16_t from, to;  // corners of a mesh of the level: the first and the one after the last
};
// The level's consoles, by name and size: maps of our own may have this level's number too.
struct Own {
    const char* name;
    uint32_t vertices, groups;
    size_t first, parts;  // of ours, each near and then far
    std::span<const Run> gone;
    std::span<const uint16_t> quads;  // the screens': the first of four corners each
};
#include "game/sub_pen.inc"

constexpr auto kModels = [] {
    std::array<game::GadgetBody::Part, kParts> parts{};
    for (size_t i = 1; i < kParts; i++) parts[i].like = 0;
    return parts;
}();
static_assert(kParts <= game::GadgetBody::kMost);
constexpr uint32_t kMagic = 0x31435053;  // "SPC1"
game::GadgetBody g_consoles("sub pen consoles", L"sub_pen.pcg", kMagic, nullptr, kModels);

uint32_t g_drawn[std::size(kOwn)];  // the level's records that ours are there instead of
save::Keep g_keep{g_drawn};

const Own* OwnOf(uint32_t record) {
    if (!record || R32(kLevel) != kSubPen) return nullptr;
    const uint32_t vertices = R32(record + kVertexCount), groups = R32(record + kGroupCount);
    for (const Own& o : kOwn)
        if (o.vertices == vertices && o.groups == groups && game::MeshNamed(record, o.name)) return &o;
    return nullptr;
}

// moves the level's own far down, or back; it lies at -10
void Hide(const Own& own, uint32_t record, bool hidden) {
    constexpr float kDown = 1024;
    const auto height = [&](uint32_t corner) -> float& { return G<float>(record + kVertices + corner * kVertexSize + 4); };
    if ((height(own.gone[0].from) < -kDown / 2) == hidden) return;
    for (const Run& run : own.gone)
        for (uint32_t i = run.from; i < run.to; i++) height(i) += hidden ? -kDown : kDown;
}

bool On() { return game::Opt().modern_terminals && g_consoles.Here(); }

float Away(V eye, const bones::Box& b) {
    const V in{std::clamp(eye.x, b.low.x, b.high.x), std::clamp(eye.y, b.low.y, b.high.y), std::clamp(eye.z, b.low.z, b.high.z)};
    return bones::Length(eye - in);
}

// what shots meet: the plates and the screens. A button or a knob is no place for a hole's mark.
const game::ShotShape& ShapeOf(size_t n) {
    constexpr float kLeast = 0.09f;
    static game::ShotShape shapes[std::size(kOwn)];
    game::ShotShape& shape = shapes[n];
    if (shape.triangles.empty()) {
        const Own& own = kOwn[n];
        for (size_t i = 0; i < own.parts; i++) game::AddShape(shape, g_consoles.Shape(own.first + i * 2 + 1), kLeast);
        for (const uint16_t quad : own.quads) {
            std::array<V, 4> c;
            for (uint32_t i = 0; i < 4; i++) c[i] = G<V>(g_drawn[n] + kVertices + (quad + i) * kVertexSize);
            // the level's go across: with the first pair turned they go round
            if (bones::Dot(c[1] - c[0], c[3] - c[2]) > 0) std::swap(c[2], c[3]);
            game::AddQuad(shape, c);
        }
    }
    return shape;
}

}  // namespace

std::span<const uint32_t> game::SubPen(X86Context& ctx, uint32_t item) {
    // where a console is told from its simpler twin no more: a button's side is less than a pixel
    constexpr float kFar = 6, kUsual = 0.75f;  // the picture's half width at one metre; a scope's is less, and it sees farther
    const uint32_t record = item ? MeshRecord(R32(item + kItemMesh)) : 0;
    const Own* own = OwnOf(record);
    if (!own) return {};
    static uint32_t draws[1 + kParts / 2];
    size_t made = 0;
    draws[0] = record;
    if (On()) {
        const V eye = Eye();
        const float half = BasePassParams()[0], far = half > 0.01f && half < kUsual ? kFar * kUsual / half : kFar;
        const bool low = SurfaceQuality() == kSurfaceLow;
        while (made < own->parts) {
            const size_t near = own->first + made * 2;
            const size_t part = near + (low || Away(eye, g_consoles.Extent(near)) > far ? 1 : 0);
            const uint32_t ours = g_consoles.Made(ctx, part, record);
            if (!ours) break;
            draws[++made] = ours;
        }
    }
    const bool ours = made == own->parts;  // not all could be: the level's own
    Hide(*own, record, ours);
    g_drawn[own - kOwn] = ours ? record : 0;
    if (!ours) return {};
    return {draws, made + 1};
}

bool game::OnSubPen(uint32_t thing, V from, V way, float length, V& at, V& normal) {
    constexpr uint32_t kItem = 0xB4;
    constexpr float kBefore = 0.6f, kPast = 0.15f;  // of where it was stopped
    if (R32(kLevel) != kSubPen || !On()) return false;
    const uint32_t item = thing ? R32(thing + kItem) : 0, record = item ? MeshRecord(R32(item + kItemMesh)) : 0;
    if (thing && !record) return false;
    const float start = std::max(length - kBefore, 0.0f);
    const V first = from + way * start;
    float far = length - start + kPast;
    bool met = false;
    for (size_t i = 0; i < std::size(kOwn); i++)
        if (g_drawn[i] && (!thing || g_drawn[i] == record)) met |= Meets(ShapeOf(i), first, way, far, normal);
    if (met) at = first + way * far;
    return met;
}

void game::FreeSubPen(X86Context& ctx) {
    g_consoles.Free(ctx);
    std::ranges::fill(g_drawn, 0u);
}
void game::ForgetSubPenBuffers() { g_consoles.ForgetBuffers(); }

// Blood on characters. Characters of one kind share their textures, so a stain isn't put into those: each stained
// part of a character (a group of one of its meshes) gets textures of its own with the blood alone, laid out as the
// skin's is, and its stained triangles are drawn a second time with them over the first. The blood is put where the
// skin's triangles near the wound are in the texture, by each texel's place on the body, so it goes over seams and
// round limbs.
//
// A suit's halves are mirrored onto the same part of its texture, and a pouch's picture is on every pouch. So that
// blood on one isn't on the other, triangles that lie over one another in the texture are put on different layers, each
// with a stain texture of its own.
#include "game/stains.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <list>
#include <map>
#include <utility>
#include <vector>

#include "common/guest_call.h"
#include "core/log.h"
#include "game/blood_texture.h"
#include "game/character_hit.h"
#include "game/fpsfixes/step.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMeshGroups = 0x10;  // in the mesh's record
constexpr uint32_t kMeshRecords = 0x2A0E68;
constexpr uint32_t kFromCharacterDraw = 0x16E7E;  // 0xE0960's return address in 0x16C20

constexpr uint32_t kSize = 256;       // a stain texture's side
constexpr size_t kMostStains = 96;    // textures, 170 KB each; the one longest without a new wound goes first
constexpr uint32_t kMostTriangles = 2048;  // drawn of one
constexpr uint32_t kStripStep = 6;         // indices each takes in the strip

struct V {
    float x, y, z;
};
V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V operator*(V a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V Cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V Unit(V a) {
    float l = std::sqrt(Dot(a, a));
    return l > 1e-6f ? a * (1.0f / l) : V{0.0f, 1.0f, 0.0f};
}
V From(const float v[3]) { return {v[0], v[1], v[2]}; }

struct Texture {
    uint32_t header = 0;
    uint32_t indices = 0;  // for kMostTriangles
};

struct Stain {
    uint32_t object, mesh, group;
    uint8_t layer;
    Texture texture;
    game::Picture picture;
    bool changed;
    std::vector<bool> drawn;  // by the triangle's number
    uint32_t triangles;
};
std::list<Stain> g_stains;  // the last wounded first
std::vector<Texture> g_free;  // textures without a stain
size_t g_made = 0;

void Clear(game::Picture& p) {
    p.width = p.height = kSize;
    p.alpha.assign(kSize * kSize, 0);
    p.grey.assign(kSize * kSize, 150);
}

Texture TakeTexture(const game::Picture& clean) {
    if (g_free.empty() && g_made < kMostStains) {
        Texture made{game::MakeBloodTexture(clean), mem::AllocSystem(kMostTriangles * kStripStep * 2)};
        if (made.header && made.indices) {
            g_made++;
            return made;
        }
        static bool logged = false;
        if (!logged) LOGR("stains: no memory past %zu textures", g_made);
        logged = true;
    }
    if (g_free.empty() && !g_stains.empty()) {
        g_free.push_back(g_stains.back().texture);
        g_stains.pop_back();
    }
    if (g_free.empty()) return {};
    Texture texture = g_free.back();
    g_free.pop_back();
    return texture;
}

struct Texels {
    float u[3], v[3], det;
    int x0, x1, y0, y1;
};

// a triangle in texels, with margin texels round it; false if there is nothing of it
bool TexelsOf(const game::SkinTriangle& t, float margin, Texels& out) {
    for (int i = 0; i < 3; i++) {
        out.u[i] = t.uv[i][0] * float(kSize), out.v[i] = t.uv[i][1] * float(kSize);
    }
    const float *u = out.u, *v = out.v;
    out.det = (u[1] - u[0]) * (v[2] - v[0]) - (u[2] - u[0]) * (v[1] - v[0]);
    if (std::abs(out.det) < 1e-4f) return false;
    out.x0 = int(std::floor(std::min({u[0], u[1], u[2]}) - margin)), out.x1 = int(std::max({u[0], u[1], u[2]}) + margin);
    out.y0 = int(std::floor(std::min({v[0], v[1], v[2]}) - margin)), out.y1 = int(std::max({v[0], v[1], v[2]}) + margin);
    return out.x1 - out.x0 <= int(kSize) * 2 && out.y1 - out.y0 <= int(kSize) * 2;
}

uint32_t TexelAt(int x, int y) { return (uint32_t(y) & (kSize - 1)) * kSize + (uint32_t(x) & (kSize - 1)); }

// a texel's place in the triangle, along its sides from the first corner
void Place(const Texels& t, int x, int y, float& s, float& w) {
    float px = float(x) + 0.5f - t.u[0], py = float(y) + 0.5f - t.v[0];
    s = (px * (t.v[2] - t.v[0]) - py * (t.u[2] - t.u[0])) / t.det;
    w = (py * (t.u[1] - t.u[0]) - px * (t.v[1] - t.v[0])) / t.det;
}

constexpr uint8_t kLayers = 8;
constexpr uint8_t kNoLayer = 0xFF;  // over too many others: never stained

// a mesh's group: its triangles' layers, by number
using Layers = std::vector<uint8_t>;
std::map<std::pair<uint32_t, uint32_t>, Layers> g_layers;  // by mesh and group
std::map<uint32_t, float> g_outwards;  // by mesh: 1 if its triangles' normals, as they are wound, point out of it

// the texels a triangle has the middle of
void AddTexels(const game::SkinTriangle& t, std::vector<uint32_t>& out) {
    Texels x;
    if (!TexelsOf(t, 0.0f, x)) return;
    for (int py = x.y0; py <= x.y1; py++) {
        for (int px = x.x0; px <= x.x1; px++) {
            float s, w;
            Place(x, px, py, s, w);
            if (s >= 0.0f && w >= 0.0f && s + w <= 1.0f) out.push_back(TexelAt(px, py));
        }
    }
}

// Triangles joined on the skin and facing the same way in the texture are kept on one layer, so few edges lie between
// layers; a mirrored half faces the other way, so it is apart from the half it is joined to.
Layers MakeLayers(const std::vector<const game::SkinTriangle*>& triangles) {
    std::vector<size_t> joined(triangles.size());
    for (size_t i = 0; i < joined.size(); i++) joined[i] = i;
    auto root = [&](size_t i) {
        while (joined[i] != i) i = joined[i] = joined[joined[i]];
        return i;
    };
    std::map<std::pair<uint16_t, bool>, size_t> by_vertex;
    uint32_t most = 0;
    for (size_t i = 0; i < triangles.size(); i++) {
        const game::SkinTriangle& t = *triangles[i];
        most = std::max(most, t.number);
        float way = (t.uv[1][0] - t.uv[0][0]) * (t.uv[2][1] - t.uv[0][1]) -
                    (t.uv[2][0] - t.uv[0][0]) * (t.uv[1][1] - t.uv[0][1]);
        if (way == 0.0f) continue;
        for (uint16_t index : t.index) {
            auto [it, fresh] = by_vertex.try_emplace({index, way > 0.0f}, i);
            if (!fresh) joined[root(i)] = root(it->second);
        }
    }
    std::map<size_t, std::vector<size_t>> by_root;
    for (size_t i = 0; i < triangles.size(); i++) by_root[root(i)].push_back(i);
    std::vector<std::vector<size_t>> pieces;
    for (auto& [first, piece] : by_root) pieces.push_back(std::move(piece));
    std::stable_sort(pieces.begin(), pieces.end(), [](const auto& a, const auto& b) { return a.size() > b.size(); });

    Layers out(most + 1, kNoLayer);
    std::vector<std::vector<bool>> taken;
    std::vector<uint32_t> texels;
    // the first layer with room, none if there is none
    auto put = [&](uint8_t prefer) {
        auto room = [&](uint8_t layer) {
            if (layer >= taken.size()) return true;
            size_t over = 0;
            for (uint32_t at : texels) over += taken[layer][at];
            return over * 50 <= texels.size();  // edges share a few
        };
        uint8_t layer = prefer < kLayers && room(prefer) ? prefer : 0;
        while (layer < kLayers && !room(layer)) layer++;
        if (layer == kLayers) return kNoLayer;
        while (layer >= taken.size()) taken.emplace_back(kSize * kSize, false);
        for (uint32_t at : texels) taken[layer][at] = true;
        return layer;
    };
    for (const std::vector<size_t>& piece : pieces) {
        texels.clear();
        for (size_t i : piece) AddTexels(*triangles[i], texels);
        size_t all = texels.size();
        std::vector<uint32_t> once = texels;
        std::sort(once.begin(), once.end());
        once.erase(std::unique(once.begin(), once.end()), once.end());
        if ((all - once.size()) * 50 <= all) {  // not over itself
            uint8_t layer = put(0);
            if (layer != kNoLayer) {
                for (size_t i : piece) out[triangles[i]->number] = layer;
                continue;
            }
        }
        uint8_t last = 0;
        for (size_t i : piece) {
            texels.clear();
            AddTexels(*triangles[i], texels);
            uint8_t layer = put(last);
            out[triangles[i]->number] = layer;
            if (layer != kNoLayer) last = layer;
        }
    }
    return out;
}

void LearnMeshes(X86Context& ctx, uint32_t character, V at) {
    constexpr float kAll = 100.0f;
    float middle[3] = {at.x, at.y, at.z};
    static std::vector<game::SkinTriangle> triangles;
    triangles.clear();
    game::TrianglesNear(ctx, character, middle, kAll, [](const game::SkinTriangle& t) {
        if (!g_layers.contains({t.mesh, t.group})) triangles.push_back(t);
    });
    std::map<std::pair<uint32_t, uint32_t>, std::vector<const game::SkinTriangle*>> groups;
    std::map<uint32_t, float> volumes;
    for (const game::SkinTriangle& t : triangles) {
        groups[{t.mesh, t.group}].push_back(&t);
        volumes[t.mesh] += Dot(From(t.at[0]) - at, Cross(From(t.at[1]) - at, From(t.at[2]) - at));
    }
    for (const auto& [mesh, volume] : volumes) g_outwards.try_emplace(mesh, volume < 0.0f ? -1.0f : 1.0f);
    for (const auto& [key, group] : groups) {
        Layers layers = MakeLayers(group);
        int most = 0, none = 0;
        for (uint8_t l : layers) {
            if (l == kNoLayer) none++;
            else most = std::max(most, l + 1);
        }
        LOGR("stains: mesh %08X group %u: %zu triangles on %d layers, %d on none", key.first, key.second,
             layers.size(), most, none);
        g_layers.emplace(key, std::move(layers));
    }
}

Stain* StainOf(uint32_t object, uint32_t mesh, uint32_t group, uint8_t layer) {
    for (auto it = g_stains.begin(); it != g_stains.end(); ++it) {
        if (it->object != object || it->mesh != mesh || it->group != group || it->layer != layer) continue;
        g_stains.splice(g_stains.begin(), g_stains, it);
        return &g_stains.front();
    }
    Stain made{.object = object, .mesh = mesh, .group = group, .layer = layer, .texture = {}, .picture = {},
               .changed = true, .drawn = {}, .triangles = 0};
    Clear(made.picture);
    made.texture = TakeTexture(made.picture);
    if (!made.texture.header) return nullptr;
    g_stains.push_front(std::move(made));
    return &g_stains.front();
}

// has the triangle drawn with the stain from now on: in the strip, with empty triangles between it and the last
void DrawWith(Stain& stain, const game::SkinTriangle& t) {
    if (stain.drawn.size() <= t.number) stain.drawn.resize(t.number + 1);
    if (stain.drawn[t.number] || stain.triangles == kMostTriangles) return;
    stain.drawn[t.number] = true;
    // it begins at an odd place, where a strip's triangles are turned round
    const uint16_t strip[kStripStep] = {t.index[0], t.index[0], t.index[2], t.index[1], t.index[1], t.index[1]};
    uint32_t at = stain.texture.indices + stain.triangles * kStripStep * 2;
    for (uint32_t i = 0; i < kStripStep; i++) G<uint16_t>(at + i * 2) = strip[i];
    stain.triangles++;
}

// the blood a wound leaves round it
struct Patch {
    V at, out;         // out of the skin
    V side, other;     // along it, turned at random
    float reach;       // to the splat picture's edge
    const game::Picture* splat;
};

float Sample(const std::vector<uint8_t>& from, const game::Picture& p, float u, float v) {
    float x = std::clamp(u * float(p.width) - 0.5f, 0.0f, float(p.width - 1));
    float y = std::clamp(v * float(p.height) - 0.5f, 0.0f, float(p.height - 1));
    uint32_t xi = std::min(uint32_t(x), p.width - 2), yi = std::min(uint32_t(y), p.height - 2);
    float fx = x - float(xi), fy = y - float(yi);
    auto at = [&](uint32_t dx, uint32_t dy) { return float(from[(yi + dy) * p.width + xi + dx]); };
    return (at(0, 0) * (1 - fx) + at(1, 0) * fx) * (1 - fy) + (at(0, 1) * (1 - fx) + at(1, 1) * fx) * fy;
}

bool PaintTexel(game::Picture& p, uint32_t i, const Patch& patch, V at) {
    V off = at - patch.at;
    float deep = std::abs(Dot(off, patch.out)) / patch.reach;
    if (deep > 0.7f) return false;  // another limb
    float u = Dot(off, patch.side) / patch.reach, v = Dot(off, patch.other) / patch.reach;
    if (std::abs(u) >= 1.0f || std::abs(v) >= 1.0f) return false;
    float su = u * 0.5f + 0.5f, sv = v * 0.5f + 0.5f;
    float alpha = Sample(patch.splat->alpha, *patch.splat, su, sv);
    float grey = Sample(patch.splat->grey, *patch.splat, su, sv) * 0.62f;
    // the hole, and the cloth soaked round it
    float far = std::sqrt(u * u + v * v + deep * deep) * patch.reach;
    constexpr float kHole = 0.011f, kSoaked = 0.042f;
    float soaked = std::clamp(1.0f - far / kSoaked, 0.0f, 1.0f);
    alpha = std::max(alpha, 255.0f * std::min(soaked * 2.2f, 1.0f));
    if (far < kHole * 1.5f) grey *= 0.25f + 0.75f * std::clamp(far / kHole - 0.5f, 0.0f, 1.0f);
    alpha *= std::clamp((0.7f - deep) / 0.25f, 0.0f, 1.0f);
    if (alpha < 8.0f) return false;
    float old_alpha = float(p.alpha[i]), old_grey = float(p.grey[i]);
    float share = alpha / std::max(alpha + old_alpha * (1.0f - alpha / 255.0f), 1.0f);
    p.alpha[i] = uint8_t(std::min(alpha + old_alpha * (1.0f - alpha / 255.0f), 255.0f));
    p.grey[i] = uint8_t(std::clamp(std::min(old_grey + (grey - old_grey) * share, 255.0f), 0.0f, 255.0f));
    return true;
}

void PaintTriangle(const game::SkinTriangle& t, uint32_t object, const Patch& patch) {
    V a = From(t.at[0]), ab = From(t.at[1]) - a, ac = From(t.at[2]) - a;
    auto layers = g_layers.find({t.mesh, t.group});
    if (layers == g_layers.end() || t.number >= layers->second.size()) return;
    uint8_t layer = layers->second[t.number];
    if (layer == kNoLayer) return;
    // not the far side of a thin limb, which would look hit twice
    constexpr float kAway = -0.3f;
    if (Dot(Unit(Cross(ab, ac)), patch.out) * g_outwards[t.mesh] < kAway) return;
    constexpr float kMargin = 1.0f;  // past the edges, for the filter
    Texels x;
    if (!TexelsOf(t, kMargin, x)) return;
    // how far over an edge a texel may be, in the triangle's own measure
    auto slack = [&](int from, int to) {
        return kMargin * std::hypot(x.u[to] - x.u[from], x.v[to] - x.v[from]) / std::abs(x.det);
    };
    float slack_s = slack(0, 2), slack_t = slack(0, 1), slack_r = slack(1, 2);
    Stain* stain = nullptr;
    bool painted = false;
    for (int py = x.y0; py <= x.y1; py++) {
        for (int px = x.x0; px <= x.x1; px++) {
            float s, w;
            Place(x, px, py, s, w);
            if (s < -slack_s || w < -slack_t || 1.0f - s - w < -slack_r) continue;
            V at = a + ab * s + ac * w;
            V off = at - patch.at;
            if (Dot(off, off) > 2.5f * patch.reach * patch.reach) continue;
            if (!stain) stain = StainOf(object, t.mesh, t.group, layer);
            if (!stain) return;
            if (PaintTexel(stain->picture, TexelAt(px, py), patch, at)) painted = true;
        }
    }
    if (!painted) return;
    stain->changed = true;
    DrawWith(*stain, t);
}

void Paint(X86Context& ctx, uint32_t character, V at, V out, float reach) {
    static uint32_t seed = 0x2F6E2B1u;
    seed = seed * 1664525u + 1013904223u;
    float turn = float(seed >> 8) / float(1u << 24) * 6.2831853f;
    V side = Unit(Cross(out, std::abs(out.y) < 0.9f ? V{0.0f, 1.0f, 0.0f} : V{1.0f, 0.0f, 0.0f}));
    V other = Cross(out, side);
    Patch patch{.at = at, .out = out,
                .side = side * std::cos(turn) + other * std::sin(turn),
                .other = other * std::cos(turn) - side * std::sin(turn), .reach = reach,
                .splat = &game::SplatPicture(int(seed >> 28) % game::kSplats)};
    LearnMeshes(ctx, character, at);
    float middle[3] = {at.x, at.y, at.z};
    game::TrianglesNear(ctx, character, middle, reach,
                        [&](const game::SkinTriangle& t) { PaintTriangle(t, character, patch); });
}

// a level's start frees the last one's characters and counts its frames from 1
void ForgetLastLevel() {
    static uint32_t last_frame = 0;
    uint32_t frame = R32(game::kFrameCount);
    if (frame < last_frame) {
        game::ForgetAllStains();
        g_layers.clear();
        g_outwards.clear();
    }
    last_frame = frame;
}

}  // namespace

void game::StainCharacter(X86Context& ctx, uint32_t character, const Wound& wound) {
    constexpr float kEntry = 0.15f, kExit = 0.22f;
    if (!character) return;
    ForgetLastLevel();
    Paint(ctx, character, From(wound.at), Unit(From(wound.normal)), kEntry);
    if (wound.through) Paint(ctx, character, From(wound.exit), Unit(From(wound.shot)), kExit);
}

void game::ForgetAllStains() {
    for (const Stain& s : g_stains) g_free.push_back(s.texture);
    g_stains.clear();
}

void game::ForgetStains(uint32_t object) {
    std::erase_if(g_stains, [object](const Stain& s) {
        if (s.object == object) g_free.push_back(s.texture);
        return s.object == object;
    });
}

// draws one of a character's meshes, cdecl (mesh, light?, object, the skin's matrices)
X86_EXTERN_FUNC(__imp__sub_000E0960);
X86_FUNC(sub_000E0960) {
    uint32_t from = R32(ctx.esp), mesh = R32(ctx.esp + 4), object = R32(ctx.esp + 12);
    __imp__sub_000E0960(ctx, base);
    if (g_stains.empty() || from != kFromCharacterDraw) return;
    uint32_t record = R32(kMeshRecords + R32(mesh + 4) * 4);
    static std::vector<std::vector<game::StainDraw>> groups;
    groups.assign(record ? R32(record + kMeshGroups) : 0, {});
    bool any = false;
    for (Stain& s : g_stains) {
        if (s.object != object || s.mesh != mesh || s.group >= groups.size() || !s.triangles) continue;
        if (s.changed) game::FillBloodTexture(s.texture.header, s.picture);
        s.changed = false;
        groups[s.group].push_back({s.texture.header, s.texture.indices, s.triangles * kStripStep});
        any = true;
    }
    if (!any) return;
    uint32_t eax = ctx.eax;
    game::DrawStains(ctx, groups, [&] {
        kernel::CallGuest(ctx, 0xDDE50, {mesh, 0x2ADE8C, 0});  // as 0xE0960 does, less the shadow
    });
    ctx.eax = eax;
}

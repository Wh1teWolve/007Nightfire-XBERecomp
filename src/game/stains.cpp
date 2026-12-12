// Blood on characters. Characters of one kind share their textures, so a stain isn't put into those: each stained
// part of a character (a group of one of its meshes) gets a texture of its own with the blood alone, laid out as the
// skin's is, and the mesh is drawn a second time with it over the first. The blood is put where the skin's triangles
// near the wound are in the texture, by each texel's place on the body, so it goes over seams and round limbs.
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

constexpr uint32_t kObjectData = 0xBC;
constexpr uint32_t kMeshGroups = 0x10;  // in the mesh's record
constexpr uint32_t kMeshRecords = 0x2A0E68;
constexpr uint32_t kFromCharacterDraw = 0x16E7E;  // 0xE0960's return address in 0x16C20

constexpr uint32_t kSize = 256;       // a stain texture's side
constexpr size_t kMostStains = 64;    // textures, 170 KB each; the one longest without a new wound goes first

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

struct Stain {
    uint32_t object, mesh, group;
    uint32_t texture;
    game::Picture picture;
    bool changed;
};
std::list<Stain> g_stains;  // the last wounded first
std::vector<uint32_t> g_free;  // textures without a stain
size_t g_made = 0;

void Clear(game::Picture& p) {
    p.width = p.height = kSize;
    p.alpha.assign(kSize * kSize, 0);
    p.grey.assign(kSize * kSize, 150);
}

uint32_t TakeTexture(const game::Picture& clean) {
    if (g_free.empty() && g_made < kMostStains) {
        if (uint32_t made = game::MakeBloodTexture(clean)) {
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
    if (g_free.empty()) return 0;
    uint32_t texture = g_free.back();
    g_free.pop_back();
    return texture;
}

// How many places on the body each texel is for. Two are the halves of a mirrored suit; a pouch's picture is on every
// pouch, and blood on one would be on all.
using Uses = std::vector<uint8_t>;
constexpr uint8_t kMostUses = 2;
std::map<std::pair<uint32_t, uint32_t>, Uses> g_uses;  // by mesh and group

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

void CountUses(X86Context& ctx, uint32_t character, V at) {
    constexpr float kAll = 100.0f;
    float middle[3] = {at.x, at.y, at.z};
    static std::vector<game::SkinTriangle> triangles;
    triangles.clear();
    game::TrianglesNear(ctx, character, middle, kAll, [](const game::SkinTriangle& t) { triangles.push_back(t); });
    std::map<std::pair<uint32_t, uint32_t>, Uses> fresh;
    for (const game::SkinTriangle& t : triangles) {
        std::pair<uint32_t, uint32_t> key{t.mesh, t.group};
        if (g_uses.contains(key)) continue;
        Uses& uses = fresh[key];
        if (uses.empty()) uses.assign(kSize * kSize, 0);
        Texels x;
        if (!TexelsOf(t, 0.0f, x)) continue;
        for (int py = x.y0; py <= x.y1; py++) {
            for (int px = x.x0; px <= x.x1; px++) {
                float s, w;
                Place(x, px, py, s, w);
                if (s < 0.0f || w < 0.0f || s + w > 1.0f) continue;
                uint8_t& n = uses[TexelAt(px, py)];
                if (n < 255) n++;
            }
        }
    }
    g_uses.merge(fresh);
}

Stain* StainOf(uint32_t object, uint32_t mesh, uint32_t group) {
    for (auto it = g_stains.begin(); it != g_stains.end(); ++it) {
        if (it->object != object || it->mesh != mesh || it->group != group) continue;
        g_stains.splice(g_stains.begin(), g_stains, it);
        return &g_stains.front();
    }
    Stain made{.object = object, .mesh = mesh, .group = group, .texture = 0, .picture = {}, .changed = true};
    Clear(made.picture);
    made.texture = TakeTexture(made.picture);
    if (!made.texture) return nullptr;
    g_stains.push_front(std::move(made));
    return &g_stains.front();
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

void PaintTexel(game::Picture& p, uint32_t i, const Patch& patch, V at) {
    V off = at - patch.at;
    float deep = std::abs(Dot(off, patch.out)) / patch.reach;
    if (deep > 0.7f) return;  // another limb
    float u = Dot(off, patch.side) / patch.reach, v = Dot(off, patch.other) / patch.reach;
    if (std::abs(u) >= 1.0f || std::abs(v) >= 1.0f) return;
    float su = u * 0.5f + 0.5f, sv = v * 0.5f + 0.5f;
    float alpha = Sample(patch.splat->alpha, *patch.splat, su, sv);
    float grey = Sample(patch.splat->grey, *patch.splat, su, sv) * 0.62f;
    // the hole, and the cloth soaked round it
    float far = std::sqrt(u * u + v * v) * patch.reach;
    constexpr float kHole = 0.011f, kSoaked = 0.05f;
    float soaked = std::clamp(1.0f - far / kSoaked, 0.0f, 1.0f);
    alpha = std::max(alpha, 255.0f * std::min(soaked * 2.2f, 1.0f));
    if (far < kHole * 1.5f) grey *= 0.25f + 0.75f * std::clamp(far / kHole - 0.5f, 0.0f, 1.0f);
    alpha *= std::clamp((0.7f - deep) / 0.25f, 0.0f, 1.0f);
    if (alpha < 8.0f) return;
    float old_alpha = float(p.alpha[i]), old_grey = float(p.grey[i]);
    float share = alpha / std::max(alpha + old_alpha * (1.0f - alpha / 255.0f), 1.0f);
    p.alpha[i] = uint8_t(std::min(alpha + old_alpha * (1.0f - alpha / 255.0f), 255.0f));
    p.grey[i] = uint8_t(std::clamp(std::min(old_grey + (grey - old_grey) * share, 255.0f), 0.0f, 255.0f));
}

void PaintTriangle(const game::SkinTriangle& t, uint32_t object, const Patch& patch) {
    V a = From(t.at[0]), ab = From(t.at[1]) - a, ac = From(t.at[2]) - a;
    constexpr float kMargin = 1.0f;  // past the edges, for the filter
    Texels x;
    if (!TexelsOf(t, kMargin, x)) return;
    // how far over an edge a texel may be, in the triangle's own measure
    auto slack = [&](int from, int to) {
        return kMargin * std::hypot(x.u[to] - x.u[from], x.v[to] - x.v[from]) / std::abs(x.det);
    };
    float slack_s = slack(0, 2), slack_t = slack(0, 1), slack_r = slack(1, 2);
    const Uses& uses = g_uses[{t.mesh, t.group}];
    Stain* stain = nullptr;
    for (int py = x.y0; py <= x.y1; py++) {
        for (int px = x.x0; px <= x.x1; px++) {
            float s, w;
            Place(x, px, py, s, w);
            if (s < -slack_s || w < -slack_t || 1.0f - s - w < -slack_r) continue;
            V at = a + ab * s + ac * w;
            V off = at - patch.at;
            if (Dot(off, off) > 2.5f * patch.reach * patch.reach) continue;
            uint32_t i = TexelAt(px, py);
            if (i < uses.size() && uses[i] > kMostUses) continue;
            if (!stain) stain = StainOf(object, t.mesh, t.group);
            if (!stain) return;
            stain->changed = true;
            PaintTexel(stain->picture, i, patch, at);
        }
    }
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
    CountUses(ctx, character, at);
    float middle[3] = {at.x, at.y, at.z};
    game::TrianglesNear(ctx, character, middle, reach,
                        [&](const game::SkinTriangle& t) { PaintTriangle(t, character, patch); });
}

// a level's start frees the last one's characters and counts its frames from 1
void ForgetLastLevel() {
    static uint32_t last_frame = 0;
    uint32_t frame = R32(game::kFrameCount);
    if (frame < last_frame) {
        for (const Stain& s : g_stains) g_free.push_back(s.texture);
        g_stains.clear();
        g_uses.clear();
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
    uint32_t args[4];
    for (uint32_t i = 0; i < 4; i++) args[i] = R32(ctx.esp + 4 + i * 4);
    __imp__sub_000E0960(ctx, base);
    if (g_stains.empty() || from != kFromCharacterDraw) return;
    uint32_t record = R32(kMeshRecords + R32(mesh + 4) * 4);
    static std::vector<uint32_t> groups;
    groups.assign(record ? R32(record + kMeshGroups) : 0, 0);
    bool any = false;
    for (Stain& s : g_stains) {
        if (s.object != object || s.mesh != mesh || s.group >= groups.size()) continue;
        if (s.changed) game::FillBloodTexture(s.texture, s.picture);
        s.changed = false;
        groups[s.group] = s.texture;
        any = true;
    }
    if (!any) return;
    uint32_t eax = ctx.eax;
    game::DrawStains(ctx, groups, [&] {
        kernel::CallGuest(ctx, 0xDDE50, {mesh, 0x2ADE8C, 0});  // as 0xE0960 does, less the shadow
    });
    ctx.eax = eax;
}

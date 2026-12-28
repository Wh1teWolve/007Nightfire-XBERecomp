#include "game/pc_props.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <vector>

#include "common/explosion_fx.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "game/bones.h"
#include "game/fpsfixes/step.h"
#include "game/lan_breaks.h"
#include "game/level_start.h"
#include "kernel/memory.h"

namespace {

using bones::M;
using bones::V;
using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kMeshes = 0x2A0E68, kMeshCorners = 0x08, kMeshName = 0x2C, kMeshVertices = 0x60, kVertexSize = 28;
constexpr uint32_t kThingModel = 0xB4, kThingMiddle = 0x60, kFirstThing = 0x1DF34C, kNextThing = 0x14;
constexpr uint32_t kModelMesh = 4, kModelNext = 0x34;  // the model it becomes, as the map's table of them has it
constexpr uint32_t kSetModel = 0x2DA10, kHealth = 4;
constexpr uint8_t kBreakable = 0x20;
constexpr char kName[] = "brk";
constexpr size_t kNameLength = sizeof kName - 1;

enum class Way : uint32_t { Shatters, Wrecked, Moves };
constexpr uint32_t kStops = bones::kFloorPasses;  // the PC maps' walls are partly things of their own, which kLevelOnly passes
constexpr uint8_t kPaper = 2, kMetal = 6, kGlass = 16;

struct Moves {
    float rate = 0;                          // frames a second
    std::vector<std::vector<M>> frames;      // of each group
};
struct Shape {
    std::vector<V> rest;  // the corners of its mesh, beside its place
    std::vector<uint32_t> group;
    uint32_t groups = 0;
};
struct Prop {
    Way way = Way::Shatters;
    uint8_t material = 0;
    V place;
    Shape whole, broken;
    std::vector<Moves> moves;
};
std::vector<Prop> g_props;  // of the map

// a part that came off: how it is turned about its own middle, and where that is
struct Piece {
    V middle, at, speed, spin, thin;  // thin: its thinnest way, which comes to point up
    float half = 0, floor = 0, wall = 1e9f;
    M turn = bones::kSame;
    bool lies = false;
};
struct State {
    uint32_t frame = 0;  // the game's when it was last moved on
    bool broken = false;
    bool done = false;  // as it stays
    int sequence = -1;
    float time = 0;
    std::vector<Piece> pieces;  // of groups 1 on
};
std::vector<State> g_states;
uint32_t g_level = 0;
save::Keep g_keep{g_states, g_level};

float Random() {  // -1 to 1
    static uint32_t seed = 0x1B873593;
    seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
    return float(seed & 0xFFFF) / 32767.5f - 1;
}

void Fresh() {
    if (g_level == game::LevelStarts() && g_states.size() == g_props.size()) return;
    g_level = game::LevelStarts();
    g_states.assign(g_props.size(), {});
}

uint32_t MeshOf(uint32_t model) { return model ? R32(kMeshes + R32(model + kModelMesh) * 4) : 0; }

// the prop's number, -1 for another mesh; broken: it is the one shown once it is broken
int NumberOf(uint32_t mesh, bool& broken) {
    if (g_props.empty() || !mesh) return -1;
    const char* name = &G<char>(mesh + kMeshName);
    if (std::memcmp(name, kName, kNameLength)) return -1;
    int number = -1;
    const auto [end, error] = std::from_chars(name + kNameLength, name + 16, number);
    if (error != std::errc{} || size_t(number) >= g_props.size()) return -1;
    broken = *end == 'x';
    return number;
}

float& Health(uint32_t thing) { return G<float>(R32(thing + bones::kObjectData) + kHealth); }

// what the game throws off a hit on so much of a material, with its sound
void Bits(X86Context& ctx, uint32_t room, V at, V facing, uint8_t material) {
    constexpr uint32_t kHitEffects = 0x70430, kSize = 0x80, kNormal = 0x10, kAt = 0x38, kOf = 0x44, kRoom = 0x48, kDebrisAndSound = 0x20;
    static const uint32_t contact = mem::AllocSystem(kSize);
    for (uint32_t i = 0; i < kSize; i += 4) W32(contact + i, 0);
    G<V>(contact + kNormal) = facing;
    G<V>(contact + kAt) = at;
    G<uint8_t>(contact + kOf) = material;
    W32(contact + kRoom, room);
    kernel::CallGuest(ctx, kHitEffects, {contact, 0, kDebrisAndSound, 0x3F800000});
}

void Sound(X86Context& ctx, uint32_t thing, const Prop& p) {
    // as 0x1FEE0 plays them: a window, and what else of the console's maps breaks
    constexpr uint32_t kPlayAt = 0xCB8C0, kWindow = 0x2E, kCrate = 0x5F2, kLevel = 0x42C80000, kOwn = 0xBF800000;
    if (p.material == kPaper) return;
    const bool window = p.way == Way::Shatters || p.material == kMetal;
    kernel::CallGuest(ctx, kPlayAt, {window ? kWindow : kCrate, thing + kThingMiddle, kLevel, kOwn, kOwn, 0, 0, 0});
}

void ComeOff(X86Context& ctx, const Prop& p, State& s, uint32_t room, V blow) {
    const Shape& shape = p.broken;
    V all{};
    for (const V& c : shape.rest) all = all + c;
    if (!shape.rest.empty()) all = all * (1.0f / float(shape.rest.size()));
    for (uint32_t g = 1; g < shape.groups; g++) {
        V lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
        for (size_t i = 0; i < shape.rest.size(); i++) {
            if (shape.group[i] != g) continue;
            const V c = shape.rest[i];
            lo = {std::min(lo.x, c.x), std::min(lo.y, c.y), std::min(lo.z, c.z)};
            hi = {std::max(hi.x, c.x), std::max(hi.y, c.y), std::max(hi.z, c.z)};
        }
        Piece& piece = s.pieces.emplace_back();
        if (lo.x > hi.x) continue;
        const V size = hi - lo;
        piece.middle = piece.at = (lo + hi) * 0.5f;
        piece.thin = size.y <= size.x && size.y <= size.z ? V{0, 1, 0} : size.x <= size.z ? V{1, 0, 0} : V{0, 0, 1};
        piece.half = std::min({size.x, size.y, size.z}) * 0.5f;
        V away = piece.middle - all;
        away.y = 0;
        piece.speed = blow * (0.9f + 0.5f * Random()) + bones::Unit(away) * (0.7f + 0.4f * Random()) + V{0.3f * Random(), 1.1f + 0.8f * Random(), 0.3f * Random()};
        piece.spin = V{Random(), Random(), Random()} * 7;
        const V from = p.place + piece.middle;
        const bones::Hit floor = bones::RayFrom(ctx, room, from, from - bones::kUp * 30, kStops);
        piece.floor = floor.met ? floor.at.y - p.place.y : -30;
        const V level = V{piece.speed.x, 0, piece.speed.z};
        if (const bones::Hit wall = bones::RayFrom(ctx, room, from, from + level * 1.5f, kStops); wall.met)
            piece.wall = std::max(bones::Length(wall.at - from) - 0.05f, 0.0f);
    }
}

void Break(X86Context& ctx, uint32_t thing, int number, V blow) {
    const Prop& p = g_props[size_t(number)];
    State& s = g_states[size_t(number)];
    const uint32_t room = R32(thing + bones::kRoom);
    s.frame = R32(game::kFrameCount);
    s.time = 0;
    s.done = false;
    if (p.way == Way::Moves) {
        Health(thing) = 0;
        s.sequence = s.sequence < 0 ? 0 : int(p.moves.size()) - 1;
        s.broken = true;
        return;
    }
    if (s.broken) return;
    s.broken = true;
    constexpr float kNever = 1e9f;
    Health(thing) = kNever;
    if (const uint32_t next = R32(R32(thing + kThingModel) + kModelNext)) kernel::CallGuest(ctx, kSetModel, {thing, next});
    ComeOff(ctx, p, s, room, blow);
    const V middle = G<V>(thing + kThingMiddle), facing = bones::Length(blow) > 0.1f ? bones::Unit(blow) * -1.0f : bones::kUp;
    Bits(ctx, room, middle, facing, p.way == Way::Shatters ? kGlass : p.material);
    Sound(ctx, thing, p);
    if (p.way == Way::Wrecked && p.material == kMetal) fx::Sparks({middle.x, middle.y, middle.z}, {facing.x, facing.y, facing.z});
}

void MoveOn(Piece& p, float seconds) {
    constexpr float kGravity = 9.8f, kSlow = 0.35f;
    if (p.lies) return;
    p.speed.y -= kGravity * seconds;
    V step = p.speed * seconds;
    const float level = std::hypot(step.x, step.z);
    if ((p.wall -= level) < 0) {
        p.speed = {-p.speed.x * 0.3f, p.speed.y, -p.speed.z * 0.3f};
        step.x = step.z = 0;
        p.wall = 1e9f;
    }
    p.at = p.at + step;
    if (const float turned = bones::Length(p.spin) * seconds; turned > 1e-5f) {
        const V axis = bones::Unit(p.spin), side = bones::Unit(std::abs(axis.y) < 0.9f ? bones::Cross(axis, bones::kUp) : bones::Cross(axis, V{1, 0, 0}));
        const V ahead = bones::Cross(axis, side);
        p.turn = bones::Then(p.turn, bones::TurnAbout(side, side * std::cos(turned) + ahead * std::sin(turned), {}));
    }
    const float floor = p.floor + p.half + 0.004f;
    if (p.at.y > floor) return;
    p.at.y = floor;
    // down: it slides to a stop and tips over onto its flat side
    if (p.speed.y < -1.2f) p.speed.y *= -0.25f;
    else p.speed.y = 0;
    p.speed.x *= kSlow, p.speed.z *= kSlow;
    p.spin = p.spin * 0.3f;
    V up = bones::Turned(p.thin, p.turn), to = up.y < 0 ? V{0, -1, 0} : bones::kUp;
    const bool flat = std::abs(up.y) > 0.999f;
    if (!flat) p.turn = bones::Then(p.turn, bones::Between(bones::kSame, bones::TurnAbout(up, to, {}), 0.35f));
    p.lies = flat && bones::Length(p.speed) < 0.02f;
}

constexpr float kStays = 12, kGoes = 0.7f;  // seconds the pieces lie there; then they get small

bool Ended(const Prop& p, const State& s) {
    if (p.way != Way::Moves) return s.time > kStays + kGoes;
    const Moves& m = p.moves[size_t(s.sequence)];
    return s.time * m.rate >= float(m.frames.size() - 1);
}

M PoseOf(const Prop& p, const State& s, uint32_t group) {
    if (p.way == Way::Moves) {
        const Moves& m = p.moves[size_t(s.sequence)];
        const float at = std::min(s.time * m.rate, float(m.frames.size() - 1));
        const size_t first = size_t(at), next = std::min(first + 1, m.frames.size() - 1);
        const M &a = m.frames[first][group], &b = m.frames[next][group];
        const float part = at - float(first);
        return {{Mix(a.r[0], b.r[0], part), Mix(a.r[1], b.r[1], part), Mix(a.r[2], b.r[2], part)}, Mix(a.t, b.t, part)};
    }
    if (!group || group > s.pieces.size()) return bones::kSame;
    const Piece& piece = s.pieces[group - 1];
    const float size = std::clamp(1 - (s.time - kStays) / kGoes, 0.0f, 1.0f);
    M out = piece.turn;
    for (V& r : out.r) r = r * size;
    out.t = piece.at - bones::Turned(piece.middle, out);
    return out;
}

struct Reader {
    std::span<const uint8_t> from;
    bool ok = true;
    void Get(void* to, size_t size) {
        if (!ok || size > from.size()) {
            ok = false;
            return;
        }
        std::memcpy(to, from.data(), size);
        from = from.subspan(size);
    }
    bool Holds(size_t count, size_t each) { return ok = ok && count <= from.size() / each; }
};

bool Read(Reader& r) {
    struct {
        char magic[4];
        uint32_t version, count;
    } head{};
    r.Get(&head, sizeof head);
    if (!r.ok || std::memcmp(head.magic, "NFPB", 4) || head.version != 1 || head.count > 0x1000) return false;
    for (uint32_t i = 0; i < head.count; i++) {
        struct {
            char name[32];
            Way way;
            float health;
            uint32_t material;
            V place;
            uint32_t corners, groups, sequences;
        } h{};
        static_assert(sizeof h == 68);
        r.Get(&h, sizeof h);
        size_t number = 0;
        const auto [end, error] = std::from_chars(h.name + kNameLength, h.name + 16, number);
        if (!r.ok || error != std::errc{} || number > 0x1000 || h.way > Way::Moves || !h.groups || h.groups > 256 || h.sequences > 8) return false;
        if (g_props.size() <= number) g_props.resize(number + 1);
        Prop& p = g_props[number];
        p.way = h.way, p.material = uint8_t(h.material), p.place = h.place;
        Shape& s = *end == 'x' ? p.broken : p.whole;
        if (!r.Holds(h.corners, 16)) return false;
        s.groups = h.groups;
        s.rest.resize(h.corners), s.group.resize(h.corners);
        r.Get(s.rest.data(), h.corners * sizeof(V));
        r.Get(s.group.data(), h.corners * 4);
        if (std::ranges::any_of(s.group, [&](uint32_t g) { return g >= h.groups; })) return false;
        for (uint32_t q = 0; q < h.sequences; q++) {
            Moves& m = p.moves.emplace_back();
            uint32_t frames = 0;
            r.Get(&m.rate, 4);
            r.Get(&frames, 4);
            if (!frames || !r.Holds(frames, h.groups * sizeof(M))) return false;
            static_assert(sizeof(M) == 48);
            for (uint32_t f = 0; f < frames; f++) r.Get(m.frames.emplace_back(h.groups).data(), h.groups * sizeof(M));
        }
    }
    return r.ok && std::ranges::all_of(g_props, [](const Prop& p) { return p.way != Way::Moves || !p.moves.empty(); });
}

}  // namespace

void game::LoadPcProps(std::span<const uint8_t> told) {
    g_props.clear();
    g_states.clear();
    if (told.empty()) return;
    Reader r{told};
    if (Read(r)) return;
    LOGR("pc maps: how its props break cannot be read, so they break as windows do");
    g_props.clear();
}

bool game::IsPcProp(uint32_t thing) {
    bool broken = false;
    return thing && G<uint8_t>(thing + bones::kObjectType) == kBreakable && NumberOf(MeshOf(R32(thing + kThingModel)), broken) >= 0;
}

bool game::PcPropBreaks(X86Context& ctx, uint32_t thing, uint32_t hit) {
    constexpr uint32_t kBlow = 0x2C;
    bool broken = false;
    const int number = thing ? NumberOf(MeshOf(R32(thing + kThingModel)), broken) : -1;
    if (number < 0) return false;
    Fresh();
    V blow = hit ? G<V>(hit + kBlow) : V{};
    blow = Finite(blow) && Length(blow) < 1000 ? bones::Unit(blow) : V{};
    const bool first = !g_states[size_t(number)].broken;
    const X86Context before = ctx;
    Break(ctx, thing, number, blow);
    if (first) PropBreaks(uint32_t(number));
    ctx = before;
    return true;
}

void game::PcPropBrokenElsewhere(X86Context& ctx, uint32_t number) {
    Fresh();
    if (number >= g_props.size() || g_states[number].broken) return;
    for (uint32_t t = R32(kFirstThing); t; t = R32(t + kNextThing)) {
        bool broken = false;
        if (G<uint8_t>(t + bones::kObjectType) != kBreakable || NumberOf(MeshOf(R32(t + kThingModel)), broken) != int(number)) continue;
        const X86Context before = ctx;
        Break(ctx, t, int(number), {});
        ctx = before;
        return;
    }
}

void game::PosePcProp(X86Context&, uint32_t item) {
    if (g_props.empty() || !item) return;
    const uint32_t mesh = MeshOf(item);
    bool broken = false;
    const int number = NumberOf(mesh, broken);
    if (number < 0) return;
    Fresh();
    const Prop& p = g_props[size_t(number)];
    State& s = g_states[size_t(number)];
    const Shape& shape = broken ? p.broken : p.whole;
    if (!s.broken || s.done || broken != (p.way != Way::Moves) || R32(mesh + kMeshCorners) != shape.rest.size()) return;
    const uint32_t now = R32(kFrameCount), frames = std::min(now - s.frame, 1200u);
    if (!frames) return;
    s.frame = now;
    const float frame = G<float>(kFrameTime);
    s.time += float(frames) * frame;
    constexpr float kStep = 1.0f / 60;
    const float passed = std::min(float(frames) * frame, 5.0f);
    const int steps = std::max(1, int(std::ceil(passed / kStep - 0.01f)));
    for (Piece& piece : s.pieces)
        for (int i = 0; i < steps && !piece.lies; i++) MoveOn(piece, passed / float(steps));
    std::vector<M> poses(shape.groups);
    for (uint32_t g = 0; g < shape.groups; g++) poses[g] = PoseOf(p, s, g);
    for (size_t i = 0; i < shape.rest.size(); i++) {
        const M& m = poses[shape.group[i]];
        G<V>(mesh + kMeshVertices + uint32_t(i) * kVertexSize) = Turned(shape.rest[i], m) + m.t;
    }
    s.done = Ended(p, s);
}

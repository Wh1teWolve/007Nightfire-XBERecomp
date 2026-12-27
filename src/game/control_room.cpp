// The level's meshes are told by their names and sizes, since maps of our own have this level's number too. Each screen is
// a page that stands still, a texture of its file's, and over it another whose light is added: what moves, drawn by a
// thread one page at a time while it is in view (control_room_art.cpp).
#include "game/control_room.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <future>
#include <iterator>
#include <utility>
#include <vector>

#include "common/options.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "game/control_room_art.h"
#include "game/drawn_texture.h"
#include "game/gadget_body.h"
#include "game/mission_time.h"
#include "kernel/memory.h"

namespace {

using bones::V;
using game::FoundTexture;
using game::control_room_art::Page;
using kernel::G;
using kernel::R32;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kLevel = 0x1F658C, kPhoenixBase = 0x07000026;
constexpr uint32_t kVertexCount = 0x08, kGroupCount = 0x10, kGroups = 0x54, kVertices = 0x60, kVertexSize = 28;

// ---- the files' parts

enum Body : size_t {
    kSideA, kSideB, kCentreLeft, kCentreRight, kSideD, kSideE, kUpper, kRoom, kChair, kChair1, kChair2,
    kLamp,  // only its picture is used
    kBodies
};
constexpr game::GadgetBody::Part kBodyParts[] = {
    {.mesh = "screena"}, {.mesh = "screenb", .like = 0}, {.mesh = "screenc", .like = 0}, {.mesh = "screenc", .like = 0},
    {.mesh = "screend", .like = 0}, {.mesh = "screene", .like = 0}, {.mesh = "screenf", .like = 0}, {.mesh = "stealthship", .like = 0},
    {.mesh = "chair", .like = 0}, {.mesh = "chair1", .like = 0}, {.mesh = "chair2", .like = 0}, {.mesh = nullptr}};
static_assert(std::size(kBodyParts) == kBodies);

// a page and what moves on it, one after the other
constexpr game::GadgetBody::Part kScreenParts[game::control_room_art::kPages * 2] = {};
constexpr size_t Still(size_t page) { return page * 2; }
constexpr size_t Moving(size_t page) { return page * 2 + 1; }

constexpr char kStripes[] = "METALTHICK_stripes";  // the level's own, as along the pit
constexpr game::GadgetBody::Part kStripeParts[] = {{.mesh = "stealthship", .screen = true}};

constexpr uint32_t kBodyMagic = 0x314D5243, kScreenMagic = 0x31535243, kStripeMagic = 0x3154534A;  // "CRM1", "CRS1", "JST1"
game::GadgetBody g_bodies("control room", L"control_room.pcg", kBodyMagic, nullptr, kBodyParts);
game::GadgetBody g_screens("control room's screens", L"control_room_screens.pcg", kScreenMagic, nullptr, kScreenParts);
game::GadgetBody g_stripes("jetty stripes", L"jetty_stripes.pcg", kStripeMagic, kStripes, kStripeParts);

// ---- the level's meshes, by name and size

struct Own {
    const char* name;
    uint32_t vertices, groups;
    size_t body, bodies;  // the first of ours, how many
    size_t page, pages;
};
using game::control_room_art::kPages;
constexpr Own kOwn[] = {
    {"stealthship", 7857, 35, kRoom, 1, 0, 0},
    {"screena", 110, 3, kSideA, 1, game::control_room_art::kSonar, 1},
    {"screenb", 110, 3, kSideB, 1, game::control_room_art::kTarget, 1},
    {"screenc", 310, 6, kCentreLeft, 2, game::control_room_art::kRadar, 1},
    {"screend", 109, 3, kSideD, 1, game::control_room_art::kBay, 1},
    {"screene", 109, 3, kSideE, 1, game::control_room_art::kCode, 1},
    {"screenf", 96, 4, kUpper, 1, game::control_room_art::kPower, 3},
    {"chair", 206, 4, kChair, 1, 0, 0},
    {"chair1", 205, 4, kChair1, 1, 0, 0},
    {"chair2", 205, 4, kChair2, 1, 0, 0},
};
const Own& kShip = kOwn[0];

const Own* OwnOf(uint32_t record) {
    if (!record) return nullptr;
    const uint32_t vertices = R32(record + kVertexCount), groups = R32(record + kGroupCount);
    for (const Own& o : kOwn)
        if (o.vertices == vertices && o.groups == groups && game::MeshNamed(record, o.name)) return &o;
    return nullptr;
}

// whether jetties.cpp has moved the jetties' ends: a corner of one, in the room's mesh
bool JettiesLonger(uint32_t ship) {
    constexpr uint32_t kCorner = 677;
    constexpr float kMoved = 7.266f, kNear = 0.01f;
    return std::abs(G<float>(ship + kVertices + kCorner * kVertexSize) - kMoved) < kNear;
}

bool On() { return game::Opt().modern_terminals && g_bodies.Here() && g_screens.Here(); }

// ---- the map's lamps: the groups of the room's mesh with their picture wear ours while it is drawn

constexpr char kLampPicture[] = "LIGHTbluestrip";
constexpr uint32_t kGroupSize = 12, kGroupTriangles = 4;
constexpr uint32_t kBars = 17;  // a thin solid bar over the middle of each of the back wall's lamps: not drawn over ours

struct Worn {
    uint32_t group;
    uint16_t own;
};
std::vector<Worn> g_worn;  // only from ControlRoom to ControlRoomDrawn
struct Strip {
    uint32_t first, triangles;  // none: 0 triangles
} g_bars;                       // as long

void WearLamps(X86Context& ctx, uint32_t ship) {
    const uint16_t lamp = g_bodies.PictureSlot(ctx, kLamp);
    if (!lamp) return;
    const uint32_t groups = R32(ship + kGroups);
    uint32_t next = 0;
    for (uint32_t i = 0; groups && i < kShip.groups; i++) {
        const uint32_t group = groups + i * kGroupSize, triangles = R32(group + kGroupTriangles), first = next;
        next += triangles + 2;
        const uint16_t slot = G<uint16_t>(group);
        if (slot >= game::kTextureRecordCount || !game::TextureNamed(R32(game::kTextureRecords + slot * 4), kLampPicture)) continue;
        if (i == kBars) g_bars = {first, triangles};
        g_worn.push_back({group, slot});
        G<uint16_t>(group) = lamp;
    }
}

// ---- what moves on the screens

FoundTexture g_moving[kPages];  // the level's textures that show it
bool g_shown[kPages];           // there is a picture in them
save::Keep g_keep{g_moving, g_shown};
game::OwnPixels g_pixels[kPages];  // for good
bool g_painted[kPages];            // they have had a picture

// how often each has a new picture, milliseconds: the beams go round smoothly, the rest is slow
constexpr int kEach[kPages] = {90, 150, 80, 400, 80, 250, 200, 250};

FoundTexture PictureOf(size_t part) {
    const uint16_t slot = g_screens.PictureSlot(part);
    const uint32_t record = slot ? R32(game::kTextureRecords + slot * 4) : 0;
    return {.record = record, .count = record ? 1u : 0u};
}

// ---- our triangles, for where shots meet them

struct Patch {
    static constexpr size_t kMost = 24;  // triangles
    bones::Box box;
    size_t from, to;
};
struct Shape {
    std::vector<std::array<V, 3>> triangles;
    std::vector<Patch> patches;
};

void Put(Shape& shape, const pcmodel::Model& m) {
    const uint32_t count = pcmodel::Word(m, 8), indices = pcmodel::Word(m, 12);
    const uint8_t* vertices = m.mesh.data() + pcmodel::kHeader;
    const uint8_t* strip = vertices + size_t(count) * pcmodel::kVertexSize + 1;
    const auto corner = [&](uint32_t i) {
        uint16_t n;
        std::memcpy(&n, strip + size_t(i) * 2, sizeof n);
        V p{};
        if (n < count) std::memcpy(&p, vertices + size_t(n) * pcmodel::kVertexSize, sizeof p);
        return p;
    };
    const size_t first = shape.triangles.size();
    for (uint32_t i = 0; i + 2 < indices; i++) {
        const std::array<V, 3> t{corner(i), corner(i + 1), corner(i + 2)};
        if (bones::Length(bones::Cross(t[1] - t[0], t[2] - t[0])) > 1e-9f) shape.triangles.push_back(t);
    }
    for (size_t at = first; at < shape.triangles.size(); at += Patch::kMost) {
        Patch p{{}, at, std::min(at + Patch::kMost, shape.triangles.size())};
        p.box = {shape.triangles[at][0], shape.triangles[at][0]};
        for (size_t i = p.from; i < p.to; i++) {
            for (const V& c : shape.triangles[i]) {
                p.box.low = {std::min(p.box.low.x, c.x), std::min(p.box.low.y, c.y), std::min(p.box.low.z, c.z)};
                p.box.high = {std::max(p.box.high.x, c.x), std::max(p.box.high.y, c.y), std::max(p.box.high.z, c.z)};
            }
        }
        shape.patches.push_back(p);
    }
}

const Shape& ShapeOf(const Own& own) {
    static Shape shapes[std::size(kOwn)];
    Shape& shape = shapes[&own - kOwn];
    if (shape.triangles.empty()) {
        for (size_t i = 0; i < own.bodies; i++) Put(shape, g_bodies.Shape(own.body + i));
        for (size_t i = 0; i < own.pages; i++) Put(shape, g_screens.Shape(Still(own.page + i)));
    }
    return shape;
}
const Shape& StripeShape() {
    static Shape shape;
    if (shape.triangles.empty()) Put(shape, g_stripes.Shape(0));
    return shape;
}

// the nearest of a shape's surfaces from a place on, within a length; which way it faces
bool Meets(const Shape& shape, V from, V way, float& length, V& normal) {
    const V to = from + way * length;
    const V low{std::min(from.x, to.x), std::min(from.y, to.y), std::min(from.z, to.z)}, high{std::max(from.x, to.x), std::max(from.y, to.y), std::max(from.z, to.z)};
    bool met = false;
    for (const Patch& p : shape.patches) {
        if (p.box.low.x > high.x || p.box.low.y > high.y || p.box.low.z > high.z || p.box.high.x < low.x || p.box.high.y < low.y || p.box.high.z < low.z) continue;
        for (size_t i = p.from; i < p.to; i++) {
            const auto& t = shape.triangles[i];
            const V a = t[1] - t[0], b = t[2] - t[0], s = from - t[0], h = bones::Cross(way, b), q = bones::Cross(s, a);
            const float d = bones::Dot(a, h);
            if (std::abs(d) < 1e-9f) continue;
            const float u = bones::Dot(s, h) / d, v = bones::Dot(way, q) / d, far = bones::Dot(b, q) / d;
            if (u < 0 || v < 0 || u + v > 1 || far < 0 || far >= length) continue;
            length = far, met = true;
            normal = bones::Unit(bones::Cross(a, b));
            if (bones::Dot(normal, way) > 0) normal = normal * -1.0f;
        }
    }
    return met;
}

}  // namespace

std::span<const uint32_t> game::ControlRoom(X86Context& ctx, uint32_t mesh) {
    if (R32(kLevel) != kPhoenixBase) return {};
    const uint32_t record = MeshRecord(mesh);
    const Own* own = OwnOf(record);
    if (!own) return {};
    static uint32_t draws[8];
    size_t count = 0;
    const bool ship = own == &kShip;
    if (ship) draws[count++] = record;
    if (On()) {
        size_t made = 0;
        for (size_t i = 0; i < own->bodies; i++)
            if (const uint32_t ours = g_bodies.Made(ctx, own->body + i, record)) draws[count++] = ours, made++;
        for (size_t i = 0; i < own->pages; i++)
            if (const uint32_t ours = g_screens.Made(ctx, Still(own->page + i), record)) draws[count++] = ours, made++;
        if (made != own->bodies + own->pages) {
            if (!ship) return {};  // not all could be: the level's own
            count = 1;
        }
        for (size_t i = 0; i < own->pages; i++) {
            const uint32_t ours = g_screens.Made(ctx, Moving(own->page + i), record);
            if (ours && g_shown[own->page + i]) draws[count++] = ours;
        }
        if (ship) {
            const X86Context before = ctx;
            WearLamps(ctx, record);
            ctx = before;
        }
    }
    if (ship && JettiesLonger(record) && g_stripes.Here())
        if (const uint32_t ours = g_stripes.Made(ctx, 0, record)) draws[count++] = ours;
    if (ship && count == 1 && g_worn.empty()) return {};
    return {draws, count};
}

void game::ControlRoomDrawn() {
    for (const Worn& w : g_worn) G<uint16_t>(w.group) = w.own;
    g_worn.clear();
    g_bars = {};
}

bool game::ControlRoomLeavesOut(uint32_t first, uint32_t triangles) {
    return g_bars.triangles && first == g_bars.first && triangles == g_bars.triangles;
}

bool game::OnControlRoom(uint32_t thing, V from, V way, float length, V& at, V& normal) {
    constexpr uint32_t kItem = 0xB4, kItemMesh = 4;
    constexpr float kBefore = 0.6f, kPast = 0.15f;  // of where it was stopped
    if (R32(kLevel) != kPhoenixBase) return false;
    const Own* own = nullptr;
    if (thing) {
        const uint32_t item = R32(thing + kItem);
        own = item ? OwnOf(MeshRecord(R32(item + kItemMesh))) : nullptr;
    } else if (g_bodies.MadeAlready(kRoom) || g_stripes.MadeAlready(0)) {
        own = &kShip;  // the level is the game's own, and its room has been drawn
    }
    if (!own) return false;
    const float start = std::max(length - kBefore, 0.0f);
    const V first = from + way * start;
    float far = length - start + kPast;
    bool met = false;
    if (On() && g_bodies.MadeAlready(own->body)) met = Meets(ShapeOf(*own), first, way, far, normal);
    if (own == &kShip && g_stripes.MadeAlready(0)) met |= Meets(StripeShape(), first, way, far, normal);
    if (met) at = first + way * far;
    return met;
}

void game::UpdateControlRoom() {
    using control_room_art::kSide;
    if (R32(kLevel) != kPhoenixBase || !Opt().modern_terminals) return;
    static const Clock::time_point start = Clock::now();
    static Clock::time_point due[kPages], next;
    static size_t drawn = 0;
    static auto& picture = *new std::future<std::vector<uint32_t>>;  // outlives the program's own variables
    const Clock::time_point now = Clock::now();
    if (picture.valid() && picture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const std::vector<uint32_t> texels = picture.get();
        if (MakePixels(g_pixels[drawn], kSide, kSide)) PutPixels(g_pixels[drawn], g_shown[drawn] ? g_moving[drawn] : FoundTexture{}, texels), g_painted[drawn] = true;
    }
    size_t late = kPages;
    float most = 0;
    for (size_t i = 0; i < kPages; i++) {
        if (!g_screens.MadeAlready(Moving(i))) continue;
        if (g_painted[i] && !g_shown[i]) {
            g_moving[i] = PictureOf(Moving(i));
            if (g_moving[i].count) PointTexture(g_moving[i], g_pixels[i], true), g_shown[i] = true;
        }
        const float over = std::chrono::duration<float, std::milli>(now - due[i]).count() / float(kEach[i]);
        if (over < 0 || !TextureSeen(PictureOf(Still(i)))) continue;
        if (late == kPages || over > most) late = i, most = over;
    }
    constexpr std::chrono::milliseconds kApart{20};  // no more than this many pictures, whatever is in view
    if (late == kPages || picture.valid() || now < next) return;
    next = now + kApart, due[late] = now + std::chrono::milliseconds(kEach[late]), drawn = late;
    const TimeOfDay shown = ShownTime();
    const control_room_art::Moment moment{std::chrono::duration<double>(now - start).count(), shown.hour, shown.minute};
    picture = std::async(std::launch::async, [page = Page(late), moment] { return Texels(control_room_art::Moving(page, moment)); });
}

void game::FreeControlRoom(X86Context& ctx) {
    // the textures' own words again, for the game to let go of
    for (size_t i = 0; i < kPages; i++) {
        const FoundTexture now = PictureOf(Moving(i));
        if (g_shown[i] && now.count && now.record == g_moving[i].record && TextureOf(now, 0)) PointTexture(g_moving[i], g_pixels[i], false);
        g_moving[i] = {}, g_shown[i] = false;
    }
    g_worn.clear();
    g_bars = {};
    g_bodies.Free(ctx);
    g_screens.Free(ctx);
    g_stripes.Free(ctx);
}

void game::ForgetControlRoomBuffers() {
    for (size_t i = 0; i < kPages; i++) g_moving[i] = {}, g_shown[i] = false;
    g_bodies.ForgetBuffers();
    g_screens.ForgetBuffers();
    g_stripes.ForgetBuffers();
}

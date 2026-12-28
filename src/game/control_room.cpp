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
#include <ranges>
#include <utility>
#include <vector>

#include "common/options.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "game/broken_draws.h"
#include "game/chart_table.h"
#include "game/control_room_art.h"
#include "game/countdown_screens.h"
#include "game/drawn_texture.h"
#include "game/gadget_body.h"
#include "game/mission_time.h"
#include "game/screen_breaks.h"
#include "game/shot_shape.h"
#include "kernel/memory.h"

namespace {

using bones::V;
using game::FoundTexture;
using game::control_room_art::Page;
using kernel::G;
using kernel::R32;
using kernel::W32;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kLevel = 0x1F658C, kPhoenixBase = 0x07000026, kCountdown = 0x07000016;  // the latter's third part
constexpr uint32_t kItemMesh = 4;
constexpr uint32_t kVertexCount = 0x08, kGroupCount = 0x10, kGroups = 0x54, kVertices = 0x60, kVertexSize = 28;

struct Run {
    uint16_t from, to;  // corners of a mesh of the level
};
#include "game/countdown_room.inc"

// ---- the files' parts

enum Body : size_t {
    kSideA, kSideB, kCentreLeft, kCentreRight, kSideD, kSideE, kUpper, kRoom, kLamps, kChair, kChair1, kChair2,
    kCountdownRoom,
    kFirstShuttle = kCountdownRoom + kPlaceBodies[0],
    kSecondShuttle = kFirstShuttle + kPlaceBodies[1],
    kBodies = kSecondShuttle + kPlaceBodies[2]
};
constexpr auto kBodyParts = [] {
    constexpr const char* kOf[] = {"screena", "screenb", "screenc", "screenc", "screend", "screene",
                                   "screenf", "stealthship", "stealthship", "chair", "chair1", "chair2"};
    static_assert(std::size(kOf) == kCountdownRoom);
    std::array<game::GadgetBody::Part, kBodies> parts{};
    for (size_t i = 0; i < kBodies; i++) {
        if (i < kCountdownRoom) parts[i].mesh = kOf[i];
        if (i) parts[i].like = 0;
    }
    return parts;
}();

// The large screens: Phoenix Base's have a page each, and Countdown's wear those
using game::control_room_art::kPages;
constexpr size_t kPageOf[] = {0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 7, 1, 4, 1, 4};
constexpr size_t kGlasses = std::size(kPageOf);
// a glass's page and what moves on it, one after the other; the first of them are the pages' own
constexpr size_t Still(size_t glass) { return glass * 2; }
constexpr size_t Moving(size_t glass) { return glass * 2 + 1; }
constexpr auto kScreenParts = [] {
    std::array<game::GadgetBody::Part, kGlasses * 2> parts{};
    for (size_t i = kPages; i < kGlasses; i++) parts[Still(i)].like = int(Still(kPageOf[i])), parts[Moving(i)].like = int(Moving(kPageOf[i]));
    return parts;
}();

constexpr char kStripes[] = "METALTHICK_stripes";  // the level's own, as along the pit
constexpr game::GadgetBody::Part kStripeParts[] = {{.mesh = "stealthship", .screen = true}};

constexpr uint32_t kBodyMagic = 0x334D5243, kScreenMagic = 0x32535243, kStripeMagic = 0x3154534A;  // "CRM3", "CRS2", "JST1"
game::GadgetBody g_bodies("control room", L"control_room.pcg", kBodyMagic, nullptr, kBodyParts);
game::GadgetBody g_screens("control room's screens", L"control_room_screens.pcg", kScreenMagic, nullptr, kScreenParts);
game::GadgetBody g_stripes("jetty stripes", L"jetty_stripes.pcg", kStripeMagic, kStripes, kStripeParts);

// ---- the level's meshes, by name and size

struct Own {
    uint32_t level;
    const char* name;
    uint32_t vertices, groups;
    size_t body, bodies;  // the first of ours, how many
    size_t glass, glasses;
    std::span<const Run> gone = {};  // what they are there instead of; with none, of the whole mesh
};
constexpr Own kOwn[] = {
    {kPhoenixBase, "stealthship", 7857, 35, kRoom, 2, 0, 0},
    {kPhoenixBase, "screena", 110, 3, kSideA, 1, game::control_room_art::kSonar, 1},
    {kPhoenixBase, "screenb", 110, 3, kSideB, 1, game::control_room_art::kTarget, 1},
    {kPhoenixBase, "screenc", 310, 6, kCentreLeft, 2, game::control_room_art::kRadar, 1},
    {kPhoenixBase, "screend", 109, 3, kSideD, 1, game::control_room_art::kBay, 1},
    {kPhoenixBase, "screene", 109, 3, kSideE, 1, game::control_room_art::kCode, 1},
    {kPhoenixBase, "screenf", 96, 4, kUpper, 1, game::control_room_art::kPower, 3},
    {kPhoenixBase, "chair", 206, 4, kChair, 1, 0, 0},
    {kPhoenixBase, "chair1", 205, 4, kChair1, 1, 0, 0},
    {kPhoenixBase, "chair2", 205, 4, kChair2, 1, 0, 0},
    {kCountdown, "stealthship", 11186, 107, kCountdownRoom, kFirstShuttle - kCountdownRoom, kPages, kPages, kControlRoomGone},
    {kCountdown, "Controlroom_chairs", 784, 4, 0, 0, 0, 0, kChairsGone},  // among the room's
    {kCountdown, "Objects_blastroom", 1583, 15, kFirstShuttle, kSecondShuttle - kFirstShuttle, 2 * kPages, 2, kFirstGone},
    {kCountdown, "Objects_blastroom2", 1690, 18, kSecondShuttle, kBodies - kSecondShuttle, 2 * kPages + 2, 2, kSecondGone},
};
const Own& kShip = kOwn[0];
const Own& kCountdownShip = *std::ranges::find(kOwn, kCountdown, &Own::level);

bool Here() { return R32(kLevel) == kPhoenixBase || R32(kLevel) == kCountdown; }

const Own* OwnOf(uint32_t record) {
    if (!record) return nullptr;
    const uint32_t level = R32(kLevel), vertices = R32(record + kVertexCount), groups = R32(record + kGroupCount);
    for (const Own& o : kOwn)
        if (o.level == level && o.vertices == vertices && o.groups == groups && game::MeshNamed(record, o.name)) return &o;
    return nullptr;
}

// whether jetties.cpp has moved the jetties' ends: a corner of one, in the room's mesh
bool JettiesLonger(uint32_t ship) {
    constexpr uint32_t kCorner = 677;
    constexpr float kMoved = 7.266f, kNear = 0.01f;
    return std::abs(G<float>(ship + kVertices + kCorner * kVertexSize) - kMoved) < kNear;
}

bool On() { return game::Opt().modern_terminals && g_bodies.Here() && g_screens.Here(); }

// ---- the map's lamps: the level's two strips for each on the bare walls, and the thin solid bar over the middle of each of
// the back wall's, are left out where ours are in their housing

constexpr char kLampPicture[] = "LIGHTbluestrip";
constexpr uint32_t kGroupSize = 12, kGroupTriangles = 4;
constexpr uint32_t kStrips[] = {17, 34};  // groups of the room's mesh; its others with the picture are behind our desk's

struct Strip {
    uint32_t first, triangles;  // none: 0 triangles
} g_left_out[std::size(kStrips)];  // only from ControlRoom to ControlRoomDrawn

void LeaveOutLamps(uint32_t ship) {
    const uint32_t groups = R32(ship + kGroups);
    uint32_t next = 0;
    size_t n = 0;
    for (uint32_t i = 0; groups && i < kShip.groups; i++) {
        const uint32_t group = groups + i * kGroupSize, triangles = R32(group + kGroupTriangles), first = std::exchange(next, next + triangles + 2);
        if (n == std::size(kStrips) || i != kStrips[n]) continue;
        const uint16_t slot = G<uint16_t>(group);
        const bool lamps = slot < game::kTextureRecordCount && game::TextureNamed(R32(game::kTextureRecords + slot * 4), kLampPicture);
        g_left_out[n++] = {first, lamps ? triangles : 0};
    }
}

// ---- what is gone of Countdown's meshes: moved far down where it lies in the level's own, and back with the option off

void Hide(const Own& own, uint32_t record, bool hidden) {
    constexpr float kDown = 1024;
    if (own.gone.empty()) return;
    const auto height = [&](uint32_t corner) -> float& { return G<float>(record + kVertices + corner * kVertexSize + 4); };
    if ((height(own.gone[0].from) < -kDown / 2) == hidden) return;
    for (const Run& run : own.gone)
        for (uint32_t i = run.from; i < run.to; i++) height(i) += hidden ? -kDown : kDown;
}

// whether one can see Countdown's control room from here: the level is one mesh, and in view all through it
bool NearControlRoom() {
    constexpr V kMiddle{-20.5f, 7.5f, -94.6f};
    constexpr float kFar = 45;
    return bones::Length(game::Eye() - kMiddle) < kFar;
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

// ---- our triangles, for where shots meet them (shot_shape.h)

using Shape = game::ShotShape;

const Shape& ShapeOf(const Own& own) {
    static Shape shapes[std::size(kOwn)];
    Shape& shape = shapes[&own - kOwn];
    if (shape.triangles.empty()) {
        for (size_t i = 0; i < own.bodies; i++) game::AddShape(shape, g_bodies.Shape(own.body + i));
        for (size_t i = 0; i < own.glasses; i++) game::AddShape(shape, g_screens.Shape(Still(own.glass + i)));
    }
    return shape;
}
const Shape& StripeShape() {
    static Shape shape;
    if (shape.triangles.empty()) game::AddShape(shape, g_stripes.Shape(0));
    return shape;
}

// ---- the screens that shots broke

// The small ones are part of the bodies: each a flat face with one of these parts of the bodies' picture, as
// tools/control_room/kit.py's SMALL has them, and what is left of one lies over it.
constexpr float kAtlas = 2048;
constexpr std::array<float, 4> kSmall[] = {{1040 / kAtlas, 540 / kAtlas, 1520 / kAtlas, 900 / kAtlas},
                                           {1530 / kAtlas, 540 / kAtlas, 2010 / kAtlas, 900 / kAtlas},
                                           {1040 / kAtlas, 1540 / kAtlas, 1520 / kAtlas, 1900 / kAtlas},
                                           {1530 / kAtlas, 1540 / kAtlas, 2010 / kAtlas, 1900 / kAtlas}};

// those of a body: triangles of its strip that hang together and are all in one of the pictures
std::vector<game::Pane> SmallOf(const pcmodel::Model& m) {
    const uint32_t count = pcmodel::Word(m, 8), indices = pcmodel::Word(m, 12);
    const uint8_t* vertices = m.mesh.data() + pcmodel::kHeader;
    const uint8_t* strip = vertices + size_t(count) * pcmodel::kVertexSize + 1;
    std::vector<game::BrokenLayer::Vertex> corner(count);
    std::memcpy(corner.data(), vertices, size_t(count) * pcmodel::kVertexSize);
    constexpr float kNear = 0.5f / kAtlas;
    const auto picture = [&](const game::BrokenLayer::Vertex& v) {
        for (size_t n = 0; n < std::size(kSmall); n++)
            if (const auto& p = kSmall[n]; v.u > p[0] - kNear && v.v > p[1] - kNear && v.u < p[2] + kNear && v.v < p[3] + kNear) return int(n);
        return -1;
    };
    std::vector<int> shows(count);
    std::vector<uint32_t> with(count);
    for (uint32_t i = 0; i < count; i++) shows[i] = picture(corner[i]), with[i] = i;
    const auto root = [&](uint32_t i) {
        while (with[i] != i) i = with[i] = with[with[i]];
        return i;
    };
    for (uint32_t i = 0; i + 2 < indices; i++) {
        uint16_t t[3];
        std::memcpy(t, strip + size_t(i) * 2, sizeof t);
        if (t[0] == t[1] || t[1] == t[2] || t[0] == t[2] || std::max({t[0], t[1], t[2]}) >= count) continue;
        if (shows[t[0]] < 0 || shows[t[1]] != shows[t[0]] || shows[t[2]] != shows[t[0]]) continue;
        with[root(t[0])] = root(t[1]), with[root(t[1])] = root(t[2]);
    }
    struct Found {
        uint32_t root;
        game::Pane pane;
        uint32_t corners;
    };
    std::vector<Found> found;
    for (uint32_t i = 0; i < count; i++) {
        if (shows[i] < 0) continue;
        const auto& p = kSmall[shows[i]];
        const float at[4][2] = {{p[0], p[1]}, {p[2], p[1]}, {p[2], p[3]}, {p[0], p[3]}};
        for (size_t c = 0; c < 4; c++) {
            if (std::abs(corner[i].u - at[c][0]) > kNear || std::abs(corner[i].v - at[c][1]) > kNear) continue;
            auto it = std::ranges::find(found, root(i), &Found::root);
            if (it == found.end()) it = found.insert(it, Found{root(i), {.picture = p, .normal = corner[i].normal, .colour = corner[i].colour}, 0});
            it->pane.corners[c] = corner[i].at, it->corners |= 1u << c;
        }
    }
    std::vector<game::Pane> panes;
    for (Found& f : found) {
        if (f.corners != 0xF) continue;
        constexpr float kOver = 0.0015f;
        const auto& c = f.pane.corners;
        const V out = bones::Unit(bones::Cross(c[1] - c[0], c[0] - c[3])) * kOver;
        for (V& at : f.pane.corners) at = at + out;
        panes.push_back(f.pane);
    }
    return panes;
}

const std::vector<game::Pane>& SmallPanes(const Own& own) {
    static std::vector<game::Pane> panes[std::size(kOwn)];
    static bool looked[std::size(kOwn)];
    const size_t n = &own - kOwn;
    if (!std::exchange(looked[n], true))
        for (size_t i = 0; i < own.bodies; i++)
            for (const game::Pane& pane : SmallOf(g_bodies.Shape(own.body + i))) panes[n].push_back(pane);
    return panes[n];
}

size_t SmallScreens(X86Context& ctx, const Own& own, uint32_t matrix, uint32_t item, uint32_t* draws, size_t count) {
    for (const game::Pane& glass : SmallPanes(own)) {
        const size_t screen = game::SeeScreen(glass, matrix, item);
        const game::Broken state = game::StateOf(screen);
        if (state == game::Broken::No) continue;
        if (state == game::Broken::Cracked) {
            game::BrokenLayer torn = game::Torn(screen, glass, glass);
            for (auto& v : torn.vertices) v.u = std::clamp(v.u, glass.picture[0], glass.picture[2]);  // others are beside it
            if (const uint32_t ours = game::BrokenRecord(ctx, torn, game::Blend::Opaque, g_bodies.PictureSlot(ctx, kSideA), count)) draws[count++] = ours;
        }
        count = game::BrokenGlass(ctx, screen, glass, draws, count);
    }
    return count;
}

// one of the others in place of its page and what moves on it; how many draws there are with it
size_t BrokenScreen(X86Context& ctx, size_t on, uint32_t matrix, uint32_t item, uint32_t* draws, size_t count) {
    using game::Blend;
    const game::Pane glass = game::PaneOf(g_screens.Shape(Still(on)));
    const size_t screen = game::SeeScreen(glass, matrix, item);
    const auto layer = [&](size_t part, Blend blend) {
        if (const uint32_t ours = game::BrokenRecord(ctx, game::Torn(screen, glass, game::PaneOf(g_screens.Shape(part))), blend, g_screens.PictureSlot(kPageOf[on] * 2 + part % 2), count))
            draws[count++] = ours;
    };
    if (game::StateOf(screen) == game::Broken::Cracked) {
        layer(Still(on), Blend::Opaque);
        if (g_shown[kPageOf[on]]) layer(Moving(on), Blend::Added);
    }
    return game::BrokenGlass(ctx, screen, glass, draws, count);
}

}  // namespace

std::span<const uint32_t> game::ControlRoom(X86Context& ctx, uint32_t item, uint32_t matrix) {
    if (!Here() || !item) return {};
    const uint32_t record = MeshRecord(R32(item + kItemMesh));
    const Own* own = OwnOf(record);
    if (!own) return {};
    // most: the mesh, its bodies, five for each broken screen, and the table's
    static uint32_t draws[1 + 7 + 5 * (kPages + 10) + 5];
    size_t count = 0;
    const bool ship = own == &kShip, over = ship || !own->gone.empty();
    if (over) draws[count++] = record;
    const bool on = On();
    if (on && (own != &kCountdownShip || NearControlRoom())) {
        size_t made = 0;
        bool broken[kGlasses] = {};
        StartBroken(record);
        for (size_t i = 0; i < own->bodies; i++)
            if (const uint32_t ours = g_bodies.Made(ctx, own->body + i, record)) draws[count++] = ours, made++;
        for (size_t i = 0; i < own->glasses; i++) {
            const size_t glass = own->glass + i;
            const uint32_t ours = g_screens.Made(ctx, Still(glass), record);
            if (!ours) continue;
            made++;
            broken[glass] = StateOf(SeeScreen(PaneOf(g_screens.Shape(Still(glass))), matrix, item)) != Broken::No;
            if (!broken[glass]) draws[count++] = ours;
        }
        if (made != own->bodies + own->glasses) {
            Hide(*own, record, false);
            if (!over) return {};  // not all could be: the level's own
            count = 1;
        } else {
            Hide(*own, record, true);
            if (ship) LeaveOutLamps(record);
            for (size_t i = 0; i < own->glasses; i++) {
                const size_t glass = own->glass + i;
                const uint32_t ours = g_screens.Made(ctx, Moving(glass), record);
                if (broken[glass]) count = BrokenScreen(ctx, glass, matrix, item, draws, count);
                else if (ours && g_shown[kPageOf[glass]]) draws[count++] = ours;
            }
            count = SmallScreens(ctx, *own, matrix, item, draws, count);
            if (own == &kCountdownShip) count = LongChartTable(ctx, record, matrix, item, draws, count);
        }
    } else if (!on) {
        Hide(*own, record, false);
    }
    if (ship && JettiesLonger(record) && g_stripes.Here())
        if (const uint32_t ours = g_stripes.Made(ctx, 0, record)) draws[count++] = ours;
    if (over && count == 1) return {};
    return {draws, count};
}

bool game::HasControlRoomScreens(uint32_t mesh) {
    if (!Here() || !On() || !BrokenPicturesHere()) return false;
    const Own* own = OwnOf(MeshRecord(mesh));
    return own && own->glasses;
}

void game::ControlRoomDrawn() {
    std::ranges::fill(g_left_out, Strip{});
}

bool game::ControlRoomLeavesOut(uint32_t first, uint32_t triangles) {
    return std::ranges::any_of(g_left_out, [&](const Strip& s) { return s.triangles && first == s.first && triangles == s.triangles; });
}

bool game::OnControlRoom(uint32_t thing, V from, V way, float length, V& at, V& normal) {
    constexpr uint32_t kItem = 0xB4;
    constexpr float kBefore = 0.6f, kPast = 0.15f;  // of where it was stopped
    if (!Here()) return false;
    const Own* own = nullptr;
    if (thing) {
        const uint32_t item = R32(thing + kItem);
        own = item ? OwnOf(MeshRecord(R32(item + kItemMesh))) : nullptr;
    } else if (R32(kLevel) == kCountdown) {
        own = &kCountdownShip;
    } else if (g_bodies.MadeAlready(kRoom) || g_stripes.MadeAlready(0)) {
        own = &kShip;  // the level is the game's own, and its room has been drawn
    }
    if (!own) return false;
    const float start = std::max(length - kBefore, 0.0f);
    const V first = from + way * start;
    float far = length - start + kPast;
    bool met = false;
    if (On() && own->bodies && g_bodies.MadeAlready(own->body)) met = game::Meets(ShapeOf(*own), first, way, far, normal);
    if (own == &kShip && g_stripes.MadeAlready(0)) met |= game::Meets(StripeShape(), first, way, far, normal);
    if (met) at = first + way * far;
    return met;
}

void game::UpdateControlRoom() {
    using control_room_art::kSide;
    if (!Here() || !Opt().modern_terminals) return;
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
        const auto worn = [&](size_t glass) { return kPageOf[glass] == i && g_screens.MadeAlready(Moving(glass)); };
        if (std::ranges::none_of(std::views::iota(size_t(0), kGlasses), worn)) continue;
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

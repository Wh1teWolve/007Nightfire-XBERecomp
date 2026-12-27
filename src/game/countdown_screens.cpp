// The meshes are told by their names and sizes. Each screen has three layers: a page that stands still, a texture of its
// file's; over it one whose light is added, with what moves on that page; and the glass's own static, one for all screens.
// The two that move are drawn by a thread, one picture at a time, while a screen that shows them is in view
// (countdown_screens_art.cpp).
#include "game/countdown_screens.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <future>
#include <cstring>
#include <iterator>
#include <utility>
#include <vector>

#include "common/options.h"
#include "common/save_keep.h"
#include "game/countdown_screens_art.h"
#include "game/drawn_texture.h"
#include "game/gadget_body.h"
#include "game/pc_guns.h"
#include "game/screen_breaks.h"
#include "kernel/memory.h"

namespace {

using namespace game::countdown_art;
using game::FoundTexture;
using kernel::G;
using kernel::R32;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kLevel = 0x1F658C, kCountdown = 0x07000014;
constexpr uint32_t kMeshes = 0x2A0E68;  // the loaded meshes' records
constexpr uint32_t kVertexCount = 0x08, kGroupCount = 0x10, kGroups = 0x54, kGroupSize = 12, kGroupTriangles = 4;

// ---- the file's parts: each screen's three layers, then the level's camera pictures, then what a shot leaves, whose
// pictures alone are used

constexpr Page kShows[] = {kLaunch, kRadar, kLocks,                 // the monitor room
                           kLaunch, kAir, kTarget, kLocks, kRadar,  // its twin
                           kCamera, kPower, kNoPower,               // the consoles
                           kAir, kTarget, kPlan, kSilo, kSignal,    // the security room
                           kCamera, kPlan, kSignal, kLocks};        // the server room
constexpr size_t kScreens = std::size(kShows), kLayers = 3, kPictures = 2;
constexpr size_t kCrackLight = kScreens * kLayers + kPictures, kCrackDark = kCrackLight + 1, kDead = kCrackDark + 1, kParts = kDead + 1;
static_assert(kParts <= game::GadgetBody::kMost);
constexpr size_t Still(size_t screen) { return screen * kLayers; }
constexpr size_t Moves(size_t screen) { return screen * kLayers + 1; }
constexpr size_t Snow(size_t screen) { return screen * kLayers + 2; }
constexpr size_t Picture(size_t which) { return kScreens * kLayers + which; }
// the first screen with a page has its textures
constexpr size_t FirstWith(Page page) { return size_t(std::ranges::find(kShows, page) - std::begin(kShows)); }

constexpr auto kFileParts = [] {
    std::array<game::GadgetBody::Part, kParts> parts{};
    for (size_t i = 0; i < kScreens; i++) {
        const size_t first = FirstWith(kShows[i]);
        if (first != i) parts[Still(i)].like = int(Still(first)), parts[Moves(i)].like = int(Moves(first));
        if (i) parts[Snow(i)].like = int(Snow(0));
    }
    for (size_t i = 0; i < kPictures; i++) parts[Picture(i)].screen = true;
    return parts;
}();
constexpr uint32_t kMagic = 0x31534443;  // "CDS1"
game::GadgetBody g_file("countdown screens", L"countdown_screens.pcg", kMagic, "GLASS_Camera_grab1", kFileParts);

// ---- the level's meshes

struct Own {
    const char* name;
    uint32_t vertices, groups;
    size_t screen, screens;  // the first of ours, how many
    uint32_t without;        // its groups that are not drawn then, a bit each: these screens and their glass
    int picture = -1;
};
constexpr uint32_t Bits(auto... groups) { return ((1u << groups) | ...); }
constexpr Own kOwn[] = {
    {"ComputerRoom1", 1974, 23, 0, 3, Bits(6, 14, 20, 21)},  // the two with snow stay, and their glass
    {"SecurityCheckpointA15", 2054, 22, 3, 5, Bits(7, 14, 20, 21)},
    {"CONSOLE_Camera_Active", 68, 5, 8, 1, Bits(2, 4), 0},
    {"CONSOLE_Electricity_Active", 68, 5, 9, 1, Bits(2, 4)},
    {"CONSOLE_Electricity_Inactive", 68, 5, 10, 1, Bits(0, 4)},
    {"SCREEN_GeneratorRoom_0", 58, 4, 11, 1, Bits(2, 3)},
    {"SCREENS_Generator_Room_1", 71, 5, 12, 1, Bits(3, 4)},
    {"SCREENS_Generator_Room_2", 71, 5, 13, 1, Bits(3, 4)},
    {"SCREENS_Generator_Room_3", 71, 5, 14, 1, Bits(3, 4)},
    {"SCREENS_Generator_Room_4", 71, 5, 15, 1, Bits(3, 4)},
    {"SCREENS_1", 75, 6, 16, 1, Bits(2, 5), 1},
    {"SCREENS_2", 75, 6, 17, 1, Bits(2, 5)},
    {"SCREENS_3", 75, 6, 18, 1, Bits(2, 5)},
    {"SCREEN_ServerRoom_ON", 58, 4, 19, 1, Bits(2)},
};

const Own* OwnOf(uint32_t record) {
    if (!record) return nullptr;
    const uint32_t vertices = R32(record + kVertexCount), groups = R32(record + kGroupCount);
    for (const Own& o : kOwn)
        if (o.vertices == vertices && o.groups == groups && game::MeshNamed(record, o.name)) return &o;
    return nullptr;
}

// what is left out while the level's own part of a mesh is drawn, and not of ours, whose strips are as short: only from
// CountdownScreens to CountdownScreensDrawn
struct LeftOut {
    uint32_t mesh = 0, record = 0;
    struct {
        uint32_t first, triangles;
    } strips[4];
    size_t count = 0;
} g_out;

void LeaveOut(uint32_t mesh, uint32_t record, const Own& own) {
    g_out = {.mesh = mesh, .record = record};
    const uint32_t groups = R32(record + kGroups);
    for (uint32_t i = 0, next = 0; groups && i < own.groups; i++) {
        const uint32_t triangles = R32(groups + i * kGroupSize + kGroupTriangles);
        if (own.without >> i & 1) g_out.strips[g_out.count++] = {next, triangles};
        next += triangles + 2;
    }
}

// ---- the layers of broken screens: one record of ours, drawn over and over, each time with the next of a ring of
// vertices, since the renderer reads them after the draw is recorded

constexpr uint32_t kOpaque = 0x007B01E0, kAdded = 0x007B01C2, kTaken = 0x007B01C4;  // a group's states; taken away from what is there
constexpr uint32_t kRing = 192;

pcmodel::Model g_quads;
struct Quads {
    uint32_t record = 0, vertex = 0, index = 0;
} g_made;
save::Keep g_keep_quads{g_made};
uint32_t g_ring = 0;
struct Ready {
    size_t which;  // of the records to draw
    uint32_t vertices, states;
    uint16_t slot;
};
std::vector<Ready> g_ready;  // only from CountdownScreens to CountdownScreensDrawn

// the engine's record of so many quads apart, as the file's are of one
void ShapeQuads() {
    using game::BrokenLayer;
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

// one more layer to draw: the record to draw it with, or 0
uint32_t Layer(X86Context& ctx, const game::BrokenLayer& layer, uint32_t states, uint16_t slot, size_t which) {
    if (layer.vertices.empty() || !slot) return 0;
    const uint32_t record = QuadsMade(ctx, slot);
    if (!record) return 0;
    const pcmodel::Layout l(g_quads);
    const uint32_t at = record + l.copies_at + g_ring * l.copy_size;
    g_ring = (g_ring + 1) % kRing;
    auto* out = &G<game::BrokenLayer::Vertex>(at);
    for (size_t i = 0; i < game::BrokenLayer::kVertices; i++) out[i] = layer.vertices[std::min(i, layer.vertices.size() - 1)];
    g_ready.push_back({which, at, states, slot});
    return record;
}

uint16_t SlotOf(uint32_t record) { return record ? G<uint16_t>(R32(record + kGroups)) : 0; }

// ---- what moves

constexpr size_t kStatic = kPages, kDrawn = kPages + 1;  // the pages', and the glass's
FoundTexture g_moving[kDrawn];                           // the level's textures that show it
bool g_shown[kDrawn];                                    // there is a picture in them
save::Keep g_keep{g_moving, g_shown};
game::OwnPixels g_pixels[kDrawn];  // for good
bool g_painted[kDrawn];            // they have had a picture
Clock::time_point g_start;         // of the level, for the launch's clock

// how often each has a new picture, milliseconds: what sweeps goes smoothly, the rest is slow
constexpr int kEach[kDrawn] = {200, 66, 100, 300, 66, 200, 150, 150, 120, 200, 90, 60};

size_t PartOf(size_t drawn) { return drawn == kStatic ? Snow(0) : Moves(FirstWith(Page(drawn))); }

FoundTexture TextureIn(size_t part) {
    const uint16_t slot = g_file.PictureSlot(part);
    const uint32_t record = slot ? R32(game::kTextureRecords + slot * 4) : 0;
    return {.record = record, .count = record ? 1u : 0u};
}

// whether a screen that would show it is in view, by the page under it
bool InView(size_t drawn) {
    if (drawn != kStatic) return game::TextureSeen(TextureIn(Still(FirstWith(Page(drawn)))));
    for (size_t i = 0; i < kPages; i++)
        if (InView(i)) return true;
    return false;
}

}  // namespace

std::span<const uint32_t> game::CountdownScreens(X86Context& ctx, uint32_t item, uint32_t matrix) {
    if (R32(kLevel) != kCountdown || !Opt().modern_terminals || !item) return {};
    const uint32_t mesh = R32(item + 4);
    const uint32_t record = MeshRecord(mesh);
    const Own* own = OwnOf(record);
    if (!own || !g_file.Here()) return {};
    static uint32_t draws[1 + 5 * 7];
    size_t count = 0;
    draws[count++] = record;
    const auto put = [&](size_t part) {
        const uint32_t ours = g_file.Made(ctx, part, record);
        if (ours) draws[count++] = ours;
        return ours != 0;
    };
    for (size_t i = own->screen; i < own->screen + own->screens; i++)
        if (!g_file.Made(ctx, Still(i), record)) return {};  // not all could be: the level's own
    g_ready.clear();
    for (size_t i = own->screen; i < own->screen + own->screens; i++) {
        // made in any case: their textures are there from then on, for the first picture
        const uint32_t moves = g_file.Made(ctx, Moves(i), record), snow = g_file.Made(ctx, Snow(i), record);
        const Pane glass = PaneOf(g_file.Shape(Still(i)));
        const size_t screen = SeeScreen(glass, matrix, item);
        const Broken state = StateOf(screen);
        if (state != Broken::No) {
            constexpr float kDarkOver = 0.004f, kLightOver = 0.005f;
            const auto layer = [&](const BrokenLayer& l, uint32_t states, uint16_t slot) {
                if (const uint32_t ours = Layer(ctx, l, states, slot, count)) draws[count++] = ours;
            };
            const bool dead = state == Broken::Dead;
            if (dead) {
                layer(Whole({.corners = glass.corners, .normal = glass.normal, .colour = 0xFF808080}, 0), kOpaque, g_file.PictureSlot(ctx, kDead));
            } else {
                layer(Torn(screen, glass, glass), kOpaque, SlotOf(g_file.MadeAlready(Still(i))));
                if (own->picture >= 0) {
                    const size_t part = Picture(size_t(own->picture));
                    layer(Torn(screen, glass, PaneOf(g_file.Shape(part))), kOpaque, SlotOf(g_file.Made(ctx, part, record)));
                }
                if (moves && g_shown[kShows[i]]) layer(Torn(screen, glass, PaneOf(g_file.Shape(Moves(i)))), kAdded, SlotOf(moves));
                for (int n = Tears(screen) ? 2 : 1; snow && g_shown[kStatic] && n; n--) draws[count++] = snow;
            }
            layer(Cracks(screen, glass, kDarkOver, dead ? 0.35f : 1), kTaken, g_file.PictureSlot(ctx, kCrackDark));
            layer(Cracks(screen, glass, kLightOver, dead ? 0.62f : 0.9f), kAdded, g_file.PictureSlot(ctx, kCrackLight));
            continue;
        }
        put(Still(i));
        if (own->picture >= 0) put(Picture(size_t(own->picture)));
        if (moves && g_shown[kShows[i]]) draws[count++] = moves;
        if (snow && g_shown[kStatic]) draws[count++] = snow;
    }
    LeaveOut(mesh, record, *own);
    return {draws, count};
}

void game::CountdownPart(size_t which) {
    constexpr uint32_t kVertexBuffers = 0x2DECEC, kVertexBufferSize = 0x24, kLikeFrom = 0x20, kLikeTo = 0x4C;
    for (const Ready& r : g_ready) {
        if (r.which != which) continue;
        kernel::W32(kVertexBuffers + g_made.vertex * kVertexBufferSize + 4, r.vertices);
        const uint32_t group = R32(g_made.record + kGroups);
        G<uint16_t>(group) = r.slot;
        kernel::W32(group + 8, r.states);
        std::memcpy(&G<uint8_t>(g_made.record + kLikeFrom), &G<uint8_t>(g_out.record + kLikeFrom), kLikeTo - kLikeFrom);
    }
}

bool game::HasCountdownScreens(uint32_t mesh) { return R32(kLevel) == kCountdown && OwnOf(MeshRecord(mesh)); }

void game::CountdownScreensDrawn() { g_out = {}, g_ready.clear(); }

bool game::CountdownLeavesOut(uint32_t first, uint32_t triangles) {
    if (!g_out.count || R32(kMeshes + g_out.mesh * 4) != g_out.record) return false;
    return std::any_of(g_out.strips, g_out.strips + g_out.count, [&](const auto& s) { return s.first == first && s.triangles == triangles; });
}

void game::UpdateCountdownScreens() {
    if (R32(kLevel) != kCountdown || !Opt().modern_terminals) return;
    static Clock::time_point due[kDrawn], next;
    static size_t drawn = 0;
    static auto& picture = *new std::future<std::vector<uint32_t>>;  // outlives the program's own variables
    const Clock::time_point now = Clock::now();
    if (g_start == Clock::time_point{}) g_start = now;
    if (picture.valid() && picture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const std::vector<uint32_t> texels = picture.get();
        const uint32_t side = drawn == kStatic ? kStaticSide : kSide;
        if (MakePixels(g_pixels[drawn], side, side)) PutPixels(g_pixels[drawn], g_shown[drawn] ? g_moving[drawn] : FoundTexture{}, texels), g_painted[drawn] = true;
    }
    size_t late = kDrawn;
    float most = 0;
    for (size_t i = 0; i < kDrawn; i++) {
        if (g_painted[i] && !g_shown[i]) {
            g_moving[i] = TextureIn(PartOf(i));
            if (g_moving[i].count) PointTexture(g_moving[i], g_pixels[i], true), g_shown[i] = true;
        }
        const float over = std::chrono::duration<float, std::milli>(now - due[i]).count() / float(kEach[i]);
        if (over < 0 || !InView(i)) continue;
        if (late == kDrawn || over > most) late = i, most = over;
    }
    constexpr std::chrono::milliseconds kApart{12};  // no more than this many pictures, whatever is in view
    if (late == kDrawn || picture.valid() || now < next) return;
    next = now + kApart, due[late] = now + std::chrono::milliseconds(kEach[late]), drawn = late;
    const double time = std::chrono::duration<double>(now - g_start).count();
    picture = std::async(std::launch::async, [late, time] { return Texels(late == kStatic ? Static(time) : Moving(Page(late), time)); });
}

void game::FreeCountdownScreens(X86Context& ctx) {
    // the textures' own words again, for the game to let go of
    for (size_t i = 0; i < kDrawn; i++) {
        const FoundTexture now = TextureIn(PartOf(i));
        if (g_shown[i] && now.count && now.record == g_moving[i].record && TextureOf(now, 0)) PointTexture(g_moving[i], g_pixels[i], false);
        g_moving[i] = {}, g_shown[i] = false;
    }
    g_out = {}, g_start = {};
    g_ready.clear();
    if (g_made.vertex || g_made.index) FreeMeshBuffers(ctx, g_made.vertex, g_made.index);
    g_made = {};
    g_file.Free(ctx);
}

void game::ForgetCountdownScreenBuffers() {
    for (size_t i = 0; i < kDrawn; i++) g_moving[i] = {}, g_shown[i] = false;
    g_made.vertex = g_made.index = 0;
    g_file.ForgetBuffers();
}

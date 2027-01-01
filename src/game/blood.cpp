// Blood. The game has no blood sprite: its smoke (0x2000039) is drawn by adding light and the explosions' dark smoke
// (0x200001F) by taking it away, so no colour makes either look like blood. The blood is therefore made of the game's
// particles (0xCD140, which keeps their room, life and place in the draw order) but moved, lit and drawn here.
//
// A particle is an object of type 0x0E, its update 0xCD560 and its draw 0xDA750 (object, view), which turns its mesh
// to the view and draws it (0xDDE50). The mesh's material sets the texture (0xE4950), the blend (0xE5060: 0 over what
// is behind by alpha, 1 added, 2 taken away) and the alpha test's reference (0xE5650). For blood those three are
// answered with the blood's own texture, 0 and 1, and the mesh is placed here. The colour is the room's light (+0xDC,
// which 0x21110 fills) on the blood's red.
//
// A hit makes a spray, its pictures (blood_pictures.cpp) played through once, loose drops, and splats where rays from
// the wound (the game's own, 0x2C4E0) meet the floor and walls. The splats are particles too, lying on the surface;
// the oldest fade as new ones come, sooner where many land together. One that reaches past its surface's edge has a
// picture of its own, cut along it.
#include "game/blood.h"
#include "game/cold_breath.h"
#include "game/control_room.h"
#include "game/countdown_screens.h"
#include "game/drawn_texture.h"
#include "game/explosions.h"
#include "game/pc_maps.h"
#include "game/smoke_volume.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <chrono>
#include <future>
#include <memory>
#include <unordered_map>
#include <vector>

#include "common/guest_call.h"
#include "game/blood_pictures.h"
#include "game/blood_texture.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "game/fpsfixes/step.h"
#include "game/level_start.h"
#include "game/stains.h"
#include "game/xray.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMakeParticle = 0xCD140;  // cdecl (room, position, velocity, 0, start, end, sprite, kind, colour,
                                             // end colour, life)
constexpr uint32_t kSprite = 0x2000039;
constexpr uint32_t kStill = 2;  // the kind the game only ages
constexpr uint32_t kWhite = 0xFFFFFFFF;

// the particle object
constexpr uint32_t kPosition = 0x24;
constexpr uint32_t kDrawnPosition = 0xA0;
constexpr uint32_t kMesh = 0xB4;
constexpr uint32_t kMeshArgument = 0xC8;
constexpr uint32_t kFlags = 0xCC;
constexpr uint32_t kHidden = 0x10;
constexpr uint32_t kState = 0xDA;  // byte
constexpr uint8_t kRemove = 1;     // freed on the next frame
constexpr uint32_t kType = 0xDB;   // byte
constexpr uint8_t kParticle = 0x0E;
constexpr uint32_t kLight = 0xDC;  // three bytes

constexpr uint32_t kViewAxes = 0x180;       // in the view: its right, up and forward, 0x10 apart
constexpr uint32_t kDrawMesh = 0xDDE50;     // cdecl (mesh, matrix, 0xC8's)
constexpr uint32_t kSetColour = 0xDDF00;    // cdecl (alpha, red, green, blue)
constexpr uint32_t kSetSecondTexture = 0xE3C10;  // cdecl (texture or 0, how)
constexpr uint32_t kSetTexture = 0xE4950;   // cdecl (texture)
constexpr uint32_t kDrawStrip = 0xE4B80;    // cdecl (first index, triangles)
constexpr uint32_t kMeshIndices = 0x1117C8;  // where the first index is
constexpr uint32_t kSetBlend = 0xE5060;     // cdecl (blend)
constexpr uint32_t kSetAlphaRef = 0xE5650;  // cdecl (reference)
constexpr uint32_t kTextureSet = 0x2C6F84;  // what each last set
constexpr uint32_t kBlendSet = 0x2C6F90;
constexpr uint32_t kAlphaRefSet = 0x2C6FA0;
constexpr uint32_t kDeviceSetTexture = 0x103EB0;  // D3DDevice_SetTexture (stage, texture)
constexpr uint32_t kBlendOver = 0;
constexpr uint32_t kLowAlphaRef = 1;
constexpr uint32_t kNone = 0xFFFFFFFF;

// a ray through the rooms, cdecl (from, to, room, object to pass, 0, contacts out, 1, what to pass, 0): true if it
// met anything, the contacts nearest first, given back with 0x294D0 (contacts)
constexpr uint32_t kRay = 0x2C4E0;
constexpr uint32_t kFreeContacts = 0x294D0;
constexpr uint32_t kLevelOnly = 0x90;  // past objects and the rooms' furnishings
constexpr uint32_t kContactNormal = 0x10;
constexpr uint32_t kContactPosition = 0x38;
constexpr uint32_t kContactMaterial = 0x44;  // byte, low six bits
constexpr uint32_t kContactRoom = 0x48;
constexpr uint8_t kDeepWater = 13, kShallowWater = 14;

constexpr uint32_t kPlayer1View = 0x1F661C;
constexpr uint32_t kViewPosition = 0xB8;
constexpr uint32_t kViewObject = 0x1F4;  // whose eyes it is from

struct Vec {
    float x, y, z;
};
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator*(Vec a, float s) { return {a.x * s, a.y * s, a.z * s}; }
Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec Cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Length(Vec a) { return std::sqrt(Dot(a, a)); }
Vec Unit(Vec a) {
    float l = Length(a);
    return l > 1e-5f ? a * (1.0f / l) : Vec{0.0f, 1.0f, 0.0f};
}

uint32_t g_seed = 0x9E3779B9u;
float Unit() {  // 0 to 1
    g_seed = g_seed * 1664525u + 1013904223u;
    return float(g_seed >> 8) / float(1u << 24);
}
float Signed() { return Unit() * 2.0f - 1.0f; }
float Between(float a, float b) { return a + (b - a) * Unit(); }

// The look. Sizes are in metres, speeds in metres a second, lives in sixtieths.

constexpr float kGravity = 9.8f;
constexpr Vec kRed{94.0f, 5.0f, 15.0f};  // in full light: wine, as blood is
constexpr float kLeastLight = 0.42f;     // of it, so blood in a dark room still shows against black
// the sprite's mesh, from its middle to its sides and top: a size is this much larger when seen
constexpr float kMeshAcross = 2.86f, kMeshAlong = 2.99f;
constexpr float kForever = 1e9f;
constexpr float kLeaves = 80.0f;        // how long an old splat takes to go

enum class Kind { kBurst, kJet, kDrop, kSplat };

// How much of a splat has its surface under it, on a lattice over its picture; the edge runs between the points that
// have and those that have not, through where it was found on the lines that join them.
struct Cut {
    static constexpr int kCells = 10, kPoints = kCells + 1;
    std::array<bool, kPoints * kPoints> on{};
    std::array<float, kPoints * kPoints> across{}, down{};  // from a point to the next: how far along the edge is
    uint32_t number = 0;                                    // none has another's
    static size_t At(int x, int y) { return size_t(y * kPoints + x); }
};

struct Blood {
    Kind kind;
    Vec velocity;
    float drag;        // a second
    float gravity;     // m/s2
    float size;        // half width
    float life;
    float age;         // below 0, not there yet
    float roll;
    float shade;
    Vec normal;        // a splat's surface; a jet's way
    int picture;       // which splat
    uint32_t of = 0;   // whose
    std::shared_ptr<const Cut> cut;  // none for a splat that lies whole
};
std::unordered_map<uint32_t, Blood> g_blood;  // by particle
std::deque<uint32_t> g_splats;                // oldest first

// a ray to look for a splat's place with, after the frame's objects are done
struct Throw {
    uint32_t room;
    Vec from, to;
    float size;
    float speed;   // of what lands there, m/s
    uint32_t of;   // whose blood
};
std::vector<Throw> g_throws;
uint32_t g_level = 0;  // the level start these belong to
save::Keep g_keep{g_blood, g_splats, g_throws, g_level};

float Smooth(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

struct Textures {
    std::vector<uint32_t> burst, jet, splat;
    uint32_t drop = 0;
    std::vector<game::Picture> splat_pictures, stain_pictures;
    std::vector<uint32_t> cut;  // for the splats that are cut, taken in turns
};
constexpr size_t kMostSplats = 36;
constexpr size_t kCutTextures = kMostSplats + 12;  // and for those that fade

Textures MakeTextures() {
    game::BloodPictures pictures = game::MakeBloodPictures();
    Textures out;
    for (game::Picture& p : pictures.burst) out.burst.push_back(game::MakeGreyTexture(std::move(p)));
    for (game::Picture& p : pictures.jet) out.jet.push_back(game::MakeGreyTexture(std::move(p)));
    for (game::Picture& p : pictures.splat) out.splat.push_back(game::MakeGreyTexture(p));
    for (size_t i = 0; i < kCutTextures; i++) {
        const uint32_t texture = game::KeepOutOfSaves(game::MakeGreyTexture(pictures.splat.front()));
        if (texture) out.cut.push_back(texture);
    }
    out.splat_pictures = std::move(pictures.splat);
    out.stain_pictures = std::move(pictures.stain);
    out.drop = game::MakeGreyTexture(std::move(pictures.drop));
    return out;
}

// begun on a thread as the first level loads (or at its first particle), some 700 ms of work; until they are there
// blood waits rather than stop the game for them
const std::shared_future<Textures>& TexturesToCome() {
    static const std::shared_future<Textures> textures = std::async(std::launch::async, MakeTextures).share();
    return textures;
}

bool Ready() { return TexturesToCome().wait_for(std::chrono::seconds(0)) == std::future_status::ready; }

const Textures& TheTextures() { return TexturesToCome().get(); }

// what the material asked for while blood is drawn
struct Drawing {
    uint32_t texture = 0;  // the blood's, 0 when none is drawn
    uint32_t blend = kNone;
    uint32_t alpha_ref = kNone;
    const std::vector<std::vector<game::StainDraw>>* groups = nullptr;  // a mesh's stains
    uint32_t group = 0;                                                 // the next
    bool On() const { return texture || groups; }
};
Drawing g_drawing;

uint32_t g_of = 0;  // whose blood is made

uint32_t Spawn(X86Context& ctx, uint32_t room, Vec at, const Blood& blood) {
    constexpr uint32_t kLongLife = 0x7FFF;  // its end is ours
    static const uint32_t scratch = mem::AllocSystem(sizeof(Vec) * 2);
    G<Vec>(scratch) = at;
    G<Vec>(scratch + uint32_t(sizeof(Vec))) = {0.0f, 0.0f, 0.0f};
    uint32_t size = game::Bits(blood.size);
    uint32_t particle =
        kernel::CallGuest(ctx, kMakeParticle,
                          {room, scratch, scratch + uint32_t(sizeof(Vec)), 0, size, size, kSprite, kStill, kWhite,
                           kWhite, kLongLife});
    if (particle) {
        g_blood[particle] = blood;
        g_blood[particle].of = g_of;
    }
    return particle;
}

void SpawnSpray(X86Context& ctx, uint32_t room, Vec at, Vec way, float size, float life, float delay = 0.0f) {
    // seen nearly along its way it is a burst towards the eye, from the side a jet
    uint32_t view = R32(kPlayer1View);
    Vec sight = view ? Unit(G<Vec>(view + kViewPosition) - at) : way;
    bool jet = std::abs(Dot(sight, way)) < 0.78f;
    Spawn(ctx, room, at,
          {.kind = jet ? Kind::kJet : Kind::kBurst, .velocity = way * (jet ? 0.3f : 0.8f), .drag = 5.0f,
           .gravity = 1.5f, .size = jet ? size * 1.25f : size, .life = life, .age = -delay,
           .roll = jet ? Signed() * 0.2f : Unit() * 6.2831853f, .shade = Between(0.8f, 1.0f), .normal = way,
           .picture = 0});
}

void SpawnDrops(X86Context& ctx, uint32_t room, Vec at, Vec along, int count, float slow, float fast, float spread,
                float lift, float delay = 0.0f, float larger = 1.0f, float longer = 1.0f) {
    for (int i = 0; i < count; i++) {
        float speed = Between(slow, fast);
        Vec aside{Signed(), Signed(), Signed()};
        Spawn(ctx, room, at,
              {.kind = Kind::kDrop, .velocity = along * speed + aside * (spread * speed) + Vec{0.0f, lift * Unit(), 0.0f},
               .drag = 1.6f, .gravity = kGravity, .size = (0.0018f + 0.0042f * Unit() * Unit()) * larger,
               .life = Between(16.0f, 34.0f) * longer, .age = -delay, .roll = 0.0f, .shade = Between(0.7f, 1.0f), .normal = {},
               .picture = 0});
    }
}

struct Contact {
    Vec at, normal;
    uint32_t room;
    uint8_t material;
};

bool Ray(X86Context& ctx, uint32_t room, Vec from, Vec to, Contact& out) {
    static const uint32_t scratch = mem::AllocSystem(sizeof(Vec) * 2 + 4);
    constexpr uint32_t kTo = sizeof(Vec), kOut = sizeof(Vec) * 2;
    G<Vec>(scratch) = from;
    G<Vec>(scratch + kTo) = to;
    kernel::W32(scratch + kOut, 0);
    kernel::CallGuest(ctx, kRay, {scratch, scratch + kTo, room, 0, 0, scratch + kOut, 1, kLevelOnly, 0});
    uint32_t contact = R32(scratch + kOut);
    if (!contact) return false;
    uint32_t wall = game::PcMapWallRoom(contact);
    out = {G<Vec>(contact + kContactPosition), G<Vec>(contact + kContactNormal), wall ? wall : R32(contact + kContactRoom),
           uint8_t(G<uint8_t>(contact + kContactMaterial) & 0x3F)};
    kernel::CallGuest(ctx, kFreeContacts, {scratch + kOut});
    return true;
}

// how a splat lies: the ways its picture's right and top go, and into the surface
struct Laid {
    Vec across, along, into;
};
Laid LaidOn(uint32_t view, Vec normal, float roll) {
    // turned as the view's axes are, so the mesh's face is towards the eye
    const Vec right = G<Vec>(view + kViewAxes), up = G<Vec>(view + kViewAxes + 0x10), forward = G<Vec>(view + kViewAxes + 0x20);
    const float hand = Dot(Cross(right, up), forward) < 0.0f ? -1.0f : 1.0f, c = std::cos(roll), s = std::sin(roll);
    const Vec into = normal * -1.0f;
    const Vec side = Unit(Cross(into, std::abs(into.y) < 0.9f ? Vec{0.0f, 1.0f, 0.0f} : Vec{1.0f, 0.0f, 0.0f}));
    const Vec other = Cross(into, side) * hand;
    return {side * c + other * s, other * c + side * -s, into};
}

// whether the surface met at c is there too as far as off from it, and whether something stands between
enum class Under { kSurface, kNothing, kBehind };
Under UnderAt(X86Context& ctx, const Contact& c, Vec off, bool look_between = true) {
    constexpr float kOver = 0.08f, kLevel = 0.03f, kSameWay = 0.97f;
    Contact other;
    const Vec over = c.at + c.normal * kOver;
    if (!Ray(ctx, c.room, over + off, over + off - c.normal * (2.0f * kOver), other) || Dot(other.normal, c.normal) < kSameWay ||
        std::abs(Dot(other.at - c.at, c.normal)) > kLevel)
        return Under::kNothing;
    return look_between && Ray(ctx, c.room, over, over + off, other) ? Under::kBehind : Under::kSurface;
}

// where a splat is to be cut; none where the surface goes on under all of it. Some 200 rays, 2 ms
std::shared_ptr<const Cut> CutOf(X86Context& ctx, const Contact& c, const Laid& laid, float size) {
    const auto off = [&](float x, float y) { return laid.across * (x * size * kMeshAcross) + laid.along * (y * size * kMeshAlong); };
    constexpr float kRim = 0.92f;  // its drops lie within
    bool whole = true, walls = false;  // walls: something stands on the surface, which no other ray need look for
    for (int i = 0; i < 12; i++) {
        const float a = float(i) * 6.2831853f / 12.0f, reach = kRim * (i % 2 ? 0.6f : 1.0f);
        const Under there = UnderAt(ctx, c, off(std::cos(a) * reach, std::sin(a) * reach));
        whole = whole && there == Under::kSurface;
        walls = walls || there == Under::kBehind;
    }
    if (whole) return nullptr;
    static uint32_t cuts = 0;
    auto cut = std::make_shared<Cut>();
    cut->number = ++cuts;
    std::array<Under, Cut::kPoints * Cut::kPoints> under{};
    std::array<bool, Cut::kPoints * Cut::kPoints> looked{};
    const auto place = [](float i) { return i * 2.0f / float(Cut::kCells) - 1.0f; };
    const auto cell = 2.0f / float(Cut::kCells);
    for (int y = 0; y < Cut::kPoints; y++) {
        for (int x = 0; x < Cut::kPoints; x++) {
            const float px = place(float(x)), py = -place(float(y));
            const size_t at = Cut::At(x, y);
            looked[at] = std::hypot(px, py) < kRim + cell;  // nothing is drawn in the corners
            under[at] = looked[at] ? UnderAt(ctx, c, off(px, py), walls) : Under::kNothing;
            cut->on[at] = under[at] == Under::kSurface;
        }
    }
    const auto edge = [&](int x, int y, int dx, int dy) {
        const size_t a = Cut::At(x, y), b = Cut::At(x + dx, y + dy);
        if (cut->on[a] == cut->on[b]) return 0.0f;
        if (!looked[a] || !looked[b]) return looked[a] ? 1.0f : 0.0f;
        const bool between = under[a] == Under::kBehind || under[b] == Under::kBehind;
        float low = 0.0f, high = 1.0f;
        for (int i = 0; i < 5; i++) {
            const float t = (low + high) / 2.0f;
            const Vec there = off(place(float(x) + t * float(dx)), -place(float(y) + t * float(dy)));
            ((UnderAt(ctx, c, there, between) == Under::kSurface) == cut->on[a] ? low : high) = t;
        }
        return (low + high) / 2.0f;
    };
    for (int y = 0; y < Cut::kPoints; y++) {
        for (int x = 0; x < Cut::kPoints; x++) {
            if (x < Cut::kCells) cut->across[Cut::At(x, y)] = edge(x, y, 1, 0);
            if (y < Cut::kCells) cut->down[Cut::At(x, y)] = edge(x, y, 0, 1);
        }
    }
    return cut;
}

// takes what has nothing under it out of a picture
void Trim(game::Picture& picture, const Cut& cut) {
    struct Point {
        float x, y;
    };
    for (int cy = 0; cy < Cut::kCells; cy++) {
        for (int cx = 0; cx < Cut::kCells; cx++) {
            const bool on[4] = {cut.on[Cut::At(cx, cy)], cut.on[Cut::At(cx + 1, cy)], cut.on[Cut::At(cx + 1, cy + 1)],
                                cut.on[Cut::At(cx, cy + 1)]};
            if (on[0] && on[1] && on[2] && on[3]) continue;
            const Point corners[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
            const Point edges[4] = {{cut.across[Cut::At(cx, cy)], 0}, {1, cut.down[Cut::At(cx + 1, cy)]},
                                    {cut.across[Cut::At(cx, cy + 1)], 1}, {0, cut.down[Cut::At(cx, cy)]}};
            Point shape[8];
            int count = 0;
            for (int i = 0; i < 4; i++) {
                if (on[i]) shape[count++] = corners[i];
                if (on[i] != on[(i + 1) % 4]) shape[count++] = edges[i];
            }
            const auto inside = [&](float x, float y) {
                bool in = false;
                for (int i = 0, j = count - 1; i < count; j = i++) {
                    const Point a = shape[i], b = shape[j];
                    if ((a.y > y) != (b.y > y) && x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x) in = !in;
                }
                return in;
            };
            const uint32_t x0 = uint32_t(cx) * picture.width / Cut::kCells, x1 = uint32_t(cx + 1) * picture.width / Cut::kCells;
            const uint32_t y0 = uint32_t(cy) * picture.height / Cut::kCells, y1 = uint32_t(cy + 1) * picture.height / Cut::kCells;
            for (uint32_t y = y0; y < y1; y++) {
                for (uint32_t x = x0; x < x1; x++) {
                    const float px = (float(x) + 0.5f) * float(Cut::kCells) / float(picture.width) - float(cx);
                    const float py = (float(y) + 0.5f) * float(Cut::kCells) / float(picture.height) - float(cy);
                    if (!inside(px, py)) picture.alpha[size_t(y) * picture.width + x] = 0;
                }
            }
        }
    }
}

// The texture of a splat that is cut, made anew where another's took its place or a quick load brought the splat back.
// 0 when every one of them is another's in this same frame.
uint32_t CutTexture(const Blood& b) {
    struct Use {
        uint32_t cut = 0, frame = 0;
    };
    static std::array<Use, kCutTextures> uses{};  // textures are never lost, so neither is what is in them
    constexpr uint32_t kFrameCount = 0x1F65B4;
    const Textures& textures = TheTextures();
    const uint32_t now = R32(kFrameCount);
    size_t oldest = 0;
    uint32_t unused = 0;
    for (size_t i = 0; i < textures.cut.size(); i++) {
        if (uses[i].cut == b.cut->number) {
            uses[i].frame = now;
            return textures.cut[i];
        }
        const uint32_t since = uses[i].cut ? now - uses[i].frame : ~0u;
        if (since > unused) oldest = i, unused = since;
    }
    if (!unused) return 0;
    game::Picture picture = textures.splat_pictures[size_t(b.picture)];
    Trim(picture, *b.cut);
    game::FillGreyTexture(textures.cut[oldest], std::move(picture));
    uses[oldest] = {b.cut->number, now};
    return textures.cut[oldest];
}

void Leave(uint32_t splat) {
    auto it = g_blood.find(splat);
    if (it != g_blood.end()) it->second.life = std::max(it->second.age, 0.0f) + kLeaves;
}

// true for one that was cut, which takes a while
bool SpawnSplat(X86Context& ctx, const Throw& t) {
    constexpr int kMostTogether = 5;  // splats this near one another: more would run into a pool
    constexpr float kNear = 0.65f;
    g_of = t.of;
    Contact c;
    bool met = Ray(ctx, t.room, t.from, t.to, c);
    if (!met || !c.room || c.material == kDeepWater || c.material == kShallowWater) return false;
    const uint32_t view = R32(kPlayer1View);
    if (!view) return false;
    const float roll = Unit() * 6.2831853f;
    std::shared_ptr<const Cut> cut = CutOf(ctx, c, LaidOn(view, c.normal, roll), t.size);
    float flight = Length(c.at - t.from) / std::max(t.speed, 0.5f) * 60.0f;
    uint32_t splat = Spawn(ctx, c.room, c.at + c.normal * 0.006f,
                           {.kind = Kind::kSplat, .velocity = {}, .drag = 0.0f, .gravity = 0.0f, .size = t.size,
                            .life = kForever, .age = -flight, .roll = roll,
                            .shade = Between(0.62f, 0.8f), .normal = c.normal,
                            .picture = int(Unit() * float(game::kSplats) * 0.999f)});
    if (!splat) return false;
    const bool was_cut = cut != nullptr;
    g_blood[splat].cut = std::move(cut);
    g_splats.push_back(splat);
    int together = 0;
    for (size_t i = g_splats.size(); i-- > 0;) {
        if (Length(G<Vec>(g_splats[i] + kPosition) - c.at) > kNear || ++together <= kMostTogether) continue;
        Leave(g_splats[i]);
        g_splats.erase(g_splats.begin() + std::ptrdiff_t(i));
    }
    if (g_splats.size() > kMostSplats) {
        Leave(g_splats.front());
        g_splats.pop_front();
    }
    return was_cut;
}

void DrawBlood(X86Context& ctx, uint32_t object, uint32_t view, const Blood& b) {
    if (b.age < 0.0f || !Ready()) return;
    Vec right = G<Vec>(view + kViewAxes);
    Vec up = G<Vec>(view + kViewAxes + 0x10);
    Vec forward = G<Vec>(view + kViewAxes + 0x20);
    Vec at = G<Vec>(object + kDrawnPosition);
    const Textures& textures = TheTextures();
    float t = std::clamp(b.age / b.life, 0.0f, 1.0f);
    uint32_t texture = textures.drop;
    float alpha = 1.0f;
    float c = std::cos(b.roll), s = std::sin(b.roll);
    Vec across = right * c + up * s, along = up * c + right * -s;
    float width = b.size, length = b.size;
    int frame = std::min(int(t * float(game::kSprayFrames)), game::kSprayFrames - 1);
    switch (b.kind) {
    case Kind::kBurst:
        texture = textures.burst[size_t(frame)];
        break;
    case Kind::kJet: {
        texture = textures.jet[size_t(frame)];
        float x = Dot(b.normal, right), y = Dot(b.normal, up), flat = std::max(std::sqrt(x * x + y * y), 1e-3f);
        along = up * (y / flat) + right * (x / flat);
        across = right * (y / flat) + up * (-x / flat);
        length *= std::max(flat, 0.6f);
        at = at + along * (length * 0.9f);  // its foot at the wound
        break;
    }
    case Kind::kDrop: {
        constexpr float kShutter = 0.013f;  // seconds of its path the eye runs together
        float x = Dot(b.velocity, right), y = Dot(b.velocity, up), speed = std::sqrt(x * x + y * y);
        if (speed > 1e-3f) {
            along = up * (y / speed) + right * (x / speed);
            across = right * (y / speed) + up * (-x / speed);
        }
        length = width * 1.5f + speed * std::min(kShutter, b.age / 60.0f) * 0.5f;
        alpha = Smooth(0.0f, 3.0f, b.age) * (1.0f - Smooth(0.75f, 1.0f, t));  // out of the spray
        break;
    }
    case Kind::kSplat: {
        texture = b.cut ? CutTexture(b) : textures.splat[size_t(b.picture)];
        const Laid laid = LaidOn(view, b.normal, b.roll);
        across = laid.across;
        along = laid.along;
        forward = laid.into;
        // it spreads as it lands, but for one whose edge has its place
        width = length = b.cut ? b.size : b.size * (0.55f + 0.45f * Smooth(0.0f, 7.0f, b.age));
        alpha = Smooth(0.0f, 2.0f, b.age) * (1.0f - Smooth(b.life - kLeaves, b.life, b.age)) * 0.96f;
        // and stays over the surface at a distance, where depths run together
        at = at + (G<Vec>(view + kViewPosition) - at) * 0.008f;
        break;
    }
    }
    if (!texture || alpha < 0.004f) return;
    static const uint32_t matrix = mem::AllocSystem(0x40);
    G<Vec>(matrix) = across * width;
    G<Vec>(matrix + 0x10) = along * length;
    G<Vec>(matrix + 0x20) = forward * width;
    G<Vec>(matrix + 0x30) = at;

    // how bright the room is, not its tint: a blue night would leave the red black
    float light = float(G<uint8_t>(object + kLight) + G<uint8_t>(object + kLight + 1) + G<uint8_t>(object + kLight + 2));
    Vec lit = kRed * (std::max(light / (3.0f * 255.0f), kLeastLight) * b.shade);
    kernel::CallGuest(ctx, kSetColour,
                      {uint32_t(alpha * 255.0f), uint32_t(lit.x), uint32_t(lit.y), uint32_t(lit.z)});

    uint32_t blend = R32(kBlendSet), alpha_ref = R32(kAlphaRefSet);
    kernel::CallGuest(ctx, kSetBlend, {kBlendOver});
    kernel::CallGuest(ctx, kSetAlphaRef, {kLowAlphaRef});
    g_drawing = {.texture = texture};
    kernel::CallGuest(ctx, kDrawMesh, {R32(object + kMesh), matrix, R32(object + kMeshArgument)});
    Drawing asked = g_drawing;
    g_drawing = {};
    // the next draws find what this mesh's material would have left
    kernel::CallGuest(ctx, kSetBlend, {asked.blend != kNone ? asked.blend : blend});
    kernel::CallGuest(ctx, kSetAlphaRef, {asked.alpha_ref != kNone ? asked.alpha_ref : alpha_ref});
    kernel::W32(kTextureSet, kNone);
}

// a level's start, a restart too, frees the last one's particles
void ForgetLastLevel() {
    uint32_t level = game::LevelStarts();
    if (level != g_level) {
        g_blood.clear();
        g_splats.clear();
        g_throws.clear();
    }
    g_level = level;
}

void ThrowDown(uint32_t room, Vec from, float size) {
    g_throws.push_back({room, from, from - Vec{0.0f, 2.6f, 0.0f}, size, 4.0f, g_of});
}

}  // namespace

void game::SprayBlood(X86Context& ctx, uint32_t room, const Wound& wound, uint32_t of) {
    constexpr size_t kPlenty = 110;  // in the air at once: a shotgun's pellets share them
    constexpr size_t kThrowsAtOnce = 5;
    if (!room) return;
    ForgetLastLevel();
    g_of = of;
    // Hits that follow one another at once on the same one share a spray: a burst of fire, or a shotgun's pellets, drew
    // as many over one another, a tangle of streaks every way. The rest of them add drops and stains.
    constexpr float kApart = 9.0f;  // of the spray's 14 to 16 frames
    const bool sprays = !of || std::ranges::none_of(g_blood, [&](const auto& each) {
        const Blood& b = each.second;
        return b.of == of && (b.kind == Kind::kBurst || b.kind == Kind::kJet) && b.age < kApart;
    });
    auto vec = [](const float v[3]) { return Vec{v[0], v[1], v[2]}; };
    Vec at = vec(wound.at), shot = Unit(vec(wound.shot));
    // back the way the shot came, leaning a little to where the skin faces: along the skin's own way, a shot into the
    // side of a head sprayed across the shooter's view
    constexpr float kLean = 0.3f;
    Vec out = Unit(vec(wound.normal) * kLean - shot);
    bool crowded = g_blood.size() - std::min(g_splats.size(), g_blood.size()) > kPlenty;
    int share = crowded || !sprays ? 3 : 1;
    bool land = g_throws.size() < kThrowsAtOnce;
    if (wound.body) {
        if (sprays) SpawnSpray(ctx, room, at, out, Between(0.17f, 0.23f), 15.0f);
        SpawnDrops(ctx, room, at, out, 14 / share, 0.8f, 3.4f, 0.45f, 0.8f);
        if (land) {
            Vec beside = Unit(Vec{out.x + Signed() * 0.6f, 0.0f, out.z + Signed() * 0.6f});
            ThrowDown(room, at + beside * Between(0.22f, 0.5f) + Vec{0.0f, 0.15f, 0.0f}, Between(0.13f, 0.24f));
        }
        return;
    }
    if (sprays) SpawnSpray(ctx, room, at, out, Between(0.17f, 0.23f), 14.0f);
    SpawnDrops(ctx, room, at, out, 12 / share, 1.0f, 4.5f, 0.5f, 1.0f);
    Vec exit = wound.through ? vec(wound.exit) : at + shot * 0.25f;
    if (sprays) SpawnSpray(ctx, room, exit, shot, Between(0.2f, 0.29f), 16.0f);
    SpawnDrops(ctx, room, exit, shot, 14 / share, 2.5f, 8.0f, 0.28f, 1.0f);
    if (!land) return;
    // what left by the far side reaches a wall near enough, and the floor on its way
    constexpr float kWallReach = 3.2f;
    Vec wide = Unit(shot + Vec{Signed() * 0.12f, Signed() * 0.1f - 0.06f, Signed() * 0.12f});
    g_throws.push_back({room, exit, exit + wide * kWallReach, Between(0.22f, 0.4f), 9.0f, g_of});
    Vec level = Unit(Vec{shot.x, 0.0f, shot.z});
    ThrowDown(room, exit + level * Between(0.15f, 0.9f), Between(0.16f, 0.32f));
    if (Unit() < 0.5f) ThrowDown(room, at + out * Between(0.1f, 0.35f), Between(0.07f, 0.14f));
}

void game::SlashBlood(X86Context& ctx, uint32_t room, const float at_[3], const float normal[3], const float sweep[3],
                      uint32_t of) {
    constexpr size_t kPlenty = 110, kThrowsAtOnce = 5;
    constexpr int kAlong = 6;           // places along the cut the blood comes from, one after another
    constexpr float kHalf = 0.13f;      // of the cut's length, either side of where the blade met the body
    constexpr float kSweepTime = 4.0f;  // sixtieths from the first place to the last, as the edge goes through
    if (!room) return;
    ForgetLastLevel();
    g_of = of;
    const Vec at{at_[0], at_[1], at_[2]}, out = Unit(Vec{normal[0], normal[1], normal[2]});
    // the striker's swing as it is in the world: the blood goes on the way the edge went, a little off the skin
    Vec along = Unit(Vec{sweep[0], sweep[1], sweep[2]});
    if (!(Dot(along, along) > 0.5f)) along = out;
    const Vec flung = Unit(along + out * 0.35f);
    const bool crowded = g_blood.size() - std::min(g_splats.size(), g_blood.size()) > kPlenty;
    const int share = crowded ? 3 : 1;
    // the edge opens the cut from its start to its end: each place sprays and throws drops as the blade passes it,
    // fastest and most where it went deepest, in the middle
    for (int k = 0; k < kAlong; k++) {
        const float t = float(k) / float(kAlong - 1), from_middle = std::abs(t * 2 - 1);
        const Vec place = at + along * (kHalf * (t * 2 - 1)) + out * 0.02f;
        const float delay = kSweepTime * t, strength = 1.0f - 0.5f * from_middle;
        if (k % 2 == 0) SpawnSpray(ctx, room, place, flung, Between(0.1f, 0.15f) * strength + 0.04f, 11.0f, delay);
        SpawnDrops(ctx, room, place, flung, std::max(1, int(6 * strength) / share), 1.8f * strength + 0.6f,
                   5.5f * strength + 1.0f, 0.28f, 0.5f, delay);
    }
    // a burst out of the deepest part, and a few drops that run down from it
    SpawnSpray(ctx, room, at + out * 0.02f, out, Between(0.1f, 0.13f), 9.0f, kSweepTime * 0.5f);
    SpawnDrops(ctx, room, at, Unit(out - Vec{0.0f, 0.6f, 0.0f}), 6 / share, 0.4f, 1.2f, 0.4f, 0.0f, kSweepTime);
    if (g_throws.size() >= kThrowsAtOnce) return;
    // what is flung lands: on a wall near enough the way the blade went, on the floor along its way and under the cut
    constexpr float kWallReach = 2.4f;
    const Vec wide = Unit(flung + Vec{Signed() * 0.12f, Signed() * 0.1f - 0.1f, Signed() * 0.12f});
    g_throws.push_back({room, at, at + wide * kWallReach, Between(0.16f, 0.26f), 8.0f, g_of});
    const Vec level = Unit(Vec{flung.x, 0.0f, flung.z});
    ThrowDown(room, at + level * Between(0.4f, 0.9f), Between(0.12f, 0.2f));
    ThrowDown(room, at + level * Between(0.9f, 1.5f), Between(0.08f, 0.14f));
    ThrowDown(room, at + out * Between(0.05f, 0.2f), Between(0.07f, 0.12f));
}

void game::StrikeBlood(X86Context& ctx, uint32_t room, const float at_[3], const float eye_[3], const float sweep[3],
                       uint32_t of) {
    constexpr float kLife = 27.0f;   // sixtieths: the bursts open and fade over some 0.45 s
    constexpr float kFront = 0.05f;  // m: before the skin, towards the eye, so the body never hides it
    if (!room) return;
    ForgetLastLevel();
    g_of = of;
    const Vec eye{eye_[0], eye_[1], eye_[2]};
    const Vec toward = Unit(eye - Vec{at_[0], at_[1], at_[2]});
    const Vec at = Vec{at_[0], at_[1], at_[2]} + toward * kFront;
    Vec along = Unit(Vec{sweep[0], sweep[1], sweep[2]});
    if (!(Dot(along, along) > 0.5f)) along = Vec{0.0f, -1.0f, 0.0f};
    along = Unit(along - toward * Dot(along, toward));  // across the striker's view
    // a burst at the eye, then jets on either side of it along the swing and up out of the cut
    SpawnSpray(ctx, room, at, toward, Between(0.26f, 0.32f), kLife);
    SpawnSpray(ctx, room, at + along * 0.04f, Unit(along + toward * 0.25f), Between(0.3f, 0.36f), kLife - 3.0f, 1.0f);
    SpawnSpray(ctx, room, at - along * 0.03f, Unit(along * -0.6f + toward * 0.4f + Vec{0.0f, 0.5f, 0.0f}),
               Between(0.22f, 0.28f), kLife - 6.0f, 2.0f);
    SpawnSpray(ctx, room, at, Unit(toward * 0.5f + Vec{0.0f, 0.8f, 0.0f}), Between(0.2f, 0.25f), kLife - 4.0f, 3.0f);
    // drops: thick, flung along the swing and at the eye, then falling
    SpawnDrops(ctx, room, at, Unit(along + toward * 0.3f), 16, 1.6f, 5.0f, 0.35f, 1.0f, 0.0f, 2.4f, 1.3f);
    SpawnDrops(ctx, room, at, Unit(toward + along * 0.2f), 10, 1.0f, 3.2f, 0.45f, 1.4f, 1.0f, 2.2f, 1.3f);
    SpawnDrops(ctx, room, at, Unit(along * -0.5f + Vec{0.0f, 0.6f, 0.0f}), 8, 1.2f, 3.0f, 0.4f, 0.8f, 2.0f, 2.0f, 1.3f);
}

void game::ClearBlood(uint32_t of) {
    std::erase_if(g_throws, [of](const Throw& t) { return t.of == of; });
    std::erase_if(g_splats, [of](uint32_t splat) {
        auto it = g_blood.find(splat);
        if (it == g_blood.end() || it->second.of != of) return false;
        Leave(splat);
        return true;
    });
}

void game::ClearAllBlood() {
    g_throws.clear();
    for (uint32_t splat : g_splats) Leave(splat);
    g_splats.clear();
}

void game::MoveBlood(uint32_t from, uint32_t to) {
    for (Throw& t : g_throws) {
        if (t.of == from) t.of = to;
    }
    for (auto& [particle, blood] : g_blood) {
        if (blood.of == from) blood.of = to;
    }
}

void game::PrepareBlood() { TexturesToCome(); }

bool game::BloodReady() { return Ready(); }

const game::Picture& game::SplatPicture(int which) { return TheTextures().splat_pictures[size_t(which)]; }

const game::Picture& game::StainPicture(int which) { return TheTextures().stain_pictures[size_t(which)]; }

void game::DrawStains(X86Context& ctx, const std::vector<std::vector<StainDraw>>& groups,
                      const std::function<void()>& draw) {
    uint32_t blend = R32(kBlendSet), alpha_ref = R32(kAlphaRefSet);
    kernel::CallGuest(ctx, kSetBlend, {kBlendOver});
    kernel::CallGuest(ctx, kSetAlphaRef, {kLowAlphaRef});
    g_drawing = {.groups = &groups};
    draw();
    g_drawing = {};
    kernel::CallGuest(ctx, kSetBlend, {blend});
    kernel::CallGuest(ctx, kSetAlphaRef, {alpha_ref});
    kernel::W32(kTextureSet, kNone);
}

void game::UpdateBlood(X86Context& ctx) {
    ForgetLastLevel();
    if (!Opt().blood) {  // turned off: what is there goes too
        for (auto& [particle, blood] : g_blood) blood.life = blood.age = 1.0f;
        g_splats.clear();
        g_throws.clear();
        ForgetAllStains();
        return;
    }
    if (!Ready()) return;  // the splats wait for their pictures
    UpdateStains(ctx);
    if (g_throws.empty()) return;
    // each takes a dozen rays or more, and a shotgun throws dozens: a few a frame, the rest wait for the next
    constexpr size_t kMostAFrame = 3, kMostWaiting = 60;
    std::vector<Throw> throws = std::move(g_throws);
    g_throws.clear();
    if (throws.size() > kMostWaiting) throws.erase(throws.begin(), throws.end() - std::ptrdiff_t(kMostWaiting));
    size_t done = 0;
    while (done < std::min(throws.size(), kMostAFrame))
        if (SpawnSplat(ctx, throws[done++])) break;
    g_throws.insert(g_throws.begin(), throws.begin() + std::ptrdiff_t(done), throws.end());
}

// makes a particle: whatever was at its address is gone
X86_EXTERN_FUNC(__imp__sub_000CD140);
X86_FUNC(sub_000CD140) {
    TexturesToCome();
    bool hidden = game::TakeSprite(ctx);
    hidden = game::SmokeVolume(ctx) || hidden;
    __imp__sub_000CD140(ctx, base);
    if (hidden) game::HideSprite(ctx.eax);
    game::ForgetCloud(ctx.eax);
    if (!g_blood.empty() && g_blood.erase(ctx.eax)) std::erase(g_splats, ctx.eax);
}

// a particle's update, cdecl (object)
X86_EXTERN_FUNC(__imp__sub_000CD560);
X86_FUNC(sub_000CD560) {
    uint32_t object = R32(ctx.esp + 4);
    game::SlowCloud(object);
    __imp__sub_000CD560(ctx, base);
    auto it = g_blood.find(object);
    if (it == g_blood.end()) return;
    Blood& b = it->second;
    float dt = G<float>(game::kFrameTime);
    b.age += G<float>(game::kStepScale);
    if (b.kind == Kind::kSplat && b.age < b.life) return;
    if (b.age < 0.0f) return;  // not there yet: it waits where it is to come
    if (b.age >= b.life) {
        G<uint32_t>(object + kFlags) |= kHidden;
        G<uint8_t>(object + kState) |= kRemove;
        g_blood.erase(it);
        return;
    }
    b.velocity = b.velocity * std::exp(-b.drag * dt);
    b.velocity.y -= b.gravity * dt;
    G<Vec>(object + kPosition) = G<Vec>(object + kPosition) + b.velocity * dt;
}

bool game::DrawBloodParticle(X86Context& ctx, uint32_t object, uint32_t view) {
    if (g_blood.empty()) return false;
    auto it = g_blood.find(object);
    if (it == g_blood.end() || G<uint8_t>(object + kType) != kParticle) return false;
    // a player's own spray would be in their eyes
    const Blood& b = it->second;
    if (b.kind != Kind::kSplat && b.of && b.of == R32(view + kViewObject)) return true;
    DrawBlood(ctx, object, view, b);
    return true;
}

X86_EXTERN_FUNC(__imp__sub_000E4950);
X86_FUNC(sub_000E4950) {
    game::SeeTexture(R32(ctx.esp + 4));
    __imp__sub_000E4950(ctx, base);
    if (g_drawing.texture) kernel::CallGuest(ctx, kDeviceSetTexture, {0, g_drawing.texture});
}

X86_EXTERN_FUNC(__imp__sub_000E5060);
X86_FUNC(sub_000E5060) {
    if (g_drawing.On()) {
        g_drawing.blend = R32(ctx.esp + 4);
        kernel::Return(ctx, ctx.eax, 0);
        return;
    }
    __imp__sub_000E5060(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_000E5650);
X86_FUNC(sub_000E5650) {
    if (g_drawing.On()) {
        g_drawing.alpha_ref = R32(ctx.esp + 4);
        kernel::Return(ctx, ctx.eax, 0);
        return;
    }
    kernel::W32(ctx.esp + 4, game::AlphaReference(R32(ctx.esp + 4)));
    __imp__sub_000E5650(ctx, base);
}

// draws a group's triangles, a strip, cdecl (first of the mesh's indices, triangles)
X86_EXTERN_FUNC(__imp__sub_000E4B80);
X86_FUNC(sub_000E4B80) {
    if (!g_drawing.groups) {
        const uint32_t first = R32(ctx.esp + 4), triangles = R32(ctx.esp + 8);
        if (game::ControlRoomLeavesOut(first, triangles) || game::CountdownLeavesOut(first, triangles)) {
            kernel::Return(ctx, ctx.eax, 0);
            return;
        }
        __imp__sub_000E4B80(ctx, base);
        return;
    }
    uint32_t eax = ctx.eax;
    uint32_t group = g_drawing.group++;
    const auto* groups = g_drawing.groups;
    if (group < groups->size()) {
        for (const game::StainDraw& stain : (*groups)[group]) {
            kernel::CallGuest(ctx, kSetSecondTexture, {0, 0});  // a shine would go over the stain twice
            kernel::CallGuest(ctx, kDeviceSetTexture, {0, stain.texture});
            g_drawing.groups = nullptr;
            kernel::CallGuest(ctx, kDrawStrip, {(stain.indices - R32(kMeshIndices)) >> 1, stain.count - 2});
            g_drawing.groups = groups;
        }
    }
    kernel::Return(ctx, eax, 0);
}

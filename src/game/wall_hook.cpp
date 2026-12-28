#include "game/wall_hook.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "common/save_keep.h"
#include "game/fpsfixes/step.h"
#include "game/level_chunks.h"
#include "xdk/hle.h"

namespace game {
namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kLevel = 0x1F6588, kMultiplayer = 0x260018;
constexpr uint32_t kBondPlace = 0x24;
constexpr uint32_t kPartyOver = 0x1DF180;  // byte: from then on Bond can jump and has his weapons
constexpr uint32_t kName = 0x7A11F002;  // the model's, which the thing calls it by (level_additions.cpp has the ones before)

// the wall's face is at x 92.72; the beam under it runs along x, z -87.60 to -87.26, its top at y 52.50
constexpr float kWall = 92.72f, kOut = 0.30f;
constexpr float kHook[3] = {kWall + kOut, 54.25f, -87.43f};
constexpr float kOnBeam[3] = {94.10f, 54.05f, -87.43f};  // Bond's middle, 1.5 m over his feet

// ---- the ring

struct Vertex { float at[3], normal[3], u, v; };
struct Shape {
    std::vector<Vertex> vertices;
    std::vector<uint16_t> triangles;

    // rows of points, each row one more than its sides so that the picture goes round
    void Rows(size_t first, int rows, int sides) {
        for (int r = 0; r + 1 < rows; r++)
            for (int s = 0; s < sides; s++) {
                const uint16_t a = uint16_t(first + size_t(r * (sides + 1) + s)), b = uint16_t(a + sides + 1);
                triangles.insert(triangles.end(), {a, b, uint16_t(a + 1), uint16_t(a + 1), b, uint16_t(b + 1)});
            }
    }
    void Add(const float at[3], const float normal[3], float round) {
        // the level's brass is a strip from light to dark: it goes by which way the metal faces, as light from above
        Vertex v{{at[0], at[1], at[2]}, {normal[0], normal[1], normal[2]}, 0.30f + 0.31f * (1 - normal[1]), round};
        vertices.push_back(v);
    }
};

constexpr float kTurn = 6.2831853f;

Shape Ring() {
    Shape shape;
    // the plate, the arm and the knob at its end, turned on a lathe: out from the wall, and how thick there
    constexpr float kTurned[][2] = {{0.000f, 0.190f}, {0.014f, 0.190f}, {0.026f, 0.178f}, {0.028f, 0.158f}, {0.040f, 0.150f},
                                    {0.052f, 0.136f}, {0.054f, 0.106f}, {0.070f, 0.092f}, {0.084f, 0.064f}, {0.092f, 0.040f},
                                    {0.112f, 0.032f}, {0.124f, 0.044f}, {0.136f, 0.044f}, {0.148f, 0.030f}, {0.220f, 0.028f},
                                    {0.232f, 0.044f}, {0.256f, 0.056f}, {0.282f, 0.050f}, {0.300f, 0.030f}, {0.306f, 0.000f}};
    constexpr int kRows = int(std::size(kTurned)), kSides = 24;
    for (int r = 0; r < kRows; r++) {
        const float* before = kTurned[(std::max)(r - 1, 0)];
        const float* after = kTurned[(std::min)(r + 1, kRows - 1)];
        const float along = after[0] - before[0], thick = after[1] - before[1], length = std::hypot(along, thick);
        for (int s = 0; s <= kSides; s++) {
            const float a = kTurn * float(s) / kSides, y = std::cos(a), z = std::sin(a);
            const float at[3] = {kTurned[r][0] - kOut, kTurned[r][1] * y, kTurned[r][1] * z};
            const float normal[3] = {-thick / length, along / length * y, along / length * z};
            shape.Add(at, normal, 2.0f * float(s) / kSides);
        }
    }
    shape.Rows(0, kRows, kSides);
    // the ring that hangs from the arm, its foot a little out from the wall
    constexpr float kAcross = 0.125f, kThick = 0.017f, kLean = 0.35f, kFrom = 0.184f - kOut;
    constexpr int kAround = 32, kSection = 10;
    const size_t first = shape.vertices.size();
    for (int r = 0; r <= kAround; r++) {
        const float a = kTurn * float(r) / kAround;
        const float way[3] = {-std::cos(a) * std::sin(kLean), std::cos(a) * std::cos(kLean), std::sin(a)};
        const float flat[3] = {std::cos(kLean), std::sin(kLean), 0};
        for (int s = 0; s <= kSection; s++) {
            const float b = kTurn * float(s) / kSection;
            float at[3], normal[3];
            for (int i = 0; i < 3; i++) {
                normal[i] = std::cos(b) * way[i] + std::sin(b) * flat[i];
                at[i] = way[i] * kAcross + normal[i] * kThick;
            }
            at[0] += kFrom + kAcross * std::sin(kLean);
            at[1] -= 0.028f + kAcross * std::cos(kLean) - 2 * kThick;
            shape.Add(at, normal, 4.0f * float(r) / kAround);
        }
    }
    shape.Rows(first, kAround + 1, kSection);
    return shape;
}

uint32_t Packed(const float n[3]) {
    auto part = [](float v, int bits) { return uint32_t(std::lround(v * float((1 << (bits - 1)) - 1))) & ((1u << bits) - 1); };
    return part(n[0], 11) | part(n[1], 11) << 11 | part(n[2], 10) << 22;
}

// the light the level's artists would have painted on it: the wall there is nearly black, the hall's lamps are ahead of it
uint32_t Light(const float n[3]) {
    constexpr float kBlue = 13, kGreen = 18, kRed = 27;
    const float lit = 0.75f + 0.45f * n[0] + 0.25f * n[1];
    auto part = [&](float v) { return uint32_t(std::clamp(v * lit, 4.0f, 255.0f)); };
    return part(kBlue) | part(kGreen) << 8 | part(kRed) << 16 | 0xFF000000u;
}

struct Pull { float from[3]; float seconds, whole; };
Pull g_pull = {};
save::Keep g_keep{g_pull};

float Far(const float* a, const float* b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}
float Smooth(float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3 - 2 * t); }
bool Here() { return R32(kLevel) == kWallHookLevel && !R32(kMultiplayer); }
bool Open() { return Here() && G<uint8_t>(kPartyOver); }

// Until the party is over the ring is a part of the wall like any other: the hook does not hold and no marks show it.
void OpenWithTheParty(X86Context& ctx) {
    constexpr uint32_t kFirstObject = 0x2CFC0, kNext = 0x14, kPlace = 0x24, kKind = 0xDB, kMost = 8192;
    constexpr uint8_t kPoint = 0x51, kScenery = 0;
    constexpr float kSame = 0.1f;
    constexpr uint32_t kEvery = 8;
    static uint32_t frames = 0;
    if (frames++ % kEvery) return;
    const uint8_t from = Open() ? kScenery : kPoint, to = Open() ? kPoint : kScenery;
    const X86Context before = ctx;
    uint32_t object = kernel::CallGuest(ctx, kFirstObject, {});
    ctx = before;
    for (uint32_t n = 0; object && n < kMost; object = R32(object + kNext), n++)
        if (G<uint8_t>(object + kKind) == from && Far(&G<float>(object + kPlace), kHook) < kSame) G<uint8_t>(object + kKind) = to;
}

}  // namespace

std::vector<uint8_t> WallHookModel() {
    using namespace chunks;
    constexpr uint32_t kMeshMagic = 0x0645584B, kGrapplePoint = 0x3A, kMeshData = 0x60;
    constexpr uint16_t kBrass = 63, kNoPicture = 0xFFFF, kSolidPart = 0x1E0, kObjectPart = 0x7B;  // METALTHIN_brassB
    constexpr uint32_t kHolds = 0x4000;  // as the game's grapple points have it
    const Shape shape = Ring();
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    for (const Vertex& v : shape.vertices)
        for (int i = 0; i < 3; i++) lo[i] = (std::min)(lo[i], v.at[i]), hi[i] = (std::max)(hi[i], v.at[i]);

    std::vector<uint8_t> out;
    Collision(out, lo, hi, kMetal);

    const size_t start = out.size();
    // each triangle both ways round, as the pallets of level_additions.cpp
    std::vector<uint16_t> run;
    for (size_t t = 0; t < shape.triangles.size(); t += 3) {
        const uint16_t a = shape.triangles[t], b = shape.triangles[t + 1], c = shape.triangles[t + 2];
        for (int twice = 0; twice < 2; twice++) run.insert(run.end(), {a, a, b, c, c});
    }
    Put32(out, 0);
    Put32(out, kMeshMagic), Put32(out, 0xFFFFFFFF), Put32(out, uint32_t(shape.vertices.size())), Put32(out, uint32_t(run.size() + 2));
    Put32(out, 1), Put32(out, uint32_t(run.size())), Put32(out, uint32_t(shape.vertices.size())), Put32(out, 0);
    Put32(out, kGrapplePoint), Put32(out, 0), Put32(out, 0);
    const char name[32] = "grapple_BrassRing";
    out.insert(out.end(), name, name + 32);
    out.resize(out.size() + (kMeshData - 0x4C), 0);
    for (const Vertex& v : shape.vertices) {
        for (float p : v.at) PutF(out, p);
        Put32(out, Packed(v.normal)), Put32(out, Light(v.normal));
        PutF(out, v.u), PutF(out, v.v);
    }
    out.resize(out.size() + 3, 0);
    Put16(out, run.front());
    for (uint16_t i : run) Put16(out, i);
    Put16(out, run.back());
    out.resize(out.size() + 3, 0);
    Put16(out, kBrass), Put16(out, kNoPicture), Put16(out, uint16_t(run.size())), Put16(out, 0);
    Put16(out, kSolidPart), Put16(out, kObjectPart);
    Chunk(out, start, kMesh);

    const size_t close = out.size();
    Put32(out, 0), Put32(out, kName), Put32(out, kHolds);
    float reach = 0;
    for (int i = 0; i < 3; i++) reach += (hi[i] - lo[i]) * (hi[i] - lo[i]) / 4;
    for (int i = 0; i < 3; i++) PutF(out, (lo[i] + hi[i]) / 2);
    PutF(out, std::sqrt(reach));
    for (float v : lo) PutF(out, v);
    for (float v : hi) PutF(out, v);
    const char own[16] = "grapple_Ring";
    out.insert(out.end(), own, own + 16);
    Chunk(out, close, kClosing);
    return out;
}

std::vector<uint8_t> WallHookRecord(uint32_t level) {
    using namespace chunks;
    std::vector<uint8_t> out;
    if (level != kWallHookLevel) return out;
    constexpr uint16_t kStatue = 93, kNumber = 0x7A13;  // a model of the level's by number; ours is shown, by name
    constexpr uint32_t kGrapplePoint = 0x3A;
    Put16(out, kStatue), Put16(out, kNumber), Put32(out, kName), Put32(out, kGrapplePoint);
    for (float v : kHook) PutF(out, v);
    for (float v : {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f}) PutF(out, v);  // no turn, its own size
    Put32(out, 0), Put32(out, 0), Put32(out, 0);  // no traits
    return out;
}

void GiveGrapple(X86Context& ctx, uint32_t player) {
    constexpr uint32_t kPlayers = 0x1F6654, kController = 0xBC, kSlots = 0x15C, kSlotSize = 12, kSlotHas = 2;
    constexpr uint32_t kFindResource = 0x6B610, kGive = 0xBA5E0, kGrapple = 0x50;
    constexpr uint32_t kNeeds[] = {0x060004A7, 0x060004A6, 0x060004A5};  // held, the shot and its end
    constexpr auto kAgain = std::chrono::seconds(1);
    static std::chrono::steady_clock::time_point tried;
    if (!player || !Here() || R32(kPlayers) != player) return;
    OpenWithTheParty(ctx);
    if (!Open()) return;
    const uint32_t controller = R32(player + kController);
    if (!controller || G<uint8_t>(controller + kSlots + kGrapple * kSlotSize + kSlotHas)) return;
    const auto now = std::chrono::steady_clock::now();
    if (now - tried < kAgain) return;
    tried = now;
    const X86Context before = ctx;
    bool here = true;
    for (uint32_t part : kNeeds) here = here && kernel::CallGuest(ctx, kFindResource, {part});
    if (here) kernel::CallGuest(ctx, kGive, {controller, kGrapple, 1});
    ctx = before;
}

bool NearWallHook(uint32_t player) {
    constexpr float kReach = 30.0f;
    return player && Open() && Far(&G<float>(player + kBondPlace), kHook) < kReach;
}

bool OnWallHook(uint32_t grapple) {
    constexpr float kNear = 0.8f;
    return grapple && Here() && Far(&G<float>(grapple), kHook) < kNear;
}

bool PullOntoBeam(uint32_t player, uint32_t grapple) {
    constexpr uint32_t kState = 0x18, kTime = 0x1A;  // of the grapple: 4 lets go; frames until the ground ends the pull
    constexpr float kFrom = 6.5f, kPace = 8.0f, kShortest = 0.55f, kLongest = 0.95f, kOver = 0.25f;
    if (!OnWallHook(grapple)) return g_pull = {}, false;
    float* at = &G<float>(player + kBondPlace);
    if (g_pull.whole <= 0) {
        const float left = Far(at, kOnBeam);
        if (left > kFrom) return false;  // the game's own pull that far
        std::copy(at, at + 3, g_pull.from);
        g_pull.seconds = 0, g_pull.whole = std::clamp(left / kPace, kShortest, kLongest);
    }
    g_pull.seconds += G<float>(kStepScale) / 60.0f;
    const float t = g_pull.seconds / g_pull.whole;
    // up first, past the beam's side, then over it and down onto it
    const float aside = Smooth((t - 0.2f) / 0.8f), top = kOnBeam[1] + kOver;
    at[0] = g_pull.from[0] + (kOnBeam[0] - g_pull.from[0]) * aside;
    at[2] = g_pull.from[2] + (kOnBeam[2] - g_pull.from[2]) * aside;
    at[1] = g_pull.from[1] + (top - g_pull.from[1]) * Smooth(t / 0.65f) - kOver * Smooth((t - 0.7f) / 0.3f);
    G<uint16_t>(grapple + kTime) = 2;
    if (t >= 1) G<uint16_t>(grapple + kState) = 4, g_pull = {};
    return true;
}

}  // namespace game

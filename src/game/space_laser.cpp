#include "game/space_laser.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iterator>
#include <utility>
#include <vector>

#include "common/options.h"
#include "game/broken_draws.h"
#include "game/gadget_body.h"
#include "game/scene_pass.h"
#include "kernel/memory.h"

namespace {

using bones::V;
using kernel::G;
using kernel::R32;

constexpr uint32_t kLevel = 0x1F658C, kEquinox = 0x0700001B, kItemMesh = 4, kVertexCount = 0x08;
constexpr uint32_t kDrawMesh = 0xDDE50;  // cdecl (item, matrix, 0)

constexpr uint32_t kMagic = 0x31424C53;  // "SLB1"
constexpr game::GadgetBody::Part kParts[] = {{}, {}};
enum : size_t { kBeam, kFlare };
game::GadgetBody g_light("space laser", L"space_laser.pcg", kMagic, nullptr, kParts);

struct Laser {
    const char* mesh;
    V from, to;
};
constexpr uint32_t kVertices = 160;
constexpr Laser kLasers[] = {{"BigLaserBeamMain", {8.50f, 9.52f, -0.07f}, {81.36f, 9.52f, -0.10f}},
                             {"BigLaserBeamHURT", {8.50f, 9.52f, -0.07f}, {81.36f, 9.52f, -0.10f}},
                             {"BigLaserBeamLeft", {57.01f, 29.33f, -37.93f}, {81.45f, 9.63f, 0.26f}},
                             {"BigLaserBeamRight", {57.01f, 29.33f, 37.93f}, {81.45f, 9.63f, -0.26f}}};

// one of the beam's ribbons: rows of its picture, how far it goes to either side, how long its picture is and how fast it
// runs along, and its light
struct Ribbon {
    float top, foot, half, length, speed;
    uint32_t colour;
};
constexpr Ribbon kRibbons[] = {{0, 0.25f, 3.4f, 60, 0, 0xFF808080},
                               {0.25f, 0.5f, 0.72f, 26, 38, 0xFF808080},
                               {0.5f, 1, 0.62f, 17, 26, 0xFF909090},
                               {1, 0.5f, 0.86f, 30, 70, 0xFF606060}};
constexpr float kStart = 3.2f, kEnd = 4.2f;  // the lights at its ends, metres to either side

// the camera, as something drawn with a matrix has it
V EyeIn(uint32_t matrix) {
    V eye{};
    for (uint32_t row = 0; row < 3; row++) {  // the camera's rows are the world's as it sees it
        const auto at = [&](uint32_t i) { return G<float>(game::kCamera + (row * 4 + i) * 4); };
        eye = eye - V{at(0), at(1), at(2)} * at(3);
    }
    if (!matrix) return eye;
    const auto row = [&](uint32_t r) { return V{G<float>(matrix + r * 16), G<float>(matrix + r * 16 + 4), G<float>(matrix + r * 16 + 8)}; };
    const V d = eye - row(3);
    const auto on = [&](V r) { return bones::Dot(d, r) / std::max(bones::Dot(r, r), 1e-9f); };
    return {on(row(0)), on(row(1)), on(row(2))};
}

uint32_t Bright(uint32_t colour, float k) {
    uint32_t out = colour & 0xFF000000;
    for (int i = 0; i < 24; i += 8) out |= uint32_t(std::min(float(colour >> i & 0xFF) * k, 255.0f)) << i;
    return out;
}

void Quad(game::BrokenLayer& to, V middle_a, V middle_b, V side, float u0, float u1, float v0, float v1, uint32_t colour) {
    // lower left, upper left, lower right, upper right
    to.vertices.insert(to.vertices.end(), {{middle_a - side, 0, colour, u0, v1}, {middle_a + side, 0, colour, u0, v0}, {middle_b - side, 0, colour, u1, v1}, {middle_b + side, 0, colour, u1, v0}});
}

const Laser* LaserOf(uint32_t item) {
    if (R32(kLevel) != kEquinox || !item || !game::Opt().space_sky) return nullptr;
    const uint32_t record = game::MeshRecord(R32(item + kItemMesh));
    if (!record || R32(record + kVertexCount) != kVertices) return nullptr;
    for (const Laser& l : kLasers)
        if (game::MeshNamed(record, l.mesh)) return g_light.Here() ? &l : nullptr;
    return nullptr;
}

struct Waiting {
    uint32_t item;
    std::array<uint32_t, 16> matrix;
};
std::vector<Waiting> g_waiting;  // of the view being drawn
bool g_drawing = false;

}  // namespace

bool game::HoldSpaceLaser(uint32_t item, uint32_t matrix) {
    if (g_drawing || !matrix || !LaserOf(item)) return false;
    if (g_waiting.size() >= std::size(kLasers)) g_waiting.clear();  // of a view without that list
    g_waiting.push_back({item, G<std::array<uint32_t, 16>>(matrix)});
    return true;
}

void game::DrawSpaceLasers(X86Context& ctx) {
    if (g_waiting.empty()) return;
    static const uint32_t matrix = mem::AllocSystem(sizeof(Waiting::matrix));
    const X86Context before = ctx;
    g_drawing = true;
    for (const Waiting& w : g_waiting) {
        G<std::array<uint32_t, 16>>(matrix) = w.matrix;
        kernel::CallGuest(ctx, kDrawMesh, {w.item, matrix, 0});
        ctx = before;
    }
    g_drawing = false;
    g_waiting.clear();
}

std::span<const uint32_t> game::SpaceLaser(X86Context& ctx, uint32_t item, uint32_t matrix) {
    const Laser* laser = g_drawing ? LaserOf(item) : nullptr;
    if (!laser) return {};
    const uint32_t record = MeshRecord(R32(item + kItemMesh));

    using Clock = std::chrono::steady_clock;
    static const Clock::time_point start = Clock::now();
    const double time = std::chrono::duration<double>(Clock::now() - start).count();
    const float shake = float(1 + 0.05 * std::sin(time * 31) + 0.04 * std::sin(time * 47.3 + 1));

    const V eye = EyeIn(matrix), all = laser->to - laser->from, along = bones::Unit(all);
    const float length = bones::Length(all);
    V side = bones::Cross(eye - laser->from, along);
    side = bones::Length(side) > 1e-3f ? bones::Unit(side) : bones::Unit(bones::Cross(along, V{0, 1, 0}));
    BrokenLayer beam;
    for (const Ribbon& r : kRibbons) {
        const float u = -float(std::fmod(time * r.speed / r.length, 1.0));
        Quad(beam, laser->from, laser->to, side * r.half, u, u + length / r.length, r.top, r.foot, Bright(r.colour, shake));
    }
    BrokenLayer ends;
    for (const auto& [at, half] : {std::pair{laser->from, kStart}, std::pair{laser->to, kEnd}}) {
        const V out = bones::Unit(eye - at), across = bones::Unit(bones::Cross(V{0, 1, 0}, out)), up = bones::Cross(out, across);
        const V middle = at + out * 1.2f;
        Quad(ends, middle - across * half, middle + across * half, up * half, 0, 1, 0, 1, Bright(0xFF808080, shake));
    }
    static uint32_t draws[2];
    size_t count = 0;
    StartBroken(record);
    if (const uint32_t ours = BrokenRecord(ctx, beam, Blend::Added, g_light.PictureSlot(ctx, kBeam), count)) draws[count++] = ours;
    if (const uint32_t ours = BrokenRecord(ctx, ends, Blend::Added, g_light.PictureSlot(ctx, kFlare), count)) draws[count++] = ours;
    return {draws, count};
}

void game::FreeSpaceLaser(X86Context& ctx) { g_waiting.clear(), g_light.Free(ctx); }
void game::ForgetSpaceLaserBuffers() { g_light.ForgetBuffers(); }

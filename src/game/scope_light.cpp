// The light on a scope's glass: the lamps of the map round the player, the nearer and the farther reaching the more,
// and over them the sky's, from one way over the whole map. The gleams go round the rim as the player turns under it.
#include "game/scope_light.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;
using Clock = std::chrono::steady_clock;
using Vec = std::array<float, 3>;

constexpr uint32_t kPlayers = 4;
constexpr uint32_t kViews = 0x1F661C;
constexpr uint32_t kViewAt = 0xB8, kViewMatrix = 0x144;  // a column each of the view's left, up and ahead in the world
constexpr float kPi = 3.1415927f;

// the game's lights, a list
constexpr uint32_t kLights = 0x21570C;
constexpr uint32_t kNextLight = 0x04, kLightAt = 0x08, kLightFrames = 0x14;  // with frames left it passes
constexpr uint32_t kLightReach = 0x30, kLightPower = 0x34, kLightColour = 0x38, kLightKind = 0x3B, kLightOn = 0x3C;
constexpr uint32_t kOwnerOnly = 2;
constexpr int kMostListed = 256;

constexpr Vec kSky = {0.50f, 0.57f, 0.65f};  // from the side the snow's glints are lit from too, but lower
constexpr float kSkyPower = 0.3f;

struct Light {
    Vec way{};  // to it, in the world, as long as it is strong
    Clock::time_point last;
};
std::array<Light, kPlayers> g_lights;

float Dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

Vec Read(uint32_t at, uint32_t apart) { return {G<float>(at), G<float>(at + apart), G<float>(at + 2 * apart)}; }

Vec LightAt(const Vec& eye) {
    constexpr float kOwnFlash = 2.5f;  // meters: the player's own shots light nearer than that
    constexpr float kBeyond = 5;       // reaches, as far as a lamp is seen in the glass
    Vec sum;
    for (size_t i = 0; i < 3; i++) sum[i] = kSky[i] * kSkyPower;
    uint32_t light = R32(kLights);
    for (int n = 0; light && n < kMostListed; n++, light = R32(light + kNextLight)) {
        float reach = G<float>(light + kLightReach);
        if (!G<uint8_t>(light + kLightOn) || G<uint8_t>(light + kLightKind) == kOwnerOnly || reach <= 0) continue;
        Vec way = Read(light + kLightAt, 4);
        for (size_t i = 0; i < 3; i++) way[i] -= eye[i];
        float away = std::sqrt(Dot(way, way)), far = away / reach;
        if (far > kBeyond || away < 0.01f || (kernel::R16(light + kLightFrames) && away < kOwnFlash)) continue;
        float colour = 0;
        for (uint32_t i = 0; i < 3; i++) colour += float(G<uint8_t>(light + kLightColour + i)) / (3 * 255.0f);
        float power = G<float>(light + kLightPower) * colour * (1 - far / kBeyond) / (0.4f + far * far);
        for (size_t i = 0; i < 3; i++) sum[i] += way[i] / away * power;
    }
    return sum;
}

}  // namespace

uint32_t game::ScopeLight(uint32_t player) {
    constexpr float kEase = 0.2f;  // seconds, as one walks from lamp to lamp
    uint32_t view = player < kPlayers ? R32(kViews + player * 4) : 0;
    if (!view) return 0;
    Light& light = g_lights[player];
    Vec now = LightAt(Read(view + kViewAt, 4));
    Clock::time_point time = Clock::now();
    float passed = std::chrono::duration<float>(time - light.last).count();
    float share = passed > 1 ? 1 : 1 - std::exp(-passed / kEase);
    light.last = time;
    for (size_t i = 0; i < 3; i++) light.way[i] += (now[i] - light.way[i]) * share;
    float strong = std::sqrt(Dot(light.way, light.way));
    if (strong < 1e-4f) return 0;
    auto along = [&](uint32_t column) {
        return Dot(light.way, Read(view + kViewMatrix + column * 4, 16)) / strong;
    };
    float right = -along(0), up = along(1), ahead = along(2);
    float turn = std::atan2(-up, right) / (2 * kPi), off = std::acos(std::clamp(ahead, -1.0f, 1.0f)) / kPi;
    uint32_t a = uint32_t(std::lround((turn - std::floor(turn)) * 2048)) & 2047;
    uint32_t b = uint32_t(std::lround(off * 511)), c = uint32_t(std::lround(std::min(0.45f + 0.5f * strong, 1.0f) * 15));
    return a << 13 | b << 4 | c;
}

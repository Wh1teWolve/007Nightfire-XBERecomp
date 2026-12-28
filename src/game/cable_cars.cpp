#include "game/cable_cars.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

#include "common/lan.h"
#include "game/lan_match.h"
#include "game/level_start.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMatch = 0x260018;
constexpr uint32_t kStep = 0x17C100;  // float, this frame's time in 60ths of a second
constexpr double kRate = 60;
// a scene
constexpr uint32_t kFrame = 0x98, kTracks = 0xA0, kTrackSize = 0x28, kTrackCount = 0xAA2, kLength = 0xAA8, kFlags = 0xAAA;
constexpr uint8_t kRuns = 1, kGoesRound = 8;
constexpr uint32_t kTrackObject = 0x10, kTrackKind = 0x24;
constexpr uint8_t kModelTrack = 1;
// an object
constexpr uint32_t kMatrixPlace = 0xA0, kModel = 0xB4;
constexpr uint32_t kModelLow = 0x1C, kModelHigh = 0x28;

constexpr double kApart = 30;       // frames of the scene: from here on it goes there at once
constexpr double kCatchesUp = 0.1;  // of what is left, each frame, below that
constexpr float kMostChange = 0.5f;  // of its speed

struct Car {
    uint32_t object;
    std::array<float, 3> at, speed;
};
std::vector<Car> g_cars;
int64_t g_when = -1;  // the clock when they were there
uint32_t g_level = 0;  // LevelStarts() then: in another they are gone

std::array<float, 3> PlaceOf(uint32_t object) {
    return {G<float>(object + kMatrixPlace), G<float>(object + kMatrixPlace + 4), G<float>(object + kMatrixPlace + 8)};
}

// inside its box, which stands about as the level's axes do; its roof is a thing of its own
bool In(const Car& car, const float* at) {
    constexpr float kFeet = 1.2f, kOver = 2.5f;
    const uint32_t model = R32(car.object + kModel);
    if (!model) return false;
    const std::array<float, 3> place = PlaceOf(car.object);
    float reach = 0;
    for (uint32_t axis : {0u, 8u}) reach = std::max({reach, -G<float>(model + kModelLow + axis), G<float>(model + kModelHigh + axis)});
    const float x = at[0] - place[0], y = at[1] - place[1], z = at[2] - place[2];
    return x * x + z * z < reach * reach && y > G<float>(model + kModelLow + 4) - kFeet && y < G<float>(model + kModelHigh + 4) + kOver;
}

std::vector<uint32_t> CarsOf(uint32_t scene) {
    std::vector<uint32_t> cars;
    for (uint32_t i = 0; i < G<uint16_t>(scene + kTrackCount); i++) {
        const uint32_t track = scene + kTracks + i * kTrackSize, object = R32(track + kTrackObject);
        if (object && G<uint8_t>(track + kTrackKind) == kModelTrack) cars.push_back(object);
    }
    return cars;
}

void Measure(uint32_t scene, bool jumped) {
    const int64_t now = lan::Clock();
    const float seconds = float(now - g_when) / 1000;
    const std::vector<uint32_t> there = CarsOf(scene);
    const bool same = g_level == game::LevelStarts() && std::ranges::equal(there, g_cars, {}, {}, &Car::object);
    if (same && !jumped && seconds < 0.05f && seconds >= 0) return;  // over a few frames: the clock counts in ms
    std::vector<Car> cars;
    for (size_t i = 0; i < there.size(); i++) {
        Car car{there[i], PlaceOf(there[i]), {}};
        if (same && jumped) car.speed = g_cars[i].speed;
        else if (same && seconds > 0 && seconds < 1)
            for (size_t k = 0; k < 3; k++) car.speed[k] = (car.at[k] - g_cars[i].at[k]) / seconds;
        cars.push_back(car);
    }
    g_cars = std::move(cars);
    g_when = now;
    g_level = game::LevelStarts();
}

// The scene steps on to the frame it should be at, in small steps as it does something at some of them. Who stands in a
// car goes with it, as the game moves them by how far it has gone since their last frame.
void Jump(X86Context& ctx, uint32_t scene, double frames, void (*step)(X86Context&, uint8_t*), uint8_t* base) {
    constexpr double kStepOn = 4;
    const float own = G<float>(kStep);
    while (frames > 0 && (G<uint8_t>(scene + kFlags) & kRuns)) {
        G<float>(kStep) = float(std::min(frames, kStepOn));
        frames -= kStepOn;
        const X86Context before = ctx;
        step(ctx, base);
        ctx = before;
        kernel::W32(ctx.esp + 4, scene);  // it counts in its argument's place
    }
    G<float>(kStep) = own;
}

}  // namespace

bool game::KeepCarTime(X86Context& ctx, uint32_t scene, void (*step)(X86Context&, uint8_t*), uint8_t* base) {
    const uint8_t flags = scene ? G<uint8_t>(scene + kFlags) : 0;
    const int64_t length = scene ? G<uint16_t>(scene + kLength) : 0;
    if (!R32(kMatch) || !LanMatchOn() || !(lan::Hosting() || lan::Connected()) || !(flags & kRuns) || !(flags & kGoesRound) || length < 2)
        return false;
    // where it should be at the end of this frame
    const double there = std::fmod(double(lan::Clock()) * kRate / 1000, double(length));
    const float own = G<float>(kStep);
    double left = there - double(G<float>(scene + kFrame)) - double(own);
    if (left < -double(length) / 2) left += double(length);
    if (left > double(length) / 2) left -= double(length);
    const bool jumps = std::abs(left) > kApart;
    // it can only go on: to a frame before this one all the way round
    if (jumps) Jump(ctx, scene, left < 0 ? left + double(length) : left, step, base);
    else G<float>(kStep) = own + std::clamp(float(left * kCatchesUp), -kMostChange * own, kMostChange * own);
    step(ctx, base);
    G<float>(kStep) = own;
    Measure(scene, jumps);
    return true;
}

bool game::RidesCar(const float (&at)[3], float (&speed)[3]) {
    const int64_t ago = lan::Clock() - g_when;
    if (g_cars.empty() || g_level != LevelStarts() || ago < 0 || ago > 500) return false;
    for (const Car& car : g_cars) {
        if (!In(car, at)) continue;
        std::ranges::copy(car.speed, speed);
        return true;
    }
    return false;
}

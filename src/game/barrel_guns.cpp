// The PC version hides guns, ammo and armour in its red barrels, for who blows these up. Half of each stuck out, and the
// computer players walked into the barrel for it. Here they lie on the floor beside it, on the side one walks past: the
// way to the nearest point of the computer players' routes, off any other barrel there. All copies of a match read the
// same map and get the same places.
#include "game/barrel_guns.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "core/log.h"

namespace {

constexpr uint32_t kThings = 0x1A, kRoutes = 0x05;  // chunks: kind in the high byte, size with this word below it
constexpr uint32_t kSize = 0xFFFFFF;
constexpr uint32_t kBarrel = 0xE1, kPickup = 0xF0;
// a thing: its kind, its place, how many properties of 8 bytes follow
constexpr size_t kKind = 8, kPlace = 12, kProperties = 72, kThing = 76, kProperty = 8;
// the first network of the routes: how many points, and those
constexpr size_t kPoints = 8 + 0x80 + 36, kFirstPoint = kPoints + 16, kPoint = 64, kPointPlace = 16;

constexpr float kInside = 0.5f, kBeside = 0.85f, kStep = 0.3f;  // from a barrel's middle, metres
constexpr float kFloor = 1.2f;                                  // one floor's things differ by less in height
constexpr float kTau = 6.2831853f;

struct Place {
    float x, y, z;
};

template <class T>
T Read(const uint8_t* at) {
    T value;
    std::memcpy(&value, at, sizeof(T));
    return value;
}

float Away(const Place& a, const Place& b) { return std::hypot(a.x - b.x, a.z - b.z); }

const Place* In(const std::vector<Place>& barrels, const Place& p, float reach) {
    for (const Place& b : barrels)
        if (Away(b, p) < reach && std::fabs(b.y - p.y) < kFloor) return &b;
    return nullptr;
}

}  // namespace

void game::ClearOfBarrels(std::span<uint8_t> level) {
    std::vector<Place> barrels, routes;
    std::vector<uint8_t*> pickups;
    for (size_t at = 4; at + 4 <= level.size();) {
        const uint32_t head = Read<uint32_t>(&level[at]), size = head & kSize;
        if (size < 4 || at + size > level.size()) break;
        uint8_t* data = &level[at + 4];
        const size_t length = size - 4;
        if (head >> 24 == kThings) {
            for (size_t o = 0; o + kThing <= length;) {
                const uint32_t kind = Read<uint32_t>(data + o + kKind) & 0xFFFF;
                if (kind == kBarrel) barrels.push_back(Read<Place>(data + o + kPlace));
                if (kind == kPickup) pickups.push_back(data + o + kPlace);
                o += kThing + size_t(Read<uint32_t>(data + o + kProperties)) * kProperty;
            }
        } else if (head >> 24 == kRoutes && length >= kFirstPoint) {
            const size_t count = std::min<size_t>(Read<uint32_t>(data + kPoints), (length - kFirstPoint) / kPoint);
            for (size_t i = 0; i < count; i++) routes.push_back(Read<Place>(data + kFirstPoint + i * kPoint + kPointPlace));
        }
        at += size;
    }
    if (barrels.empty()) return;
    int moved = 0;
    for (uint8_t* pickup : pickups) {
        const Place was = Read<Place>(pickup);
        const Place* barrel = In(barrels, was, kInside);
        if (!barrel) continue;
        const Place* way = nullptr;
        for (const Place& p : routes) {
            if (std::fabs(p.y - was.y) > kFloor || In(barrels, p, kInside)) continue;
            if (!way || Away(p, *barrel) < Away(*way, *barrel)) way = &p;
        }
        if (!way) continue;
        const float toward = std::atan2(way->z - barrel->z, way->x - barrel->x);
        constexpr int kTurns = 12;  // to either side by turns, a quarter circle at most
        bool found = false;
        for (float out = kBeside; !found && out < kBeside + 4 * kStep; out += kStep) {
            for (int i = 0; !found && i <= kTurns; i++) {
                const float turn = toward + (i % 2 ? 1.0f : -1.0f) * float((i + 1) / 2) * kTau / 4 / (kTurns / 2);
                const Place to = {barrel->x + out * std::cos(turn), was.y, barrel->z + out * std::sin(turn)};
                if (In(barrels, to, kBeside - 0.05f)) continue;
                std::memcpy(pickup, &to, sizeof(to));
                found = true;
            }
        }
        moved += found;
    }
    LOGR("pc maps: %d of %zu pickups come out of the %zu barrels", moved, pickups.size(), barrels.size());
}

#include "game/radar_arrows.h"

#include <cmath>
#include <map>
#include <mutex>
#include <unordered_map>
#include <utility>

#include "common/match_slots.h"
#include "game/name_colours.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;
namespace slots = match_slots;

// an entry of the radar's list: where it is, as the object's last frame's end has it (object +0xA0), and its kind
constexpr uint32_t kEntryKind = 0x10;  // 0 a player
constexpr uint32_t kLast = 0xA0;       // of the object: x, y, z
constexpr uint32_t kPositionY = 0x28;
constexpr uint32_t kAnimation = 0xB8, kHeight = 0xAC;  // the body's height over its feet, of the animation

std::mutex g_lock;
std::map<std::pair<uint32_t, uint32_t>, int> g_heights;  // by view and the other's object
std::unordered_map<uint32_t, int> g_arrows;              // by item

uint32_t Object(uint32_t slot) { return R32(slots::kObjects + slot * slots::kSize); }

// where the feet are: the object's height less the body's over them, which crouching lowers
bool Feet(uint32_t object, float& y) {
    uint32_t animation = object ? R32(object + kAnimation) : 0;
    float body = animation ? G<float>(animation + kHeight) : 0.0f;
    y = G<float>(object + kPositionY) - (std::isfinite(body) ? body : 0.0f);
    return std::isfinite(y);
}

}  // namespace

int game::RadarSlot(uint32_t seen_by, uint32_t entry) {
    if (seen_by >= slots::kAll || R32(entry + kEntryKind) != 0) return -1;
    uint32_t own = Object(seen_by);
    // the one standing where it is
    for (uint32_t slot = 0; own && slot < slots::kAll; slot++) {
        uint32_t object = Object(slot);
        if (object && object != own && G<float>(object + kLast) == G<float>(entry) &&
            G<float>(object + kLast + 4) == G<float>(entry + 4) && G<float>(object + kLast + 8) == G<float>(entry + 8))
            return int(slot);
    }
    return -1;
}

int game::RadarHeight(uint32_t view, uint32_t seen_by, uint32_t entry) {
    int slot = RadarSlot(seen_by, entry);
    if (slot < 0 || !RadarEnemy(seen_by, uint32_t(slot))) return 0;
    uint32_t object = Object(uint32_t(slot));
    float theirs, mine;
    if (!Feet(object, theirs) || !Feet(Object(seen_by), mine)) return 0;
    float up = theirs - mine;
    std::lock_guard<std::mutex> lock(g_lock);
    int& was = g_heights[{view, object}];
    float needs = was ? kRadarLevel : kRadarStorey;
    int now = up > needs ? 1 : up < -needs ? -1 : 0;
    // straight from above to below or back needs the whole storey
    if (now && was && now != was && std::fabs(up) <= kRadarStorey) now = 0;
    was = now;
    return now;
}

void game::ForgetRadarHeights(uint32_t view) {
    std::lock_guard<std::mutex> lock(g_lock);
    for (auto it = g_heights.begin(); it != g_heights.end();) it = it->first.first == view ? g_heights.erase(it) : std::next(it);
}

void game::MarkRadarArrow(uint32_t item, int height) {
    std::lock_guard<std::mutex> lock(g_lock);
    if (height) {
        g_arrows[item] = height;
    } else {
        g_arrows.erase(item);
    }
}

int game::RadarArrow(uint32_t item) {
    std::lock_guard<std::mutex> lock(g_lock);
    auto it = g_arrows.find(item);
    return it == g_arrows.end() ? 0 : it->second;
}

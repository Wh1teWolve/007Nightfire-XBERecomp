// Each part of a mission has the time it starts at, and a minute of play is a minute. A part never starts before the time
// the last one ended at, so a slow player's clock does not go back; one begun from the menus or
// taken back to an earlier part does start over.
#include "game/mission_time.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>

#include "common/save_keep.h"
#include "game/fpsfixes/step.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::R32;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kMultiplayer = 0x260018, kLevel = 0x1F658C, kMenusLevel = 0x07000048;

struct Part {
    uint32_t level;
    int mission;
    int hour, minute;
};
// in the order they are played
constexpr Part kParts[] = {
    // The Exchange: the evening of Drake's party, the moon up
    {0x07000005, 0, 20, 40},
    {0x07000006, 0, 21, 5},
    {0x07000007, 0, 21, 40},
    {0x07000008, 0, 21, 55},
    // Double Cross: "at this time of evening", by moonlight
    {0x07000001, 1, 21, 10},
    {0x07000002, 1, 21, 25},
    {0x07000003, 1, 21, 40},
    {0x07000004, 1, 21, 55},
    // Night Shift: later that night
    {0x07000009, 2, 23, 20},
    {0x0700000A, 2, 23, 40},
    {0x0700000B, 2, 0, 5},
    // Chain Reaction: the next day, its second part's sky golden
    {0x0700000C, 3, 15, 30},
    {0x0700000D, 3, 16, 40},
    // Phoenix Fire: the last red of that day's sunset
    {0x07000011, 4, 18, 45},
    {0x07000012, 4, 18, 55},
    {0x0700004A, 4, 19, 5},
    {0x07000013, 4, 19, 15},
    // Countdown: under the island, after the drive there
    {0x07000014, 5, 18, 30},
    {0x07000015, 5, 18, 45},
    {0x07000016, 5, 19, 5},
    // Equinox: right after the launch
    {0x0700001B, 6, 19, 50},
};

constexpr double kMinute = 60, kHour = 60 * kMinute, kDay = 24 * kHour;

struct MissionTime {
    const Part* part = nullptr;
    double seconds = 0;  // since midnight, past a day's after the next one
    uint32_t frames = 0;
    Clock::time_point last;
};
MissionTime g_time;
save::Keep g_keep{g_time};

const Part* PartNow() {
    if (R32(kMultiplayer)) return nullptr;
    const Part* part = std::ranges::find(kParts, R32(kLevel), &Part::level);
    return part == std::end(kParts) ? nullptr : part;
}

double StartOf(const Part& part) {
    double start = part.hour * kHour + part.minute * kMinute;
    return part.hour < 12 ? start + kDay : start;  // no mission starts in a morning: that is past midnight
}

}  // namespace

bool game::SameMission(uint32_t level, uint32_t other) {
    const Part* one = std::ranges::find(kParts, level, &Part::level);
    const Part* two = std::ranges::find(kParts, other, &Part::level);
    if (one == std::end(kParts) || two == std::end(kParts)) return level == other;
    return one->mission == two->mission;
}

void game::UpdateMissionTime() {
    constexpr double kLongest = 1;  // a frame that took more was a load, or a state put back
    MissionTime& t = g_time;
    Clock::time_point now = Clock::now();
    uint32_t frames = R32(kFrameCount);
    const Part* part = PartNow();
    if (!part && !R32(kMultiplayer) && R32(kLevel) != kMenusLevel) part = t.part;  // between two parts
    if (part && part != t.part) {
        bool goes_on = t.part && t.part->mission == part->mission && t.part < part;
        t.seconds = goes_on ? std::max(t.seconds, StartOf(*part)) : StartOf(*part);
    } else if (part && frames != t.frames) {  // the count stands still in a pause
        t.seconds += std::clamp(std::chrono::duration<double>(now - t.last).count(), 0.0, kLongest);
    }
    t.part = part;
    t.frames = frames;
    t.last = now;
}

double game::ShownSeconds() {
    if (g_time.part) return std::fmod(g_time.seconds, kDay);
    auto now = std::chrono::system_clock::now();
    std::time_t clock = std::chrono::system_clock::to_time_t(now);
    std::tm local{};
    if (localtime_s(&local, &clock)) return 0;
    double part = std::chrono::duration<double>(now - std::chrono::floor<std::chrono::seconds>(now)).count();
    return local.tm_hour * kHour + local.tm_min * kMinute + local.tm_sec + part;
}

game::TimeOfDay game::ShownTime() {
    if (g_time.part) {
        int minutes = int(g_time.seconds / kMinute);
        return {minutes / 60 % 24, minutes % 60};
    }
    std::time_t clock = std::time(nullptr);
    std::tm local{};
    if (localtime_s(&local, &clock)) return {};
    return {local.tm_hour, local.tm_min};
}

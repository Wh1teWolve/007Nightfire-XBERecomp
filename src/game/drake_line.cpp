// Equinox has lines of Drake's in its sound bank, with the game's own subtitles, that nothing asks for. After each of his
// speeches as the missiles are disabled he says the next of three, in the first quiet moment, and one more once Bond's
// suit is nearly gone. Each is heard once in the mission. A line of the mission's own that starts meanwhile cuts it short,
// and it waits for the next quiet moment.
#include "game/drake_line.h"

#include <algorithm>
#include <iterator>

#include "common/guest_call.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "game/exchange_lines.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kLevel = 0x1F658C, kEquinox = 0x0700001B, kMultiplayer = 0x260018;
constexpr uint32_t kCutscene = 0x1F6678, kPlayer = 0x1F6654, kClock = 0x1F65B4;
constexpr uint32_t kClockRate = 0x17C0F4;  // the clock's steps in a second
constexpr uint32_t kType = 0xDB;
constexpr uint8_t kAlive = 3;

constexpr uint32_t kSuitTaunt = 0;  // another hit or two and the suit is useless
constexpr uint32_t kTaunts[] = {0x366, 0x414, 0x363, 0x36A};  // that one, then those after the speeches in their order
constexpr float kSuitFails = 30;                              // of 100
constexpr uint32_t kSpeechEnds[] = {0x364, 0x362, 0x35D, 0x369};  // the last line after each missile
constexpr uint32_t kLastSpeech = 0x368;                           // all missiles are disabled
constexpr float kQuiet = 5, kQuietAsHurt = 1.5f;                  // seconds, the first longer than a speech's own pauses

constexpr uint32_t kPlayEverywhere = 0xCB940;  // (id, level, 0, 0)
constexpr uint32_t kStop = 0xCB9A0;            // (request)
constexpr uint32_t kLevelFull = 0x42C80000;    // 100
constexpr uint32_t kAskedId = 0x24, kAskedState = 0x40, kIdMask = 0xFFFFF;
constexpr uint8_t kOver = 2;
constexpr uint32_t kData = 0xBC, kHealth = 0x824;  // the player's, a float

struct Taunting {
    bool said[std::size(kTaunts)] = {};
    bool due = false;  // one after a speech
    uint32_t request = 0, taunt = 0;  // what plays
    uint32_t quiet_from = 0;
};
Taunting g_drake;
save::Keep g_keep{g_drake};

// the one to say now, or none
uint32_t Next(uint32_t player, float quiet) {
    const float health = G<float>(R32(player + kData) + kHealth);
    if (!g_drake.said[kSuitTaunt] && health > 0 && health <= kSuitFails && quiet >= kQuietAsHurt) return kSuitTaunt;
    if (g_drake.due && quiet >= kQuiet)
        for (uint32_t i = kSuitTaunt + 1; i < std::size(kTaunts); i++)
            if (!g_drake.said[i]) return i;
    return uint32_t(std::size(kTaunts));
}

}  // namespace

void game::DrakeLineAsked(uint32_t sound) {
    if (R32(kLevel) != kEquinox) return;
    if (std::ranges::find(kSpeechEnds, sound) != std::end(kSpeechEnds)) g_drake.due = true;
    if (sound == kLastSpeech) g_drake.due = false;
}

void game::DrakeLineFrame(X86Context& ctx) {
    const uint32_t player = R32(kPlayer);
    if (R32(kLevel) != kEquinox || R32(kMultiplayer) || !player || G<uint8_t>(player + kType) != kAlive || !R32(player + kData)) {
        g_drake = {};
        return;
    }
    const uint32_t now = R32(kClock);
    if (g_drake.request) {
        const uint32_t request = g_drake.request, taunt = g_drake.taunt;
        const bool plays =
            (R32(request + kAskedId) & kIdMask) == kTaunts[taunt] && G<uint8_t>(request + kAskedState) < kOver;
        if (plays && !AnyoneSpeaks(request)) return;
        if (plays) {
            const X86Context before = ctx;
            kernel::CallGuest(ctx, kStop, {request});
            ctx = before;
            g_drake.said[taunt] = false;
            g_drake.due |= taunt != kSuitTaunt;
            LOGI("equinox: Drake's taunt %X cut short", kTaunts[taunt]);
        }
        g_drake.request = 0;
        g_drake.quiet_from = now;
    }
    if (R32(kCutscene) || AnyoneSpeaks() || now < g_drake.quiet_from) g_drake.quiet_from = now;
    const uint32_t taunt = Next(player, float(now - g_drake.quiet_from) / float(std::max(R32(kClockRate), 1u)));
    if (taunt == std::size(kTaunts)) return;
    const X86Context before = ctx;
    const uint32_t request = kernel::CallGuest(ctx, kPlayEverywhere, {kTaunts[taunt], kLevelFull, 0, 0});
    ctx = before;
    if (!request) return;
    g_drake.request = request, g_drake.taunt = taunt;
    g_drake.said[taunt] = true;
    if (taunt != kSuitTaunt) g_drake.due = false;
    LOGI("equinox: Drake's taunt %X", kTaunts[taunt]);
}

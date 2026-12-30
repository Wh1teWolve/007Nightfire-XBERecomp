// The radio hints of the missions. A level has each as a thing of kind 0xF9, which plays its sound once a flag of the
// level is set, most often as Bond walks somewhere (0xD2ED0); nearly all are for the easiest difficulty and are not made
// above it (0xD2DC0), though every level has their sounds whatever the difficulty.
//
// Here the same flags are watched on every difficulty. A hint whose flag was set waits on the phone as a call until it is
// answered with the alternate fire, or until it has nothing more to say: what it is about is done, or he is past it.
// Only the latest waits: those before it that were not answered are dismissed as it comes. One that rings on the open phone
// is given up after ten seconds. One the game plays by itself has its words on the phone as well, and waits there
// afterwards, unless the phone was out as it was heard.
// Each that waits makes itself heard once, by a tone and a buzz (HINT NOTIFICATIONS), but one the game plays: that is heard by itself.
#include "game/phone_calls.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <iterator>
#include <string>

#include "common/guest_call.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "common/pad_binds.h"
#include "common/save_keep.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/exchange_lines.h"
#include "game/gadget_art.h"
#include "game/level_start.h"
#include "game/pc_guns.h"
#include "game/phone_gadget.h"
#include "kernel/memory.h"

namespace {

using game::gadget_art::Call;
using kernel::G;
using kernel::R32;
using kernel::W32;

enum class Caller : uint8_t { M, Q, Alura };

// a level, the sound, the flag that starts it, and those that end it: an objective done, or the next of its kind
struct Hint {
    uint32_t level;
    uint16_t sound;
    Caller caller;
    uint8_t starts;
    uint8_t ends[2];
};
constexpr uint32_t kDoubleCross2 = 0x07000002, kDoubleCross3 = 0x07000003, kExchange3 = 0x07000007, kExchange4 = 0x07000008;
constexpr uint32_t kNightShift1 = 0x07000009, kNightShift2 = 0x0700000A, kNightShift3 = 0x0700000B;
constexpr uint32_t kChainReaction = 0x0700000C, kPhoenixFire2 = 0x07000012, kCountdown = 0x07000014;
constexpr uint16_t kSafe = 0x5E9;  // Q on the safe's lock and the watch's laser, which the game has no text for
constexpr Hint kHints[] = {
    {kExchange3, 0x440, Caller::M, 0x47, {0xA9, 0x48}},   // keep the guns hidden
    {kExchange3, 0x5E8, Caller::M, 0x17, {0x27, 0x48}},   // the stairs
    {kExchange3, 0x5EE, Caller::M, 0x27, {0x49}},         // the library
    {kExchange3, 0x43F, Caller::M, 0xA9, {0x49}},         // Drake's guards
    {kExchange4, kSafe, Caller::Q, 0xBA, {0x4A}},
    {kDoubleCross2, 0x5EA, Caller::M, 0xAB, {0x48}},      // Mayhew's computer
    {kDoubleCross3, 0x5EB, Caller::M, 0xAC, {0x4E}},      // feed the dragon
    {kNightShift1, 0x3F6, Caller::M, 0x51, {0x47}},       // no civilians hurt
    {kNightShift1, 0x47E, Caller::Q, 0xAB, {0x39, 0x46}},  // the elevators' controls
    {kNightShift2, 0x481, Caller::Q, 0xAD, {0x4B}},       // tripwires and the glasses
    {kNightShift2, 0x482, Caller::Q, 0xAE, {0x4B}},       // cameras
    {kNightShift2, 0x483, Caller::Q, 0xAF, {0x48}},       // the computer
    {kNightShift3, 0x48B, Caller::Q, 0xB1, {0xB2, 0xB3}},  // the lift outside
    {kNightShift3, 0x474, Caller::Q, 0xB2, {0xB3, 0x4C}},  // the vent
    {kNightShift3, 0x485, Caller::Q, 0xB3, {0x4C}},       // Mayhew's computer
    {kNightShift3, 0x479, Caller::M, 0xB4, {0x4D}},       // the terminal room's door
    {kNightShift3, 0x487, Caller::M, 0x0D, {0x4E}},       // tripwires
    {kNightShift3, 0x475, Caller::M, 0xB5, {0xB8, 0x59}},  // out of there
    {kNightShift3, 0x477, Caller::M, 0xB8, {0x59}},       // the stairwell
    {kNightShift3, 0x47B, Caller::M, 0x3F, {0x5A}},       // jump
    {kChainReaction, 0x5EC, Caller::Q, 0x43, {0x23}},     // snipers
    {kChainReaction, 0x5ED, Caller::Q, 0x55, {0x1C}},     // the jetpack
    {kPhoenixFire2, 0x47E, Caller::Q, 0x87, {0x49, 0x4D}},
    {kCountdown, 0x370, Caller::Alura, 0x0E, {0x48}},      // Kiko opens the doors
    {kCountdown, 0x387, Caller::Alura, 0x35, {0x36, 0x48}},  // where she is
    {kCountdown, 0x388, Caller::Alura, 0x36, {0x37, 0x48}},
    {kCountdown, 0x389, Caller::Alura, 0x37, {0x38, 0x48}},
    {kCountdown, 0x38D, Caller::Alura, 0x38, {0x48}},
    {kCountdown, 0x397, Caller::Alura, 0x39, {0x22, 0x48}},  // lasers
    {kCountdown, 0x37A, Caller::Alura, 0x3B, {0xD1, 0x48}},  // cameras
    {kCountdown, 0x5E2, Caller::Alura, 0x3A, {0x4A}},     // the security systems
    {kCountdown, 0x5E3, Caller::Alura, 0x85, {0xCE}},     // to Delta sector
};
constexpr size_t kNone = std::size(kHints);

constexpr uint32_t kLevel = 0x1F658C, kMultiplayer = 0x260018, kCutscene = 0x1F6678;
constexpr uint32_t kFlags = 0x1DF138;  // the level's, bytes
constexpr uint32_t kPlayEverywhere = 0xCB940;  // cdecl (sound, level, 0, 0), the request returned
constexpr uint32_t kOnTheRadio = 0x29B240;     // the request the game's own hints wait for
constexpr float kFull = 100;
constexpr uint32_t kRequests = 0x29A134, kNextRequest = 4, kAskedId = 0x24, kAskedState = 0x40;
constexpr uint32_t kIdMask = 0xFFFFF;
constexpr uint8_t kOver = 2;  // and what comes after

struct Line {
    size_t hint = kNone;
    uint32_t sound = 0;  // or another take of it
};

struct Calls {
    uint32_t level_start = 0;
    uint32_t count = 0;                                 // of flags set so far
    std::array<uint32_t, std::size(kHints)> came{};     // that count as its flag was set, 0 before
    std::array<bool, std::size(kHints)> done{};          // answered, left to ring out, or a later one came
    uint32_t request = 0, sound = 0;  // the one that is heard since it was answered
    uint32_t noticed = 0;             // the latest of came that was made known
    float quiet = 0;                  // for how long no one is on the radio, seconds
    float wait = 0;                   // since a call came that was not made known, seconds
    size_t rings = kNone;             // the one on the phone's screen
    float rung = 0;                   // for how long, seconds
    bool held = true;                 // the key: one down on arriving counts only once let go
};
Calls g_calls;
save::Keep g_keep{g_calls};
Call g_call;                // for the phone's screen, still there while its window closes
Line g_shows;               // what it is of
float g_out = 0;            // for how long the phone is out, seconds
size_t g_next = kNone;      // the one that waits, and for how long, seconds
float g_waited = 0;

bool Flag(uint8_t flag) { return flag && G<uint8_t>(kFlags + flag); }
bool Over(const Hint& hint) { return Flag(hint.ends[0]) || Flag(hint.ends[1]); }

template <class F>
bool AnyRequest(F&& is) {
    constexpr uint32_t kMost = 256;
    uint32_t request = R32(kRequests);
    for (uint32_t n = 0; request && n < kMost; n++, request = R32(request + kNextRequest))
        if (G<uint8_t>(request + kAskedState) < kOver && is(request, R32(request + kAskedId) & kIdMask)) return true;
    return false;
}

// the hint heard now, ours or the game's own
Line Heard(uint32_t level) {
    Line heard;
    AnyRequest([&](uint32_t, uint32_t sound) {
        const auto of = std::ranges::find_if(kHints, [&](const Hint& h) { return h.level == level && h.sound == game::AskedLine(sound); });
        if (of == std::end(kHints)) return false;
        heard = {size_t(of - std::begin(kHints)), sound};
        return true;
    });
    return heard;
}

std::string Words(X86Context& ctx, uint32_t sound) {
    constexpr uint32_t kSubtitles = 0x18BCB8, kSubtitleCount = 0x1E4, kPairSize = 8, kGameText = 0x6D460;  // (text, sound) pairs
    constexpr uint32_t kTextId = 0x7FFFFFFF, kMost = 400;
    if (sound == kSafe) return game::gadget_art::Plain(game::GameText("Your watch laser should cut through that lock quite easily, 007."));
    if (const char* ours = game::UnusedLineWords(sound)) return game::gadget_art::Plain(game::GameText(ours));
    for (uint32_t i = 0; i < kSubtitleCount; i++) {
        if (R32(kSubtitles + i * kPairSize + 4) != sound) continue;
        const uint32_t text = kernel::CallGuest(ctx, kGameText, {R32(kSubtitles + i * kPairSize) & kTextId, 0});
        std::string words;
        for (uint32_t c = 0; text && c < kMost && G<char>(text + c); c++) words += G<char>(text + c);
        return game::gadget_art::Plain(words);
    }
    return {};
}

void Clear() { g_call = {}, g_shows = {}, g_out = 0, g_next = kNone, g_waited = 0; }

void Fill(X86Context& ctx, Line line, Call::State state) {
    g_shows = line;
    g_call.state = state;
    const Caller caller = kHints[line.hint].caller;
    g_call.who = caller == Caller::M ? "M" : caller == Caller::Q ? "Q" : "A";
    g_call.from = caller == Caller::Alura ? "ALURA" : "MI6";
    g_call.rings = game::gadget_art::Plain(game::GameText("INCOMING CALL"));
    g_call.answer = game::gadget_art::Plain(game::GameText("ANSWER"));
    g_call.words = Words(ctx, line.sound);
}

// The screen follows what there is to show: a call's window opens, the one that waits turns into the one that is heard,
// and it closes before another opens. In the game's time, so a pause holds it.
void Show(X86Context& ctx, Line line, Call::State state, bool out, float step) {
    constexpr float kOpens = 0.42f, kCloses = 0.26f, kTurns = 0.32f;  // seconds
    constexpr float kScreenOn = 0.25f;                                // the phone is out before a window opens on it
    using enum Call::State;
    if (line.hint == kNone) state = None;
    g_out = out ? g_out + step : 0;
    if (g_call.state == None) {
        if (state == None || g_out < kScreenOn) return;
        Fill(ctx, line, state);
        g_call.up = 0, g_call.turn = state == Speaks ? 1.0f : 0.0f, g_call.age = 0;
    }
    const bool answered = g_call.state == Waits && state == Speaks, same = g_call.state == state && g_shows.hint == line.hint;
    if (answered || (state == Speaks && g_call.state == Speaks && g_shows.sound != line.sound)) Fill(ctx, line, state);
    const bool turns = g_call.state == Speaks && g_call.turn < 1;
    if (turns) g_call.turn = std::min(1.0f, g_call.turn + step / kTurns);
    g_call.age += step;
    if (answered || same || turns || state == Speaks) g_call.up = std::min(1.0f, g_call.up + step / kOpens);
    else if ((g_call.up -= step / kCloses) <= 0) g_call = {}, g_shows = {};
    constexpr char kAnswers[] = "alt_fire";
    if (g_call.state != None) g_call.key = game::gadget_art::Plain(input::KeyboardActive() ? input::FirstKey(kAnswers) : input::PadButtonOf(kAnswers));
}

bool AnswerHeld() {
    constexpr uint32_t kPlayer1AltFire = 0x1FE7D4 + 12;  // of the controller's state bits
    constexpr uint8_t kHeld = 1;
    return G<uint8_t>(kPlayer1AltFire) & kHeld;
}

// A new call waits: heard once nobody has spoken for a moment, or on the open phone as its window opens. One the game says
// itself is not made known: its voice does that.
void Notify(X86Context& ctx, size_t waits, bool in_hand, float step) {
    constexpr float kMoment = 1, kOnScreen = 0.25f;
    g_calls.quiet = R32(kOnTheRadio) || R32(kCutscene) ? 0 : g_calls.quiet + step;
    if (waits != kNone && Heard(R32(kLevel)).hint == waits) g_calls.noticed = std::max(g_calls.noticed, g_calls.came[waits]);
    if (waits == kNone || g_calls.came[waits] <= g_calls.noticed) return g_calls.wait = 0, void();
    g_calls.wait += step;
    if (std::min(g_calls.quiet, g_calls.wait) < (in_hand ? kOnScreen : kMoment)) return;
    if (in_hand && (g_call.state != Call::State::Waits || g_shows.hint != waits)) return;
    g_calls.noticed = g_calls.came[waits];
    if (!game::Opt().hint_notifications) return;
    LOGI("phone: a notice of line %X", kHints[waits].sound);
    game::PlayPhoneNotice(ctx);
}

}  // namespace

void game::PhoneCallsFrame(X86Context& ctx, uint32_t player) {
    constexpr uint32_t kPlayer1 = 0x1F6654;
    if (R32(kMultiplayer)) {
        Clear();
        return;
    }
    if (!player || player != R32(kPlayer1)) return;
    if (g_calls.level_start != LevelStarts()) g_calls = {.level_start = LevelStarts()}, Clear();
    const uint32_t level = R32(kLevel);
    size_t waits = kNone;
    for (size_t i = 0; i < std::size(kHints); i++) {
        const Hint& hint = kHints[i];
        if (hint.level != level) continue;
        if (!g_calls.came[i] && Flag(hint.starts) && !Over(hint)) {
            for (size_t k = 0; k < std::size(kHints); k++) g_calls.done[k] |= g_calls.came[k] != 0;
            g_calls.came[i] = ++g_calls.count;
            LOGI("phone: a call with line %X waits", hint.sound);
        }
    }
    for (size_t i = 0; i < std::size(kHints); i++)
        if (g_calls.came[i] && !g_calls.done[i] && !Over(kHints[i])) waits = i;
    if (g_calls.request && !AnyRequest([](uint32_t request, uint32_t sound) { return request == g_calls.request && sound == g_calls.sound; })) {
        if (R32(kOnTheRadio) == g_calls.request) W32(kOnTheRadio, 0);
        g_calls.request = 0;
    }
    const bool held = AnswerHeld(), pressed = held && !g_calls.held;
    g_calls.held = held;
    using Clock = std::chrono::steady_clock;
    static Clock::time_point last;
    const Clock::time_point now = Clock::now();
    const float step = std::min(std::chrono::duration<float>(now - last).count(), 0.1f);  // not what a pause took
    last = now;
    if (!PhoneInHand(player)) {
        g_calls.rings = kNone;
        Clear();
        if (HasPhone(player)) Notify(ctx, waits, false, step);
        return;
    }

    const X86Context before = ctx;
    Line heard = Heard(level);
    if (heard.hint != kNone) g_calls.done[heard.hint] = true;  // the game's own, with the phone out: it does not ring again
    if (pressed && waits != kNone && heard.hint == kNone && !R32(kOnTheRadio) && !R32(kCutscene)) {
        const uint32_t sound = kHints[waits].sound;
        if (const uint32_t request = kernel::CallGuest(ctx, kPlayEverywhere, {sound, Bits(kFull), 0, 0})) {
            LOGI("phone: the call with line %X is answered", sound);
            const uint32_t said = R32(request + kAskedId) & kIdMask;
            g_calls.request = request, g_calls.sound = said, g_calls.done[waits] = true;
            W32(kOnTheRadio, request);  // the game's own hints do not speak over it
            heard = {waits, said};
        }
    }
    if (heard.hint == kNone && waits != kNone) {
        constexpr float kRings = 10;
        if (g_calls.rings != waits) g_calls.rings = waits, g_calls.rung = 0;
        if (!R32(kOnTheRadio) && !R32(kCutscene)) g_calls.rung += step;  // while it can be answered
        if (g_calls.rung >= kRings) {
            LOGI("phone: the call with line %X was not answered", kHints[waits].sound);
            g_calls.done[waits] = true, waits = kNone;
        }
    }
    if (heard.hint != kNone) waits = kNone;  // it is that one, or it rings once this one is over
    // not in the moment before the game says it itself
    constexpr float kSettles = 0.15f;
    g_waited = waits != g_next ? 0 : g_waited + step;
    g_next = waits;
    const bool out = PhoneIsOut(player);
    if (heard.hint != kNone) Show(ctx, heard, Call::State::Speaks, out, step);
    else Show(ctx, waits == kNone || g_waited < kSettles ? Line{} : Line{waits, kHints[waits].sound}, Call::State::Waits, out, step);
    Notify(ctx, waits, true, step);
    ctx = before;
}

// A hint's frame, cdecl (thing). One of the kind that is said one at a time is removed unheard if another speaks as its
// flag is set: while that is a call answered on the phone it waits, unless it is one that waits there as a call itself.
X86_EXTERN_FUNC(__imp__sub_000D2ED0);
X86_FUNC(sub_000D2ED0) {
    constexpr uint32_t kOwn = 0xBC, kSound = 6, kRequest = 0x0C, kOneAtATime = 0x10;
    const uint32_t thing = R32(ctx.esp + 4), own = R32(thing + kOwn);
    // Q's on the shaver grenade he has just handed out, in Double Cross on the easiest: the missions go without it (shaver.h)
    constexpr uint16_t kShaverHint = 0x5F0;
    constexpr uint32_t kState = 0xDA;
    constexpr uint8_t kRemove = 1;
    if (G<uint16_t>(own + kSound) == kShaverHint) {
        G<uint8_t>(thing + kState) |= kRemove;
        return kernel::Return(ctx, ctx.eax, 0);
    }
    const uint32_t ours = g_calls.request;
    const auto waits = [&] {
        if (!ours || R32(kOnTheRadio) != ours || !G<uint8_t>(own + kOneAtATime) || R32(own + kRequest) || !Flag(uint8_t(G<uint16_t>(own)))) return false;
        if (const uint16_t ends = G<uint16_t>(own + 2); ends && G<uint8_t>(kFlags + ends)) return false;
        if (std::ranges::any_of(kHints, [&](const Hint& h) { return h.level == R32(kLevel) && h.sound == G<uint16_t>(own + kSound); })) return false;
        if (AnyRequest([&](uint32_t request, uint32_t sound) { return request == ours && sound == g_calls.sound; })) return true;
        W32(kOnTheRadio, 0);  // over just now, and it can be said
        return false;
    };
    if (waits()) return kernel::Return(ctx, ctx.eax, 0);
    __imp__sub_000D2ED0(ctx, base);
}

bool game::PhoneLine(uint32_t sound) { return sound == kSafe; }

void game::FillCall(gadget_art::Call& call) { call = g_call; }

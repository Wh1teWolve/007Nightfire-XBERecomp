// The Exchange's third part has spoken lines in its sound bank that nothing asks for. Two of them are Kiko's, each with
// Bond's answer after it, and four are M's, other takes of the two she says there: to keep the weapons hidden at the
// party, and to deal with Drake's guards after it.
//
// The action button near Kiko and facing her starts one of her two exchanges, the next press the other, and then three
// more lines of hers for who has the PC version's (pc_lines.h). A press does nothing while one plays, or while anyone else within hearing speaks. The lines go through the game's own requests for
// sounds, which bring the subtitles of its text table with them. She also has a talk of her own as Bond stands by
// (0x3CF50): that waits until the exchange is over.
//
// M's lines are asked for by the level's script. Each time the next one of the same meaning plays, and the settings file
// remembers which it was. The game has no text for the four, so their subtitles are ours and give only their sense.
//
// The party's guards have second takes too, and pick at random with repeats. Here each kind of warning goes through all
// its takes in a mixed order before one is heard again.
//
// In Double Cross Mayhew has four remarks for Bond shooting his things to pieces. The game picks one (0x30A30) but asks
// for it without the marks that every other line of a person is asked for with, and so none is heard. Here he says it,
// and the PC version's eight others with them.
// The party's guards lose two shouts in a fight the same way (0x3BC2D), and have them back too. One guest's greetings
// count a sound that is not on the disc; an unused one of the same voice stands in for it.
//
// Mayhew's women, who cower on the floor of the second and third parts of Double Cross, have six cries that nothing asks
// for. The action button beside one of them plays one, in a mixed order. They have no words in the game's text table.
//
// None of these but the guards' has a talk on the disc to move a mouth with: the others go to MouthSays (mouths.h).
#include "game/exchange_lines.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "app/app.h"
#include "common/guest_call.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/drake_line.h"
#include "game/mouths.h"
#include "game/pc_lines.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kLevel = 0x1F658C, kPartyLevel = 0x07000007, kMayhewsHouse = 0x07000001, kMultiplayer = 0x260018;
constexpr uint32_t kPartyOver = 0x1DF180;  // byte
constexpr uint32_t kCutscene = 0x1F6678, kPlayer = 0x1F6654;
constexpr uint32_t kClock = 0x1F65B4, kClockRate = 0x17C0F4;  // still in the pause menu; its steps in a second
constexpr uint32_t kFrames = 60;                              // in a second, for the messages

// an object
constexpr uint32_t kNext = 0x14, kPlace = 0x24, kAhead = 0x90, kData = 0xBC, kType = 0xDB;
constexpr uint32_t kFirstObject = 0x1DF34C;
constexpr uint8_t kPerson = 2, kAlive = 3;  // others, and Bond
constexpr uint32_t kMostObjects = 4096;

// a guest's data: what they do, the step of the talk of the one who talks to Bond, when the next is due, and what they say now
constexpr uint32_t kDoes = 0xBC, kStep = 0x930, kDue = 0x934, kSays = 0x3CC;
constexpr uint16_t kTalksToBond = 0x12;
constexpr uint32_t kSteps = 7;
constexpr uint32_t kFace = 0x438;  // what moves their mouth now

// the requests for sounds: a list, each with its sound, place and state
constexpr uint32_t kRequests = 0x29A134, kNextRequest = 4, kAskedPlace = 8, kAskedId = 0x24, kReach = 0x34, kAskedState = 0x40;
constexpr uint8_t kOver = 2;  // and what comes after
constexpr uint32_t kIdMask = 0xFFFFF;
constexpr uint32_t kMostRequests = 256;
constexpr uint32_t kPlayAt = 0xCB8C0;  // (id, place, level, near, far, pitch, 0, 0)
constexpr float kLevelFull = 100, kEverywhere = 100;

constexpr uint32_t kSubtitles = 0x18BCB8, kSubtitleCount = 0x1E4;  // (text, sound) pairs
constexpr uint32_t kSoundTable = 0x182B80, kSoundSize = 0x18, kSeconds = 0x10;
constexpr uint32_t kSubtitlesOn = 0x1F6614;
constexpr uint32_t kMessage = 0xD1D70;  // (player, sub, kind, text, 0, frames)
constexpr uint32_t kSubtitleKind = 4;
constexpr float kShown = 0.92f;  // of the line's length, as the game has it

struct Exchange {
    uint32_t hers, his;
    bool pc = false;
    game::PcLine line{};
};
constexpr uint32_t kHerView = 0x1C0;
constexpr Exchange kExchanges[] = {
    {kHerView, 0x1C1},  // the view, then no time to talk
    {0x1BE, 0x1BF},
    {kHerView, 0, true, game::PcLine::KikoSomeoneElse},
    {kHerView, 0, true, game::PcLine::KikoPersistent},
    {kHerView, 0, true, game::PcLine::KikoMoreOfEachOther},
};

// the takes of each of M's lines, the one the script asks for first
constexpr uint32_t kHideWeapons[] = {0x440, 0x443, 0x444};
constexpr uint32_t kGuards[] = {0x43F, 0x441, 0x442};

struct Subtitle {
    uint32_t sound;
    const char* text;
};
constexpr Subtitle kOurs[] = {
    {0x441, "Stop any guard who spots you on the way before the alarm sounds."},
    {0x442, "If it comes to a fight with the guards, leave them no chance to sound the alarm."},
    {0x443, "Your cover comes first, Bond: no guns where guests can see them."},
    {0x444, "Be discreet, 007, and let no guest catch you armed."},
};

// lines that say as much as each other: what the game asks for, and what may be heard
struct Mixed {
    uint32_t level;
    std::vector<uint32_t> asked, takes;
    std::vector<uint32_t> left = {};  // of the takes, in the order to come
};
Mixed g_mixed[] = {
    {kPartyLevel, {0x1AC, 0x1AE}, {0x1AC, 0x1AD, 0x1AE, 0x1AF}},                              // go back to the party
    {kPartyLevel, {0x1B0, 0x1B1, 0x1B4, 0x1B5}, {0x1B0, 0x1B1, 0x1B2, 0x1B3, 0x1B4, 0x1B5}},  // the same, sharper
    {kPartyLevel, {0x1AA}, {0x1A1}},  // hi there, for the one that is missing
};

// Mayhew's remarks: his lines in the table of people's lines, and the PC's, each played as the one of those nearest its
// length
struct Remark {
    uint32_t row, sound;
    bool pc = false;
    game::PcLine line{};
};
constexpr uint32_t kMarksmanship = 0x2CE, kDamages = 0x2CF, kFirstWife = 0x2D0, kAiming = 0x2D1;
constexpr Remark kRemarks[] = {
    {0x43, kMarksmanship},
    {0x41, kDamages},
    {0x42, kFirstWife},
    {0x40, kAiming},
    {0x40, kAiming, true, game::PcLine::MayhewWorth},
    {0x43, kMarksmanship, true, game::PcLine::MayhewSweeping},
    {0x41, kDamages, true, game::PcLine::MayhewCrockery},
    {0x43, kMarksmanship, true, game::PcLine::MayhewBordello},
    {0x43, kMarksmanship, true, game::PcLine::MayhewEmperor},
    {0x42, kFirstWife, true, game::PcLine::MayhewCenturies},
    {0x41, kDamages, true, game::PcLine::MayhewDespised},
    {0x40, kAiming, true, game::PcLine::MayhewSledgehammer},
};
Mixed g_remarks{kMayhewsHouse, {}, {}};  // of the numbers of those

constexpr uint32_t kFirstRemark = 0x40, kLastRemark = 0x43;  // of the table of people's lines
constexpr uint32_t kHeIsArmed = 0x93, kSendBackup = 0x94;
constexpr float kBetweenRemarks = 8;                         // seconds
constexpr float kRemarkHeard = 15;                           // metres

constexpr uint32_t kWomensLevels[] = {0x07000002, 0x07000003};
constexpr uint32_t kWomen[] = {0x05000034, 0x0500002B};  // the bath girls, and the servants
constexpr uint32_t kWho = 0xC4, kState = 0xF0;          // in a character's data
// On the floor while enemies are near, and for good once frightened. She gets to the last by way of kFrightened alone
// (0x508C0), which always marks her with 0x800000 at +0x3F4: no reason to keep her silent.
constexpr uint16_t kPanics = 0xE, kFrightened = 0x12, kCowers = 0x13;
Mixed g_cries{0, {}, {0x2C7, 0x2C8, 0x2CC, 0x348, 0x349, 0x34A}};

constexpr float kNear = 2.4f, kLevelWith = 1.2f;  // metres, across the floor and up or down
constexpr float kFacing = 0.75f;                  // cosine
constexpr float kLeft = 6.0f;                     // Bond walked away: he answers no more
constexpr float kHearing = 8.0f, kOwnVoice = 1.0f;
constexpr float kPause = 0.3f, kSeenLately = 0.5f;  // seconds, between the two and since she was drawn

struct Talk {
    uint32_t kiko = 0, seen = 0;  // her object and the clock when last drawn
    uint32_t request = 0, sound = 0;  // what plays
    uint32_t answer = 0, due = 0;     // Bond's line to come
    uint32_t next = 0;                // of kExchanges
    bool held = true;                 // a press already down on arriving counts only once let go
};
Talk g_talk;
save::Keep g_keep{g_talk};

uint32_t Steps(float seconds) { return uint32_t(seconds * float(R32(kClockRate))); }

float Across(uint32_t a, uint32_t b) {
    return std::hypot(G<float>(a) - G<float>(b), G<float>(a + 8) - G<float>(b + 8));
}

bool HasSubtitle(uint32_t sound) {
    for (uint32_t i = 0; i < kSubtitleCount; i++)
        if (R32(kSubtitles + i * 8 + 4) == sound) return true;
    return game::UnusedLine(sound);
}

template <class F>
bool AnyRequest(F&& is) {
    uint32_t request = R32(kRequests);
    for (uint32_t n = 0; request && n < kMostRequests; n++, request = R32(request + kNextRequest))
        if (G<uint8_t>(request + kAskedState) < kOver && is(request, R32(request + kAskedId) & kIdMask)) return true;
    return false;
}

// a voice in Bond's ear, or one within these metres of him
bool SomeoneSpeaks(uint32_t player, float hearing) {
    return AnyRequest([&](uint32_t request, uint32_t sound) {
        if (!HasSubtitle(sound)) return false;
        return G<float>(request + kReach) >= kEverywhere || Across(request + kAskedPlace, player + kPlace) < hearing;
    });
}

// still there as a person: she is let go as the level's next stage begins
bool There(uint32_t object) {
    uint32_t o = R32(kFirstObject);
    for (uint32_t n = 0; o && n < kMostObjects; n++, o = R32(o + kNext))
        if (o == object) return G<uint8_t>(o + kType) == kPerson && R32(o + kData);
    return false;
}

bool Say(X86Context& ctx, uint32_t sound, uint32_t who) {
    const X86Context before = ctx;
    const uint32_t level = game::Bits(kLevelFull);
    const uint32_t request = kernel::CallGuest(ctx, kPlayAt, {sound, who + kPlace, level, level, level, 0, 0, 0});
    ctx = before;
    game::ForgetSpeakAs();
    if (!request) return false;
    g_talk.request = request, g_talk.sound = sound;
    LOGI("the exchange: line %X", sound);
    return true;
}

bool ActionHeld() {
    constexpr uint32_t kPlayer1Action = 0x1FE7D4 + 14;  // the controller's state bits (piano.cpp)
    constexpr uint8_t kHeld = 1;
    if (input::KeyboardPlayer() == 0 && (input::ActionKey() & kHeld)) return true;
    return G<uint8_t>(kPlayer1Action) & kHeld;
}

bool InFrontOf(uint32_t player, uint32_t who) {
    const float x = G<float>(who + kPlace) - G<float>(player + kPlace), z = G<float>(who + kPlace + 8) - G<float>(player + kPlace + 8);
    const float away = std::hypot(x, z), ax = G<float>(player + kAhead), az = G<float>(player + kAhead + 8);
    if (away > kNear || std::abs(G<float>(who + kPlace + 4) - G<float>(player + kPlace + 4)) > kLevelWith) return false;
    return x * ax + z * az >= kFacing * away * std::hypot(ax, az);
}

bool Speaks(uint32_t who) {
    const uint32_t says = R32(R32(who + kData) + kSays);
    // what they said last stays noted, and its place in the list may be another sound's since
    return says && AnyRequest([=](uint32_t request, uint32_t) {
        return request == says && Across(request + kAskedPlace, who + kPlace) < kOwnVoice;
    });
}

// her own talk to Bond goes on after ours
void HoldHerTalk(uint32_t kiko) {
    const uint32_t data = R32(kiko + kData);
    if (G<uint16_t>(data + kDoes) != kTalksToBond || R32(data + kStep) >= kSteps) return;
    W32(data + kDue, std::max(R32(data + kDue), R32(kClock) + Steps(1)));
}

bool MenuUp() {
    constexpr uint32_t kRecords = 0x25F1D0, kRecordSize = 0x1D8, kRecordCount = 5, kRecordKind = 0x1B4;
    for (uint32_t i = 0; i < kRecordCount; i++)
        if (R32(kRecords + i * kRecordSize + kRecordKind)) return true;
    return false;
}

const char* OurSubtitle(uint32_t sound) {
    const auto ours = std::ranges::find(kOurs, sound, &Subtitle::sound);
    return ours == std::end(kOurs) ? nullptr : ours->text;
}

uint32_t NextOf(Mixed& lines) {
    static std::mt19937 random{std::random_device{}()};
    static uint32_t last = 0;
    if (lines.left.empty()) {
        lines.left = lines.takes;
        std::ranges::shuffle(lines.left, random);
        if (lines.left.back() == last) std::swap(lines.left.front(), lines.left.back());
    }
    last = lines.left.back();
    lines.left.pop_back();
    return last;
}

bool Panics(uint32_t woman) {
    const uint16_t state = G<uint16_t>(R32(woman + kData) + kState);
    return state == kPanics || state == kFrightened || state == kCowers;
}

// spoken by someone there, with no talk of the game's for their mouth
bool WithoutTalk(uint32_t sound) {
    constexpr uint32_t kLines[] = {kHerView, 0x1BE, kMarksmanship, kDamages, kFirstWife, kAiming};
    return std::ranges::find(kLines, sound) != std::end(kLines) || game::WomansCry(sound);
}

bool Alone(uint32_t player) { return player && G<uint8_t>(player + kType) == kAlive && !R32(kMultiplayer); }

// the action button beside one of Mayhew's women
void WomenFrame(X86Context& ctx) {
    static bool was = true;
    const uint32_t player = R32(kPlayer);
    if (std::ranges::find(kWomensLevels, R32(kLevel)) == std::end(kWomensLevels) || !Alone(player)) {
        was = true;
        return;
    }
    const bool held = ActionHeld(), pressed = held && !was;
    was = held;
    if (!pressed || MenuUp() || R32(kCutscene)) return;
    constexpr uint32_t kHealth = 0x90, kFlags = 0xCC, kHidden = 0x30;
    uint32_t nearest = 0, o = R32(kFirstObject);
    for (uint32_t n = 0; o && n < kMostObjects; n++, o = R32(o + kNext)) {
        const uint32_t data = R32(o + kData);
        if (G<uint8_t>(o + kType) != kPerson || !data || std::ranges::find(kWomen, R32(data + kWho)) == std::end(kWomen)) continue;
        if (R32(o + kFlags) & kHidden || G<float>(data + kHealth) <= 0 || !Panics(o) || !InFrontOf(player, o)) continue;
        if (!nearest || Across(o + kPlace, player + kPlace) < Across(nearest + kPlace, player + kPlace)) nearest = o;
    }
    if (!nearest || Speaks(nearest)) return;
    if (AnyRequest([](uint32_t, uint32_t sound) { return game::WomansCry(sound); })) return;  // one is still heard
    const uint32_t cry = NextOf(g_cries), level = game::Bits(kLevelFull);
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kPlayAt, {cry, nearest + kPlace, level, 0, 0, 0, 0, 0});  // with the reach it has
    ctx = before;
    LOGI("lines: a woman's %X", cry);
}

}  // namespace

bool game::WomansCry(uint32_t sound) { return std::ranges::find(g_cries.takes, sound) != g_cries.takes.end(); }

bool game::AnyoneSpeaks(uint32_t except) {
    return AnyRequest([except](uint32_t request, uint32_t sound) { return request != except && HasSubtitle(sound); });
}

bool game::WaiterOffers(X86Context& ctx, uint32_t waiter) {
    constexpr PcLine kOffers[] = {PcLine::WaiterHelp, PcLine::WaiterDrink, PcLine::WaiterAnything};
    static uint32_t next = 0;
    static save::Keep keep{next};
    const uint32_t player = R32(kPlayer);
    if (!HasPcLines() || !player || !waiter || R32(kLevel) != kPartyLevel || SomeoneSpeaks(player, kHearing)) return false;
    SpeakNextAs(kHerView, kOffers[next]);
    const X86Context before = ctx;
    const uint32_t level = Bits(kLevelFull), request = kernel::CallGuest(ctx, kPlayAt, {kHerView, waiter + kPlace, level, 0, 0, 0, 0, 0});
    ctx = before;
    ForgetSpeakAs();
    if (request) next = (next + 1) % uint32_t(std::size(kOffers));
    return request;
}

bool game::UnusedLine(uint32_t sound) { return OurSubtitle(sound) != nullptr; }
const char* game::UnusedLineWords(uint32_t sound) { return OurSubtitle(sound); }

uint32_t game::AskedLine(uint32_t sound) {
    if (std::ranges::find(kHideWeapons, sound) != std::end(kHideWeapons)) return kHideWeapons[0];
    if (std::ranges::find(kGuards, sound) != std::end(kGuards)) return kGuards[0];
    return sound;
}

// a request for a sound is made, its number in eax and the request returned there: M's lines go by turns, others mixed
X86_EXTERN_FUNC(__imp__sub_000CB750);
X86_FUNC(sub_000CB750) {
    const uint32_t sound = uint32_t(ctx.eax) & kIdMask, marks = uint32_t(ctx.eax) & ~kIdMask;
    bool talk = false;
    if (!R32(kMultiplayer)) {
        talk = game::SpeakAsWaits(sound) || WithoutTalk(sound);
        game::SpokenLineAsked(sound);
        game::DrakeLineAsked(sound);
        for (Mixed& lines : g_mixed) {
            if (lines.level != R32(kLevel) || std::ranges::find(lines.asked, sound) == lines.asked.end()) continue;
            ctx.eax = NextOf(lines) | marks;
            LOGI("lines: %X for %X", uint32_t(ctx.eax) & kIdMask, sound);
            const bool same = (uint32_t(ctx.eax) & kIdMask) == sound;
            __imp__sub_000CB750(ctx, base);
            if (!same) game::MouthSays(uint32_t(ctx.eax));  // the game's talk is the asked one's
            return;
        }
    }
    if ((sound != kHideWeapons[0] && sound != kGuards[0]) || R32(kLevel) != kPartyLevel || R32(kMultiplayer)) {
        __imp__sub_000CB750(ctx, base);
        if (talk) game::MouthSays(uint32_t(ctx.eax));
        return;
    }
    const bool hide = sound == kHideWeapons[0];
    const std::span<const uint32_t> takes = hide ? kHideWeapons : kGuards;
    uint32_t& last = hide ? game::Opt().exchange_weapons_line : game::Opt().exchange_guards_line;
    const uint32_t now = last % uint32_t(takes.size());
    ctx.eax = takes[now] | marks;
    __imp__sub_000CB750(ctx, base);
    if (!ctx.eax) return;
    last = now + 1;
    app::Save();
    LOGI("the exchange: M's line %X", takes[now]);
}

// a person says a line: (person, line, over another, with its script if any, or as a sound alone)
X86_EXTERN_FUNC(__imp__sub_00037530);
X86_FUNC(sub_00037530) {
    static uint32_t last = 0;
    static save::Keep keep{last};
    const uint32_t args = uint32_t(ctx.esp) + 4, line = R32(args + 4), player = R32(kPlayer), now = R32(kClock);
    if ((line == kHeIsArmed || line == kSendBackup) && R32(kLevel) == kPartyLevel && !R32(kMultiplayer))
        W32(args + 12, 1), W32(args + 16, 1);
    if (line < kFirstRemark || line > kLastRemark || R32(kLevel) != kMayhewsHouse || R32(kMultiplayer) || !player)
        return __imp__sub_00037530(ctx, base);
    if (last > now) last = 0;  // the clock began again
    const uint32_t speaker = R32(args), data = R32(speaker + 4);
    if ((last && now - last < Steps(kBetweenRemarks)) || R32(data + kFace) || Speaks(R32(speaker)) ||
        Across(R32(speaker) + kPlace, player + kPlace) > kRemarkHeard)
        return kernel::Return(ctx, 0, 0);
    if (g_remarks.takes.empty())
        for (uint32_t i = 0; i < std::size(kRemarks); i++)
            if (!kRemarks[i].pc || game::HasPcLines()) g_remarks.takes.push_back(i);
    const uint32_t which = NextOf(g_remarks);
    const Remark& remark = kRemarks[which];
    if (remark.pc) game::SpeakNextAs(remark.sound, remark.line);
    else game::ForgetSpeakAs();
    // As a sound alone: the disc has no talks for these, and asked for one the game says each line only the first time.
    // The one before stays noted as his, so over another.
    W32(args + 4, remark.row), W32(args + 8, 1), W32(args + 12, 1), W32(args + 16, 0);
    __imp__sub_00037530(ctx, base);
    if (ctx.eax || R32(data + kFace)) {
        last = now;
        LOGI("lines: Mayhew's remark %u", which);
        return;
    }
    g_remarks.left.push_back(which);  // not said: the next time
    game::ForgetSpeakAs();
}

void game::SawKiko(uint32_t object) {
    if (R32(kLevel) != kPartyLevel || G<uint8_t>(object + kType) != kPerson) return;
    g_talk.kiko = object, g_talk.seen = R32(kClock);
}

void game::ExchangeLinesFrame(X86Context& ctx) {
    WomenFrame(ctx);
    const uint32_t player = R32(kPlayer);
    if (R32(kLevel) != kPartyLevel || R32(kMultiplayer) || !player || G<uint8_t>(player + kType) != kAlive) {
        g_talk = {.next = g_talk.next};
        return;
    }
    const bool held = ActionHeld(), pressed = held && !g_talk.held;
    g_talk.held = held;
    if (!g_talk.kiko) return;
    if (!There(g_talk.kiko)) {
        g_talk.kiko = g_talk.request = g_talk.answer = 0;
        return;
    }
    const uint32_t now = R32(kClock);
    if (g_talk.request) {
        HoldHerTalk(g_talk.kiko);
        if (AnyRequest([](uint32_t request, uint32_t sound) { return request == g_talk.request && sound == g_talk.sound; })) return;
        g_talk.request = 0;
        g_talk.due = now + Steps(kPause);
    }
    if (R32(kCutscene)) g_talk.answer = 0;
    if (MenuUp() || R32(kCutscene)) return;
    if (g_talk.answer) {
        HoldHerTalk(g_talk.kiko);
        if (now < g_talk.due) return;
        if (Across(player + kPlace, g_talk.kiko + kPlace) < kLeft && !SomeoneSpeaks(player, 0)) Say(ctx, g_talk.answer, player);
        g_talk.answer = 0;
        return;
    }
    if (!pressed || G<uint8_t>(kPartyOver) || now - g_talk.seen > Steps(kSeenLately)) return;
    if (!InFrontOf(player, g_talk.kiko) || Speaks(g_talk.kiko) || SomeoneSpeaks(player, kHearing)) return;
    if (kExchanges[g_talk.next].pc && !game::HasPcLines()) g_talk.next = 0;  // the PC's come last
    const Exchange& exchange = kExchanges[g_talk.next];
    if (exchange.pc) game::SpeakNextAs(exchange.hers, exchange.line);
    if (!Say(ctx, exchange.hers, g_talk.kiko)) return;
    HoldHerTalk(g_talk.kiko);
    g_talk.answer = exchange.his;
    g_talk.next = (g_talk.next + 1) % std::size(kExchanges);
}

// a line starts and its subtitle with it, the sound in ecx
X86_EXTERN_FUNC(__imp__sub_000CBD10);
X86_FUNC(sub_000CBD10) {
    const uint32_t sound = uint32_t(ctx.ecx);
    float seconds = G<float>(kSoundTable + sound * kSoundSize + kSeconds);
    const char* pc = game::SpokenAsWords(sound, seconds);
    const char* ours = pc ? pc : OurSubtitle(sound);
    if (!ours) return __imp__sub_000CBD10(ctx, base);
    if (R32(kSubtitlesOn)) {
        constexpr uint32_t kMost = 256;
        static const uint32_t text = mem::AllocSystem(kMost);
        const std::string line = game::GameText(ours).substr(0, kMost - 1);
        std::copy_n(line.c_str(), line.size() + 1, &G<char>(text));
        const X86Context before = ctx;
        kernel::CallGuest(ctx, kMessage, {0xFFFFFFFF, 0xFF, kSubtitleKind, text, 0, uint32_t(seconds * kShown * kFrames)});
        ctx = before;
    }
    kernel::Return(ctx, 0, 0);
}

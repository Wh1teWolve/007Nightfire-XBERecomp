// The screens are textures of the levels, found by their names and pointed at larger ones of ours (drawn_texture.h), which
// a thread draws while they are in view. The game shows a white Q, a quad with a texture of its own, over a computer's
// screen from the moment the Q-Worm touches it: that one is made clear, and our screen brings Q's sign at the end.
#include "game/terminal_screens.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <iterator>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "common/match_slots.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "game/code_page.h"
#include "game/drawn_texture.h"
#include "game/terminal_art.h"
#include "game/mission_time.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using game::paint::Image;
using game::terminal_art::Scene;
using kernel::G;
using kernel::R16;
using kernel::R32;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kPlayerObject = 0x1F6654;
constexpr uint32_t kLevel = 0x1F658C;
constexpr uint32_t kObjects = 0x1DF34C;  // the first of the level's
constexpr uint32_t kNextObject = 0x14, kMiddle = 0x54, kType = 0xDB, kObjectData = 0xBC, kObjectState = 0xD0;

// a computer that is used, or that takes the Q-Worm
constexpr uint8_t kComputer = 0x49;
constexpr uint32_t kCodeIndex = 0, kTakesUse = 4, kTakesWorm = 5;  // in its data
constexpr uint32_t kCodes = 0x29AAF8, kCodeSize = 5;               // the locks' codes: four digits, then if it is known
constexpr uint32_t kCodeKnown = 4;

constexpr uint32_t kMode = 0x26003C, kEspionage = 0x20000100;  // the match's mode
constexpr uint16_t kHasBlueprint = 2;                          // in a player's flags

Image Clear(const Scene&) { return {8, 8, std::vector<uint32_t>(64)}; }

struct Kind {
    const char* name;
    Image (*draw)(const Scene&);
    uint32_t width, height;
    int each;  // milliseconds between two of its pictures; 0 for one that is still
    uint32_t only = 0;  // the level with it, when others may have another of the name
};
constexpr uint32_t kSide = game::terminal_art::kSide;
constexpr uint32_t kPenWide = game::terminal_art::kPenWide, kPenTall = game::terminal_art::kPenTall;
constexpr uint32_t kEquinox = 0x0700001B;
constexpr Kind kKinds[] = {
    {"ICE_compdesktop", game::terminal_art::Desktop, kSide, kSide, 33},
    {"glass_EMAIL_mock2", game::terminal_art::Mail, kSide, kSide, 50},
    {"glass_phoenix_compscreen", game::terminal_art::Phoenix, kSide, kSide, 50},
    {"ICE_screen", game::terminal_art::Maker, kSide, kSide, 66},
    {"ICE_ScreenCamera", game::terminal_art::Cameras, kSide, kSide, 50},
    {"ice_terminal_screenanim", game::terminal_art::Console, kSide, kSide, 33},
    {"Keypad", game::terminal_art::Keys, 128, 256, 0},
    {"Q", Clear, 8, 8, 0},
    {"GLASS_screentwo", game::terminal_art::Orbit, kSide, kSide, 50, kEquinox},
    {"GLASS_screen", game::terminal_art::Target, kSide, kSide, 50, kEquinox},
    // the bases' computers in a match, and Phoenix Base's, which has Equinox's two under other names
    {"GENERIC_Screenred", game::terminal_art::PhoenixBase, kSide, kSide, 50},
    {"GENERIC_Screenblue", game::terminal_art::Mi6Base, kSide, kSide, 50},
    {"GENERIC_screentwo", game::terminal_art::Orbit, kSide, kSide, 50},
    {"GENERIC_screen", game::terminal_art::Target, kSide, kSide, 50},
    // Sub Pen's by the pens, twice as wide as tall: a submarine in its berth, and the sonar, in each side's colours
    {"GENERIC_sub", game::terminal_art::Mi6Berth, kPenWide, kPenTall, 50},
    {"GENERIC_subRED", game::terminal_art::PhoenixBerth, kPenWide, kPenTall, 50},
    {"GENERIC_subcharts", game::terminal_art::Mi6Sonar, kPenWide, kPenTall, 50},
    {"GENERIC_subchartsRED", game::terminal_art::PhoenixSonar, kPenWide, kPenTall, 50},
};
constexpr size_t kScreens = std::size(kKinds);
constexpr size_t kDesktop = 0, kKeypad = 6, kSign = 7;  // above

game::FoundTexture g_found[kScreens];
save::Keep g_keep{g_found};
game::OwnPixels g_own[kScreens];  // for good

// what the level's computers are doing
struct Computers {
    uint32_t level = 0;
    bool met = false;    // the one that takes the Q-Worm has been seen without it
    float hack = -1;     // seconds since it was put in
    uint32_t used = 0;   // the one in reach with a code that is known
    float opened = -1;
};
Computers g_computers;
save::Keep g_keep_computers{g_computers};

struct Artist {
    std::mutex lock;
    std::condition_variable wake;
    Scene scene;
    struct {
        bool wanted = false, fresh = false;
        std::vector<uint32_t> texels;
    } screens[kScreens];
    std::once_flag started;
};

Artist& TheArtist() {
    static Artist* artist = new Artist;  // its thread outlives the program's own variables
    return *artist;
}

void Draw() {
    Artist& a = TheArtist();
    for (size_t last = 0;;) {
        Scene scene;
        {
            std::unique_lock l(a.lock);
            a.wake.wait(l, [&] { return std::ranges::any_of(a.screens, [](auto& s) { return s.wanted; }); });
            do last = (last + 1) % kScreens;
            while (!a.screens[last].wanted);
            scene = a.scene;
        }
        std::vector<uint32_t> texels = game::Texels(kKinds[last].draw(scene));
        std::lock_guard l(a.lock);
        a.screens[last].texels = std::move(texels);
        a.screens[last].fresh = true, a.screens[last].wanted = false;
    }
}

float Away(uint32_t object, uint32_t other) {
    float sum = 0;
    for (uint32_t i = 0; i < 12; i += 4) {
        float d = G<float>(object + kMiddle + i) - G<float>(other + kMiddle + i);
        sum += d * d;
    }
    return std::sqrt(sum);
}

void Watch(float dt) {
    constexpr float kReach = 3, kLongAgo = 1000;
    constexpr int kMostObjects = 4000;
    Computers& c = g_computers;
    uint32_t level = R32(kLevel), player = R32(kPlayerObject);
    if (c.level != level) c = {}, c.level = level;
    if (c.hack >= 0) c.hack = std::min(c.hack + dt, kLongAgo);
    if (c.opened >= 0) c.opened = std::min(c.opened + dt, kLongAgo);
    uint32_t used = 0;
    int count = 0;
    for (uint32_t o = R32(kObjects); o && count < kMostObjects; o = R32(o + kNextObject), count++) {
        if (G<uint8_t>(o + kType) != kComputer) continue;
        uint32_t data = R32(o + kObjectData);
        if (!data) continue;
        if (G<uint8_t>(data + kTakesWorm)) {
            bool in = G<int16_t>(o + kObjectState) > 0;
            if (!in) c.met = true, c.hack = -1;
            if (in && c.hack < 0) c.hack = c.met ? 0 : kLongAgo;
        }
        uint32_t code = kCodes + R16(data + kCodeIndex) * kCodeSize;
        if (G<uint8_t>(data + kTakesUse) && G<uint8_t>(code + kCodeKnown) && player && Away(o, player) < kReach) used = o;
    }
    if (used != c.used) c.used = used, c.opened = used ? 0.0f : -1.0f;
}

Scene Now(double time) {
    Scene s;
    s.time = time;
    s.hack = g_computers.hack;
    if (g_computers.used) {
        s.opened = g_computers.opened;
        std::memcpy(s.code, &G<char>(kCodes + R16(R32(g_computers.used + kObjectData) + kCodeIndex) * kCodeSize), 4);
    }
    game::TimeOfDay shown = game::ShownTime();
    s.hour = shown.hour, s.minute = shown.minute;
    if (R32(kMode) == kEspionage) {  // a side's blueprint is taken while one of the other side holds it
        for (uint32_t i = 0; i < match_slots::kAll; i++) {
            if (!R32(match_slots::kObjects + i * match_slots::kSize)) continue;
            if (!(G<uint16_t>(match_slots::kScores + 0x26 + i * match_slots::kSize) & kHasBlueprint)) continue;
            uint32_t team = R32(match_slots::kTeams + i * match_slots::kSize);
            if (team < 2) s.taken[1 - team] = true;
        }
    }
    return s;
}

// the level's textures, looked for now and then; those a level took with it are not there any more
void FindAll(Clock::time_point now) {
    constexpr std::chrono::milliseconds kEach{400};
    static Clock::time_point next;
    static uint32_t level = 0;
    bool look = now >= next || level != R32(kLevel);
    if (look) next = now + kEach, level = R32(kLevel);
    for (size_t i = 0; i < kScreens; i++) {
        if (game::StillThere(g_found[i], kKinds[i].name)) continue;
        g_found[i] = {};
        if (look && (!kKinds[i].only || kKinds[i].only == level)) game::FindTexture(g_found[i], kKinds[i].name);
    }
}

}  // namespace

void game::UpdateTerminalScreens() {
    Clock::time_point now = Clock::now();
    static const Clock::time_point start = now;
    static Clock::time_point last = now;
    float dt = std::min(std::chrono::duration<float>(now - std::exchange(last, now)).count(), 0.1f);
    CountTextureFrame();
    FindAll(now);
    if (!Opt().modern_terminals) {
        for (size_t i = 0; i < kScreens; i++) {
            if (g_found[i].record && g_own[i].data) PointTexture(g_found[i], g_own[i], false);
        }
        return;
    }
    if (std::ranges::none_of(g_found, [](const FoundTexture& f) { return f.record != 0; })) return;
    if (g_found[kKeypad].record) PrepareCodePage();
    Watch(dt);
    Scene scene = Now(std::chrono::duration<double>(now - start).count());
    Artist& a = TheArtist();
    std::call_once(a.started, [] { std::thread(Draw).detach(); });
    static Clock::time_point due[kScreens];
    static bool drawn[kScreens];
    std::lock_guard l(a.lock);
    a.scene = scene;
    for (size_t i = 0; i < kScreens; i++) {
        const Kind& k = kKinds[i];
        auto& s = a.screens[i];
        if (i == kSign && !g_found[kDesktop].record) continue;
        if (!g_found[i].record || !MakePixels(g_own[i], k.width, k.height)) continue;
        if (std::exchange(s.fresh, false)) PutPixels(g_own[i], g_found[i], s.texels), drawn[i] = true;
        if (!drawn[i] || (k.each && now >= due[i] && TextureSeen(g_found[i]))) {
            if (!s.wanted) due[i] = now + std::chrono::milliseconds(k.each);
            s.wanted = true;
        }
        if (drawn[i]) PointTexture(g_found[i], g_own[i], true);
    }
    a.wake.notify_one();
}

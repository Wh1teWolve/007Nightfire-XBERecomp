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
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "common/match_slots.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "game/code_page.h"
#include "game/control_room.h"
#include "game/countdown_screens.h"
#include "game/drawn_texture.h"
#include "game/terminal_art.h"
#include "game/turned_screens.h"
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
    uint32_t until = 0;  // and the last of a run of them that has it, after only
    int shows = -1;      // another's, whose pixels it shows: it is not drawn itself
};
constexpr uint32_t kSide = game::terminal_art::kSide;
constexpr uint32_t kPenAtlas = game::terminal_art::kPenAtlas;
constexpr uint32_t kSubPen = 0x07000025;
constexpr int kPenBlue = 14, kPenRed = 15;  // below
constexpr uint32_t kEquinox = 0x0700001B;
constexpr uint32_t kChainReaction = 0x0700000C, kChainReactionEnd = 0x07000010;
constexpr uint32_t kIceScreen = 0x0700000B, kIceScreenEnd = 0x07000011;
constexpr uint32_t kDoubleCross = 0x07000001, kDoubleCrossEnd = 0x07000004;  // its four parts
constexpr Kind kKinds[] = {
    {"ICE_compdesktop", game::terminal_art::Desktop, kSide, kSide, 33},
    {"glass_EMAIL_mock2", game::terminal_art::Mail, kSide, kSide, 50},
    {"glass_phoenix_compscreen", game::terminal_art::Phoenix, kSide, kSide, 50},
    {"ICE_screen", game::terminal_art::Maker, kSide, kSide, 66, kIceScreen, kIceScreenEnd},  // Countdown's: countdown_screens.h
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
    // Sub Pen's bases: each side's consoles show one atlas of their screens through both its textures, their quads
    // pointed at its regions (PointPenScreens)
    {"GENERIC_sub", game::terminal_art::Mi6PenAtlas, kPenAtlas, kPenAtlas, 100, kSubPen},
    {"GENERIC_subRED", game::terminal_art::PhoenixPenAtlas, kPenAtlas, kPenAtlas, 100, kSubPen},
    {"GENERIC_subcharts", Clear, kPenAtlas, kPenAtlas, 0, kSubPen, 0, kPenBlue},
    {"GENERIC_subchartsRED", Clear, kPenAtlas, kPenAtlas, 0, kSubPen, 0, kPenRed},
    // Double Cross's radio and communications rooms and the bunker's radio desk; other levels have pictures of these
    // names too, which stay as they are
    {"GENERIC_worldsmall", game::terminal_art::WorldMap, 512, 256, 50, kDoubleCross, kDoubleCrossEnd},
    {"GENERIC_greenscreen", game::terminal_art::Receiver, 256, 256, 50, kDoubleCross, kDoubleCrossEnd},
    {"GLASS_crop", game::terminal_art::Tuner, 128, 128, 100, kDoubleCross, kDoubleCrossEnd},
    {"GENERIC_video", game::terminal_art::Recorder, 256, 128, 100, kDoubleCross, kDoubleCrossEnd},
    {"GENERIC_turqscreen", game::terminal_art::Remote, 256, 256, 100, kDoubleCross, kDoubleCrossEnd},
    // Phoenix's building: its plan on the monitors, the table and the kiosks, one name in its offices, another above
    {"GLASS_LightBoxtop", game::terminal_art::FloorPlan, kSide, kSide, 66},
    {"ICE_lightboxtop", game::terminal_art::FloorPlan, kSide, kSide, 66},
    {"GLASS_greenscreen", game::terminal_art::GreenPanel, 128, 128, 200},
    // Chain Reaction: the power units, in the yard and in the warehouse, and the laptop
    {"GENERIC_batpanel01b", game::terminal_art::PowerPanel, 512, 256, 66},
    {"GLASS_laptop", game::terminal_art::SitePlan, kSide, kSide, 66, kChainReaction, kChainReactionEnd},
};
constexpr size_t kScreens = std::size(kKinds);
constexpr size_t kDesktop = 0, kKeypad = 6, kSign = 7;  // above
static_assert(std::string_view(kKinds[kPenBlue].name) == "GENERIC_sub" && std::string_view(kKinds[kPenRed].name) == "GENERIC_subRED");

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
bool FindAll(Clock::time_point now) {
    constexpr std::chrono::milliseconds kEach{400};
    static Clock::time_point next;
    static uint32_t level = 0;
    bool look = now >= next || level != R32(kLevel);
    if (look) next = now + kEach, level = R32(kLevel);
    for (size_t i = 0; i < kScreens; i++) {
        const Kind& k = kKinds[i];
        uint32_t now_in = R32(kLevel);
        bool here = !k.only || now_in == k.only || (k.until && now_in >= k.only && now_in <= k.until);
        if (here && game::StillThere(g_found[i], k.name)) continue;
        g_found[i] = {};
        if (look && here) game::FindTexture(g_found[i], k.name);
    }
    return look;
}

// ---- Sub Pen's console screens: each quad's corners pointed at its region of its side's atlas, upright, in place of
// the slice of the game's picture it had; the game's own corners again when ours are not shown

constexpr uint32_t kMeshes = 0x2A0E68;  // the loaded meshes' records
constexpr uint32_t kMeshCount = 0x800;
constexpr uint32_t kMeshMagic = 0x0645584B;  // "KXE" 6
constexpr uint32_t kMeshVertexCount = 8, kMeshName = 0x2C, kNameSize = 0x20, kMeshVertices = 0x60;
constexpr uint32_t kVertexSize = 28, kVertexUV = 0x14;  // of a mesh without bones

struct PenModel {
    const char* name;
    uint32_t vertices;
};
constexpr PenModel kPenModels[] = {{"Clongsilverpanel", 684}, {"Clongsilverpanel1", 527}, {"Csilverpanel", 199}, {"Csilverpanel2", 191},
                                   {"b4comdesk", 199},        {"b4comdesk1", 183},        {"b4comdesk2", 520},   {"b4comdesk3", 684}};
constexpr size_t kPenQuads = std::size(game::terminal_art::kPenScreens);

struct PenQuad {
    uint32_t mesh = 0;
    float own[4][2] = {};  // the game's corners
};
PenQuad g_pen[kPenQuads];
save::Keep g_keep_pen{g_pen};
bool g_pen_was[2];

bool IsPenModel(uint32_t record, const PenModel& m) {
    return record >= mem::kContiguousBase && mem::IsCommitted(record) && R32(record) == kMeshMagic &&
           R32(record + kMeshVertexCount) == m.vertices && !std::strncmp(&G<char>(record + kMeshName), m.name, kNameSize);
}

const PenModel* ModelNamed(const char* name) {
    for (const PenModel& m : kPenModels) {
        if (!std::strcmp(m.name, name)) return &m;
    }
    return nullptr;
}

float& Uv(uint32_t mesh, uint32_t vertex, int axis) { return G<float>(mesh + kMeshVertices + vertex * kVertexSize + kVertexUV + axis * 4); }

// its region's corner for each of the quad's vertices, half a texel in
void Wanted(const game::terminal_art::PenScreen& p, float out[4][2]) {
    const game::terminal_art::PenRegion& r = game::terminal_art::kPenRegions[size_t(p.panel)];
    constexpr float kSide = float(kPenAtlas);
    for (int v = 0; v < 4; v++) {
        bool right = p.corners >> (v * 2) & 1, foot = p.corners >> (v * 2) & 2;
        out[v][0] = (float(r.x) + (right ? float(r.w) - 0.5f : 0.5f)) / kSide;
        out[v][1] = (float(r.y) + (foot ? float(r.h) - 0.5f : 0.5f)) / kSide;
    }
}

// on[0] for MI6's side, on[1] for Phoenix's: whether that side's atlas is shown
void PointPenScreens(const bool on[2]) {
    bool here = R32(kLevel) == kSubPen;
    uint32_t found[std::size(kPenModels)] = {};
    for (size_t i = 0; i < kPenQuads; i++) {
        const game::terminal_art::PenScreen& p = game::terminal_art::kPenScreens[i];
        const PenModel* model = ModelNamed(p.model);
        PenQuad& q = g_pen[i];
        if (!model) continue;
        bool want = here && on[p.model[0] == 'b' ? 1 : 0];  // Phoenix's are the b4comdesks
        if (q.mesh && !IsPenModel(q.mesh, *model)) q = {};
        if (!q.mesh && want) {
            size_t which = size_t(model - kPenModels);
            for (uint32_t m = 0; m < kMeshCount && !found[which]; m++) {
                uint32_t mesh = R32(kMeshes + m * 4);
                if (IsPenModel(mesh, *model)) found[which] = mesh;
            }
            if (!found[which]) continue;
            q.mesh = found[which];
            for (int v = 0; v < 4; v++)
                for (int a = 0; a < 2; a++) q.own[v][a] = Uv(q.mesh, p.first + v, a);
        }
        if (!q.mesh) continue;
        float ours[4][2];
        Wanted(p, ours);
        bool now = true;
        for (int v = 0; v < 4; v++)
            for (int a = 0; a < 2; a++) now = now && Uv(q.mesh, p.first + v, a) == ours[v][a];
        if (now == want) continue;
        if (want) {  // a level loaded again has the game's corners back in the same place
            for (int v = 0; v < 4; v++)
                for (int a = 0; a < 2; a++) q.own[v][a] = Uv(q.mesh, p.first + v, a);
        }
        for (int v = 0; v < 4; v++)
            for (int a = 0; a < 2; a++) Uv(q.mesh, p.first + v, a) = want ? ours[v][a] : q.own[v][a];
        if (!want) q = {};
    }
}

// ---- the other levels' screens that are not upright (turned_screens.h), while ours are shown

constexpr size_t kTurned = std::size(game::terminal_art::kTurnedScreens);
PenQuad g_turned[kTurned];
save::Keep g_keep_turned{g_turned};

bool IsTurnedModel(uint32_t record, const game::terminal_art::TurnedScreen& t) { return IsPenModel(record, {t.model, t.vertices}); }

void TurnScreens(const bool shown[kScreens], bool on) {
    bool want[kTurned], missing = false;
    for (size_t i = 0; i < kTurned; i++) {
        const game::terminal_art::TurnedScreen& t = game::terminal_art::kTurnedScreens[i];
        PenQuad& q = g_turned[i];
        want[i] = false;
        for (size_t k = 0; k < kScreens && !want[i]; k++) want[i] = shown[k] && std::string_view(kKinds[k].name) == t.texture;
        want[i] = want[i] || (on && std::string_view(t.texture) == "GENERIC_keypad");
        want[i] = want[i] && (!t.level || t.level == R32(kLevel));
        if (q.mesh && !IsTurnedModel(q.mesh, t)) q = {};
        missing |= want[i] && !q.mesh;
    }
    for (uint32_t m = 0; missing && m < kMeshCount; m++) {
        uint32_t mesh = R32(kMeshes + m * 4);
        if (mesh < mem::kContiguousBase || !mem::IsCommitted(mesh) || R32(mesh) != kMeshMagic) continue;
        for (size_t i = 0; i < kTurned; i++) {
            const game::terminal_art::TurnedScreen& t = game::terminal_art::kTurnedScreens[i];
            if (want[i] && !g_turned[i].mesh && R32(mesh + kMeshVertexCount) == t.vertices && IsTurnedModel(mesh, t)) g_turned[i].mesh = mesh;
        }
    }
    for (size_t i = 0; i < kTurned; i++) {
        const game::terminal_art::TurnedScreen& t = game::terminal_art::kTurnedScreens[i];
        PenQuad& q = g_turned[i];
        if (!q.mesh) continue;
        bool now = true;
        for (int v = 0; v < 4; v++)
            for (int a = 0; a < 2; a++) now = now && Uv(q.mesh, t.corners[v], a) == t.uv[v][a];
        for (int v = 0; v < 4 && now != want[i]; v++) {
            for (int a = 0; a < 2; a++) {
                float& uv = Uv(q.mesh, t.corners[v], a);
                if (want[i]) q.own[v][a] = uv;
                uv = want[i] ? t.uv[v][a] : q.own[v][a];
            }
        }
        if (!want[i]) q = {};
    }
}

}  // namespace

void game::UpdateTerminalScreens() {
    Clock::time_point now = Clock::now();
    static const Clock::time_point start = now;
    static Clock::time_point last = now;
    float dt = std::min(std::chrono::duration<float>(now - std::exchange(last, now)).count(), 0.1f);
    CountTextureFrame();
    UpdateControlRoom();
    UpdateCountdownScreens();
    bool look = FindAll(now);
    static bool drawn[kScreens];
    if (!Opt().modern_terminals) {
        for (size_t i = 0; i < kScreens; i++) {
            size_t own = kKinds[i].shows >= 0 ? size_t(kKinds[i].shows) : i;
            if (g_found[i].record && g_own[own].data) PointTexture(g_found[i], g_own[own], false);
        }
        constexpr bool kOff[2] = {};
        if (look) PointPenScreens(kOff);
        constexpr bool kNone[kScreens] = {};
        if (look) TurnScreens(kNone, false);
        return;
    }
    if (std::ranges::none_of(g_found, [](const FoundTexture& f) { return f.record != 0; })) return;
    if (g_found[kKeypad].record) PrepareCodePage();
    Watch(dt);
    Scene scene = Now(std::chrono::duration<double>(now - start).count());
    Artist& a = TheArtist();
    std::call_once(a.started, [] { std::thread(Draw).detach(); });
    static Clock::time_point due[kScreens];
    bool fresh[kScreens] = {};
    std::lock_guard l(a.lock);
    a.scene = scene;
    for (size_t i = 0; i < kScreens; i++) {
        const Kind& k = kKinds[i];
        auto& s = a.screens[i];
        if (i == kSign && !g_found[kDesktop].record) continue;
        if (k.shows >= 0) {  // another's pixels, once they are drawn
            size_t own = size_t(k.shows);
            if (!g_found[i].record || !drawn[own]) continue;
            if (fresh[own]) PutPixels(g_own[own], g_found[i], {});  // only says they changed
            PointTexture(g_found[i], g_own[own], true);
            continue;
        }
        if (!g_found[i].record || !MakePixels(g_own[i], k.width, k.height)) continue;
        if (std::exchange(s.fresh, false)) PutPixels(g_own[i], g_found[i], s.texels), drawn[i] = fresh[i] = true;
        bool seen = TextureSeen(g_found[i]);
        for (size_t j = 0; j < kScreens && !seen; j++) seen = kKinds[j].shows == int(i) && g_found[j].record && TextureSeen(g_found[j]);
        if (!drawn[i] || (k.each && now >= due[i] && seen)) {
            if (!s.wanted) due[i] = now + std::chrono::milliseconds(k.each);
            s.wanted = true;
        }
        if (drawn[i]) PointTexture(g_found[i], g_own[i], true);
    }
    // the quads, once their side's atlas is in its textures
    bool pen[2] = {g_found[kPenBlue].record && drawn[kPenBlue], g_found[kPenRed].record && drawn[kPenRed]};
    if (look || pen[0] != g_pen_was[0] || pen[1] != g_pen_was[1]) PointPenScreens(pen);
    g_pen_was[0] = pen[0], g_pen_was[1] = pen[1];
    static bool shown[kScreens];
    bool changed = false;
    for (size_t i = 0; i < kScreens; i++) changed |= std::exchange(shown[i], g_found[i].record && drawn[i]) != (g_found[i].record && drawn[i]);
    if (look || changed) TurnScreens(shown, true);
    a.wake.notify_one();
}

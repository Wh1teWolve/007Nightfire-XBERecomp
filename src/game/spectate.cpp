// Watching the others: one who is out until the next round (One in the Chamber) sees, a moment after the death, the match
// from behind one still standing, and A and D (the left stick) go to the one before or after. The mouse (the right stick)
// goes round the one watched, and the camera then stays on the side it was put to until another is watched. As photo mode
// does, the view is ours only while the frame's views draw (motion_vectors.cpp's 0xDAC20), and put back after.
#include "game/spectate.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "common/guest_call.h"
#include "common/match_slots.h"
#include "common/mouse_keyboard.h"
#include "common/spectate_line.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/lan_match.h"
#include "game/level_start.h"
#include "game/round_modes.h"
#include "game/scoreboard.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
namespace slots = match_slots;

struct V {
    float x = 0, y = 0, z = 0;
    V operator+(V o) const { return {x + o.x, y + o.y, z + o.z}; }
    V operator-(V o) const { return {x - o.x, y - o.y, z - o.z}; }
    V operator*(float s) const { return {x * s, y * s, z * s}; }
};
float Dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V Cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Length(V a) { return std::sqrt(Dot(a, a)); }
V Unit(V a) {
    float l = Length(a);
    return l > 1e-6f ? a * (1 / l) : V{0, 0, 1};
}
constexpr V kUp{0, 1, 0};

// views: player 1's first, then the others'
constexpr uint32_t kViews = 0x1F661C;
constexpr uint32_t kViewRoom = 0x04, kViewZoom = 0xF4;
constexpr uint32_t kViewWorld = 0x108, kViewWorldCopy = 0x180;  // rows right, up, forward and the position
constexpr uint32_t kMatrixFloats = 16;

// rooms and rays, as photo_mode.cpp has them
constexpr uint32_t kRoomAt = 0x20C30, kScene = 0x1F6674;
constexpr uint32_t kRay = 0x2C4E0, kFreeContacts = 0x294D0, kContactPosition = 0x38;
constexpr uint32_t kSolid = 0x725;  // what stops a player; asked for in any other way a converted map has no floor

// objects
constexpr uint32_t kRoom = 0x20, kPosition = 0x24, kYaw = 0x40, kType = 0xDB;
constexpr uint8_t kPlayer = 3, kDeadPlayer = 0x12;
constexpr uint32_t kHumans = 0x260044, kStepTime = 0x17C104;
constexpr uint32_t kOwn = 0xBC, kRedEdges = 0x8F7, kRedLeft = 0x8F8;  // the controller's: the game's red edges of a hurt
// the controller's HUD: slots of 32 bytes from +8, each with its descriptor first and whether it shows at +0x1C; the
// blood that runs down the view of the dead is one of them
constexpr uint32_t kHud = 0x770, kHudSlots = 22, kSlotSize = 32, kSlotShows = 0x1C, kBloodPanel = 0x17F9A8;
constexpr uint32_t kScorePanel = 0x1812D4;  // the score at the top left, one's own
constexpr uint32_t kPlayerHealth = 0x824, kPlayerArmour = 0x840, kBotHealth = 0x90;  // a player's own, a bot's own
constexpr uint32_t kBotMost = 100;


constexpr uint32_t kActionBlock = 0x158, kTurn = 0, kStrafe = 1, kPitch = 5;  // right, left and up positive
constexpr uint8_t kPausedNow = 1;
constexpr uint32_t kPaused = 0x1F65D0;
constexpr float kPush = 0.5f;

constexpr float kAfterDeath = 1.5f;  // seconds of the game's own camera on the death first
constexpr float kBehind = 2.8f;      // metres
constexpr float kAbove = 0.9f;       // over the middle
const float kFarthest = std::hypot(kBehind, kAbove);
constexpr float kLookAbove = 0.3f;
constexpr float kFromWall = 0.3f;
constexpr float kFollow = 7, kFollowPlace = 14;  // how fast the camera turns and comes after: a part of the way each second
constexpr float kBackOff = 4;                     // m/s, away again once a wall has let go
constexpr float kPerCount = 0.04f / 57.29578f;    // radians, the mouse's, as in play
constexpr float kStickYaw = 2.6f, kStickPitch = 1.6f, kStickRest = 0.15f;  // radians a second
constexpr float kLowest = -0.5f, kHighest = 1.3f;                          // radians over the one watched

struct Watch {
    bool on = false;
    float dead = 0;
    int target = -1;
    bool placed = false;
    V middle{}, at{};  // the point it goes round, and where the camera is
    float yaw = 0, rise = 0, away = 0;
    bool turned = false;      // by the player: it no longer goes behind the one watched
    float right_sign = 1;
    float strafe = 0;  // the last frame's
    int step = 0;      // asked by the keys: -1 the one before, 1 the one after
    float camera[kMatrixFloats] = {};  // the last frame's, behind the one watched
    bool has_camera = false;
};
std::array<Watch, slots::kPeople> g_watch{};

struct Kept {
    uint32_t view = 0, room = 0;
    float zoom = 1;
    float world[kMatrixFloats] = {}, copy[kMatrixFloats] = {};
    uint32_t object = 0;  // the one watched, out of the match's list meanwhile
    int slot = -1;
};
std::array<Kept, slots::kPeople> g_kept{};

bool g_line_shown = false;
uint32_t g_level = 0;  // the level start they are of
std::array<bool, slots::kPeople> g_score_hidden{};

uint32_t ObjectIn(uint32_t slot) { return R32(slots::kObjects + slot * slots::kSize); }

V Middle(uint32_t object) {
    constexpr float kHips = 0.8f;  // a computer player's place is at its feet, a player's at its middle
    const V at = G<V>(object + kPosition);
    uint8_t type = G<uint8_t>(object + kType);
    return type == kPlayer || type == kDeadPlayer ? at : at + kUp * kHips;
}

uint32_t RoomAt(X86Context& ctx, V at) {
    static const uint32_t scratch = mem::AllocSystem(sizeof(V));
    G<V>(scratch) = at;
    const X86Context before = ctx;
    uint32_t room = kernel::CallGuest(ctx, kRoomAt, {scratch, R32(kScene)});
    ctx = before;
    return room;
}

// how far it is clear from a point along a way, up to far
float Clear(X86Context& ctx, uint32_t room, uint32_t pass, V from, V way, float far) {
    static const uint32_t scratch = mem::AllocSystem(sizeof(V) * 2 + 4);
    constexpr uint32_t kTo = sizeof(V), kOut = sizeof(V) * 2;
    G<V>(scratch) = from;
    G<V>(scratch + kTo) = from + way * (far + kFromWall);
    kernel::W32(scratch + kOut, 0);
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kRay, {scratch, scratch + kTo, room, pass, 0, scratch + kOut, 0, kSolid, 0x10});
    float clear = far;
    if (uint32_t contact = R32(scratch + kOut)) {
        clear = std::clamp(Dot(G<V>(contact + kContactPosition) - from, way) - kFromWall, 0.0f, far);
        kernel::CallGuest(ctx, kFreeContacts, {scratch + kOut});
    }
    ctx = before;
    return clear;
}

// the next one standing after the one watched, or before it
int NextTarget(X86Context& ctx, uint32_t by, int from, int step) {
    const int all = int(slots::kAll);
    const int start = from >= 0 ? from : step > 0 ? all - 1 : 0;
    for (int i = 1; i <= all; i++) {
        int slot = ((start + step * i) % all + all) % all;
        if (game::RoundModeWatchable(ctx, uint32_t(slot), by)) return slot;
    }
    return -1;
}

spectate_line::Shown LineFor(X86Context& ctx, int target) {
    const X86Context before = ctx;
    spectate_line::Shown shown{game::MatchName(ctx, uint32_t(target))};
    ctx = before;
    shown.pad = !input::KeyboardActive();
    if (!shown.pad) shown.left = input::FirstKey("strafe_left"), shown.right = input::FirstKey("strafe_right");
    return shown;
}

// a match was left, from its menu too: who was watched, and whose score panel was hidden, is gone with its level
void ForgetLastLevel() {
    const uint32_t level = game::LevelStarts();
    if (std::exchange(g_level, level) == level) return;
    g_watch = {};
    g_score_hidden = {};
    for (Kept& k : g_kept) k.view = 0;
    if (std::exchange(g_line_shown, false)) spectate_line::Hide();
}

}  // namespace

void game::SpectateFrame(X86Context& ctx) {
    ForgetLastLevel();
    const uint32_t people = std::min<uint32_t>(R32(kHumans), slots::kPeople);
    const float step = G<float>(kStepTime);
    int shown = -1;
    for (uint32_t i = 0; i < slots::kPeople; i++) {
        Watch& w = g_watch[i];
        if (i >= people || !RoundModeWaits(ctx, i)) {
            w = {};
            continue;
        }
        if ((w.dead += step) < kAfterDeath) continue;
        if (!w.on) LOGR("spectate: player %u watches the others", i);
        w.on = true;
        if (uint32_t controller = R32(ObjectIn(i) + kOwn)) {  // the death's red would cover what is watched
            G<uint8_t>(controller + kRedEdges) = 0;
            G<uint8_t>(controller + kRedLeft) = 0;
        }
        if (w.step || w.target < 0 || !RoundModeWatchable(ctx, uint32_t(w.target), i)) {
            int next = NextTarget(ctx, i, w.target, w.step ? w.step : 1);
            if (next != w.target) w.placed = false;
            w.target = next;
            w.step = 0;
        }
        if (w.target >= 0 && people == 1) shown = w.target;
    }
    if (shown >= 0) {
        spectate_line::Show(LineFor(ctx, shown));
        g_line_shown = true;
    } else if (std::exchange(g_line_shown, false)) {
        spectate_line::Hide();
    }
}

void game::SpectateKeys(const float* actions) {
    for (uint32_t i = 0; i < slots::kPeople; i++) {
        Watch& w = g_watch[i];
        float strafe = actions[i * kActionBlock / 4 + kStrafe];
        if (w.on && std::fabs(strafe) > kPush && std::fabs(w.strafe) <= kPush) w.step = strafe > 0 ? -1 : 1;
        w.strafe = strafe;
        if (!w.on || !w.placed || G<uint8_t>(kPaused) == kPausedNow || LanMenuHolds(int(i))) continue;
        const float step = std::min(G<float>(kStepTime), 0.1f);
        auto stick = [&](uint32_t value) {
            const float v = std::clamp(actions[i * kActionBlock / 4 + value], -1.0f, 1.0f);
            return std::fabs(v) > kStickRest ? v : 0.0f;
        };
        float dx = 0, dy = 0;
        if (int(i) != input::KeyboardPlayer() || !input::TakeMouse(dx, dy)) dx = dy = 0;
        const float across = dx * kPerCount + stick(kTurn) * kStickYaw * step;  // right positive
        const float up = -dy * kPerCount + stick(kPitch) * kStickPitch * step;
        if (!across && !up) continue;
        w.turned = true;
        w.yaw -= across * w.right_sign;
        w.rise = std::clamp(w.rise - up, kLowest, kHighest);
    }
}

namespace {


// The score's panel again once they play on: a new round brings them back with the HUD they had, and the game shows its
// panels only as it makes them.
void ShowScore(uint32_t player) {
    if (!std::exchange(g_score_hidden[player], false)) return;
    const uint32_t who = ObjectIn(player), controller = who ? R32(who + kOwn) : 0, hud = controller ? R32(controller + kHud) : 0;
    for (uint32_t n = 0; hud && n < kHudSlots; n++)
        if (R32(hud + 8 + n * kSlotSize) == kScorePanel) G<uint8_t>(hud + 8 + n * kSlotSize + kSlotShows) = 1;
}

}  // namespace

bool game::Spectating(uint32_t player) { return player < slots::kPeople && g_level == LevelStarts() && g_watch[player].on && g_watch[player].target >= 0; }

void game::SpectateBeforeViews(X86Context& ctx) {
    ForgetLastLevel();
    const float step = std::min(G<float>(kStepTime), 0.1f);
    for (uint32_t i = 0; i < slots::kPeople; i++) {
        Kept& k = g_kept[i];
        k.view = 0;
        Watch& w = g_watch[i];
        uint32_t view = R32(kViews + i * 4);
        if (!Spectating(i)) ShowScore(i);
        if (!Spectating(i) || !view) continue;
        uint32_t target = ObjectIn(uint32_t(w.target));
        if (!target) continue;
        k.view = view;
        k.room = R32(view + kViewRoom);
        k.zoom = G<float>(view + kViewZoom);
        std::memcpy(k.world, kernel::HostPtr(view + kViewWorld), sizeof k.world);
        std::memcpy(k.copy, kernel::HostPtr(view + kViewWorldCopy), sizeof k.copy);
        // behind the one watched, as far as the walls let it be
        const V middle = Middle(target);
        if (!w.placed) {
            w.middle = middle, w.yaw = G<float>(target + kYaw), w.rise = std::atan2(kAbove, kBehind);
            w.away = kFarthest, w.turned = false;
        }
        w.middle = w.middle + (middle - w.middle) * std::min(1.0f, kFollowPlace * step);
        if (!w.turned) w.yaw += std::remainder(G<float>(target + kYaw) - w.yaw, 6.2831853f) * std::min(1.0f, kFollow * step);
        const V way{-std::sin(w.yaw) * std::cos(w.rise), std::sin(w.rise), -std::cos(w.yaw) * std::cos(w.rise)};
        const float clear = Clear(ctx, R32(target + kRoom), target, w.middle, way, kFarthest);
        w.away = w.placed ? std::min(clear, w.away + kBackOff * step) : clear;
        w.at = w.middle + way * w.away;
        w.placed = true;
        // its axes: the signs of the game's own, which turn the view's picture as the game wants it
        const V forward = Unit(w.middle + kUp * kLookAbove - w.at);
        const V old_right{k.world[0], k.world[1], k.world[2]}, old_up{k.world[4], k.world[5], k.world[6]};
        const V old_forward = Unit({k.world[8], k.world[9], k.world[10]});
        const V old_across = Unit(Cross(kUp, old_forward));
        const float right_sign = Dot(old_right, old_across) < 0 ? -1.0f : 1.0f;
        w.right_sign = right_sign;
        const float up_sign = Dot(old_up, Cross(old_forward, old_across)) < 0 ? -1.0f : 1.0f;
        const V across = Unit(Cross(kUp, forward));
        const V rows[4] = {across * right_sign, Unit(Cross(forward, across)) * up_sign, forward, w.at};
        float m[kMatrixFloats];
        std::memcpy(m, k.world, sizeof m);  // the fourth column stays
        for (int r = 0; r < 4; r++) {
            m[r * 4] = rows[r].x;
            m[r * 4 + 1] = rows[r].y;
            m[r * 4 + 2] = rows[r].z;
        }
        std::memcpy(kernel::HostPtr(view + kViewWorld), m, sizeof m);
        std::memcpy(kernel::HostPtr(view + kViewWorldCopy), m, sizeof m);
        std::memcpy(w.camera, m, sizeof m);
        w.has_camera = true;
        G<float>(view + kViewZoom) = 1.0f;
        uint32_t room = RoomAt(ctx, w.at);
        kernel::W32(view + kViewRoom, room ? room : R32(target + kRoom));
        uint32_t controller = R32(ObjectIn(i) + kOwn), hud = controller ? R32(controller + kHud) : 0;
        for (uint32_t n = 0; hud && n < kHudSlots; n++)
            if (uint32_t d = R32(hud + 8 + n * kSlotSize); d == kBloodPanel || d == kScorePanel) {
                uint8_t& shows = G<uint8_t>(hud + 8 + n * kSlotSize + kSlotShows);
                if (d == kScorePanel && shows) g_score_hidden[i] = true;
                shows = 0;
            }
    }
}

void game::SpectateAfterViews() {
    for (Kept& k : g_kept) {
        uint32_t view = k.view;
        if (!view) continue;
        k.view = 0;
        std::memcpy(kernel::HostPtr(view + kViewWorld), k.world, sizeof k.world);
        std::memcpy(kernel::HostPtr(view + kViewWorldCopy), k.copy, sizeof k.copy);
        G<float>(view + kViewZoom) = k.zoom;
        kernel::W32(view + kViewRoom, k.room);
    }
}

bool game::SpectatedHealth(uint32_t player, float most, float& health, float& armour) {
    if (!Spectating(player)) return false;
    const uint32_t slot = uint32_t(g_watch[player].target), target = ObjectIn(slot), own = target ? R32(target + kOwn) : 0;
    if (!own) return false;
    const uint8_t type = G<uint8_t>(target + kType);
    if (type == kPlayer || type == kDeadPlayer) {
        const int32_t handicap = G<int32_t>(slots::kHandicaps + slot * slots::kSize);
        health = G<float>(own + kPlayerHealth) / std::max(float(handicap) + 100, 1.0f) * most;
        armour = G<float>(own + kPlayerArmour);
    } else {
        health = std::max(G<float>(own + kBotHealth), 0.0f) / float(kBotMost) * most;
        armour = 0;
    }
    health = std::clamp(health, 0.0f, most);
    return true;
}

bool game::SpectateCamera(uint32_t player, bool in) {
    static std::array<Kept, slots::kPeople> kept{};
    if (player >= slots::kPeople) return false;
    Kept& k = kept[player];
    if (!in) {
        if (!k.view) return false;
        std::memcpy(kernel::HostPtr(k.view + kViewWorld), k.world, sizeof k.world);
        std::memcpy(kernel::HostPtr(k.view + kViewWorldCopy), k.copy, sizeof k.copy);
        if (k.slot >= 0) kernel::W32(slots::kObjects + uint32_t(k.slot) * slots::kSize, k.object);
        k.view = 0;
        return true;
    }
    const Watch& w = g_watch[player];
    const uint32_t view = R32(kViews + player * 4);
    if (!Spectating(player) || !w.has_camera || !view) return false;
    k.view = view;
    std::memcpy(k.world, kernel::HostPtr(view + kViewWorld), sizeof k.world);
    std::memcpy(k.copy, kernel::HostPtr(view + kViewWorldCopy), sizeof k.copy);
    // turned as the camera behind them, but standing where they stand: the radar's middle is the one watched, who has
    // no dot of their own, being out of the match's list meanwhile
    const uint32_t target = ObjectIn(uint32_t(w.target));
    float m[kMatrixFloats];
    std::memcpy(m, w.camera, sizeof m);
    if (target) {
        const V at = G<V>(target + kPosition);
        m[12] = at.x, m[13] = at.y, m[14] = at.z;
    }
    std::memcpy(kernel::HostPtr(view + kViewWorld), m, sizeof m);
    std::memcpy(kernel::HostPtr(view + kViewWorldCopy), m, sizeof m);
    k.slot = target ? w.target : -1;
    k.object = target;
    if (target) kernel::W32(slots::kObjects + uint32_t(w.target) * slots::kSize, 0);
    return true;
}

int game::SpectatedSlot(uint32_t player) { return player < slots::kPeople && Spectating(player) ? g_watch[player].target : -1; }

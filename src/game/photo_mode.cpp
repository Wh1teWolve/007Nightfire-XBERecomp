// Photo mode. The game stays in its own pause and nothing of it moves: player 1's camera is the free one only while the
// frame's views draw (0xDAC20), with the first person gun left out and Bond drawn, and all of it is put back after. The
// 2D layers are skipped (hud.cpp) and player 1's action values emptied (keyboard.cpp) meanwhile. The camera, the rooms
// it sees and what a paused character needs to draw are from 007 Nightfire Remastered (MIT,
// third_party/nightfire_remastered).
#include "game/photo_mode.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <mutex>
#include <utility>
#include <vector>

#include "common/menu.h"
#include "common/mouse_keyboard.h"
#include "common/photo_mode.h"
#include "common/screenshot.h"
#include "common/translations.h"
#include "core/log.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

// views and the camera in them
constexpr uint32_t kViews = 0x1F661C;  // player 1's first, then the other players'
constexpr uint32_t kViewRoom = 0x04;
constexpr uint32_t kViewZoom = 0xF4;
constexpr uint32_t kViewAngle = 0x104;  // vertical, radians
constexpr uint32_t kViewWorld = 0x108;  // rows right, up, forward and the position, four floats each
constexpr uint32_t kViewWorldCopy = 0x180;
constexpr uint32_t kRows = 4;
constexpr uint32_t kMatrixFloats = 16;
constexpr uint32_t kPosition = 0x30;
// rooms: the one a point is in, cdecl (point, scene), 0 outside them all
constexpr uint32_t kRoomAt = 0x20C30;
constexpr uint32_t kScene = 0x1F6674;
// a ray through them, cdecl (from, to, room, object to pass, 0, contacts out, 1, what to pass, 0), and what gives its
// contacts back (contacts), as blood.cpp has them; nothing passed, doors stop it too
constexpr uint32_t kRay = 0x2C4E0;
constexpr uint32_t kFreeContacts = 0x294D0;
constexpr uint32_t kContactPosition = 0x38;

// objects
constexpr uint32_t kPlayers = 0x1F6654;
constexpr uint32_t kFlags = 0xCC;
constexpr uint32_t kHidden = 0x10;
constexpr uint32_t kViewMask = 0xD4;  // u16: the views it draws in
constexpr uint32_t kInstance = 0xB8;
constexpr uint32_t kInstanceFrame = 0xA4;  // a character's pose older than a frame is not drawn
constexpr uint32_t kInstanceFlags = 0xA8;
constexpr uint32_t kRenderFrame = 0x1F65BC;
constexpr uint32_t kController1 = 0x2774B8;
constexpr uint32_t kGun = 0x778;  // the controller's first person gun
constexpr uint32_t kInstanceModel = 0x74;
constexpr uint32_t kInstanceParts = 0xA0;
constexpr uint32_t kModelParts = 0x29;  // byte, their count
constexpr size_t kMostParts = 128;

// the pause menu
constexpr uint32_t kRecords = 0x25F1D0;
constexpr uint32_t kRecordPageId = 0x1B8;
constexpr uint32_t kRecordPage = 0x1BC;
constexpr uint32_t kPauseId = 0x4000004B;
constexpr uint32_t kPlayer1Port = 0x1FE6E4 + 0x142;  // byte
constexpr int kStart = 30;  // action values
constexpr int kAny = 25;
constexpr int kPauseFrames = 120;  // the pause page opens by then, or it will not

constexpr float kPi = 3.14159265f;
constexpr float kDegrees = 180 / kPi;

// camera
constexpr float kSpeed = 4.0f;  // a second
constexpr float kFaster = 4.0f;
constexpr float kSlower = 0.25f;
constexpr float kRadiansPerCount = 0.04f / kDegrees;  // the mouse's, as in play
constexpr float kStickYaw = 2.0f;  // radians a second
constexpr float kStickPitch = 1.5f;
constexpr float kSteepest = 0.97f;  // of straight up or down
constexpr float kStickDeadZone = 0.15f;
constexpr float kStartBehind = 3.0f;  // where it starts, from the eyes
constexpr float kStartEnough = 1.5f;  // with a wall nearer than this another side is tried
constexpr int kStartSides = 8;
constexpr float kStartFromWall = 0.25f;
constexpr float kStartStep = 0.25f;
constexpr float kStartAbove = 0.4f;
constexpr float kStartAimBelow = 0.6f;
constexpr float kMostStep = 0.1f;  // seconds

constexpr float kAngleMin = 20.0f;
constexpr float kAngleMax = 110.0f;
constexpr float kAngleStep = 5.0f;
constexpr float kPlainAngle = 60.0f;
constexpr float kExposureMin = 0.3f;
constexpr float kExposureMax = 3.0f;
constexpr float kExposureStep = 0.1f;
constexpr float kGamma = 2.2f;

struct V3 {
    float x = 0;
    float y = 0;
    float z = 0;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 Unit(V3 a) {
    float length = std::sqrt(Dot(a, a));
    return length > 1e-6f ? a * (1 / length) : V3{0, 0, 1};
}
V3 ReadRow(uint32_t at) { return {G<float>(at), G<float>(at + 4), G<float>(at + 8)}; }
constexpr V3 kUp{0, 1, 0};

// looks: a colour matrix's rows, on the shown picture
struct Filter {
    const char* label;
    float m[9];
};
constexpr Filter kFilters[] = {
    {"NATURAL", {1, 0, 0, 0, 1, 0, 0, 0, 1}},
    {"WARM", {1.08f, 0, 0, 0, 1.01f, 0, 0, 0, 0.86f}},
    {"COOL", {0.88f, 0, 0, 0, 0.99f, 0, 0, 0, 1.10f}},
    {"VIVID", {1.315f, -0.286f, -0.029f, -0.085f, 1.114f, -0.029f, -0.085f, -0.286f, 1.371f}},
    {"FADED", {0.606f, 0.358f, 0.036f, 0.107f, 0.858f, 0.036f, 0.107f, 0.358f, 0.536f}},
    {"BLACK AND WHITE", {0.299f, 0.587f, 0.114f, 0.299f, 0.587f, 0.114f, 0.299f, 0.587f, 0.114f}},
    {"SEPIA", {0.393f, 0.689f, 0.189f, 0.349f, 0.586f, 0.168f, 0.272f, 0.434f, 0.131f}},
};

enum RowId { kAngleRow, kExposureRow, kFilterRow, kCharacterRow, kRowCount };
constexpr const char* kRowLabels[] = {"FIELD OF VIEW", "EXPOSURE", "LOOK", "SHOW BOND"};

struct Settings {
    float angle = kPlainAngle;
    float exposure = 1.0f;
    int filter = 0;
    bool character = true;
};

enum class State { Off, Pausing, On };
std::atomic<State> g_state{State::Off};
std::atomic<bool> g_requested{false};
std::mutex g_lock;  // the panel reads these on the render thread
Settings g_settings;
int g_row = 0;
bool g_folded = false;

// the game thread's
bool g_from_play = false;  // it paused the game, so leaving goes on with it
int g_waited = 0;
bool g_releasing = false;  // what left photo mode is still held: none of it is for the game
bool g_press_start = false;

struct Camera {
    bool placed = false;
    uint32_t room = 0;  // the last it was in
    V3 position;
    V3 forward;
    float right_sign = 1;  // the game's rows against the cross products
    float up_sign = 1;
};
Camera g_camera;

bool PausePageUp() { return R32(kRecords + kRecordPage) != 0 && R32(kRecords + kRecordPageId) == kPauseId; }

bool OneView() { return R32(kViews) != 0 && R32(kViews + 4) == 0 && R32(kPlayers) != 0; }

void Enter(bool from_play) {
    std::lock_guard lock(g_lock);
    g_settings = {};
    g_settings.angle = std::clamp(std::round(G<float>(R32(kViews) + kViewAngle) * kDegrees), kAngleMin, kAngleMax);
    g_row = 0;
    g_folded = false;
    g_camera = {};
    g_from_play = from_play;
    g_state = State::On;
    LOGR("photo mode: on, from %s", from_play ? "play" : "the pause menu");
}

void Leave() {
    g_state = State::Off;
    g_releasing = true;
    LOGR("photo mode: off");
}

void Step(int row, int by) {
    std::lock_guard lock(g_lock);
    Settings& s = g_settings;
    constexpr int kFilterCount = int(std::size(kFilters));
    if (row == kAngleRow) s.angle = std::clamp(s.angle + kAngleStep * float(by), kAngleMin, kAngleMax);
    if (row == kExposureRow) {
        float stepped = std::round((s.exposure + kExposureStep * float(by)) * 10) / 10;
        s.exposure = std::clamp(stepped, kExposureMin, kExposureMax);
    }
    if (row == kFilterRow) s.filter = (s.filter + by + kFilterCount) % kFilterCount;
    if (row == kCharacterRow) s.character = !s.character;
}

// Controls

// the controller's buttons, as input::Pad has them
constexpr uint16_t kPadUp = 1;
constexpr uint16_t kPadDown = 2;
constexpr uint16_t kPadLeft = 4;
constexpr uint16_t kPadRight = 8;
constexpr uint16_t kPadStart = 0x10;
enum PadAnalog { kPadA, kPadB, kPadX, kPadY, kPadBlack, kPadWhite, kPadLt, kPadRt };
constexpr uint8_t kAnalogHeld = 0x40;

constexpr int kBackspace = 0x08;  // virtual keys
constexpr int kShift = 0x10;
constexpr int kCtrl = 0x11;
constexpr int kEscape = 0x1B;
constexpr int kLeftArrow = 0x25;
constexpr int kUpArrow = 0x26;
constexpr int kRightArrow = 0x27;
constexpr int kDownArrow = 0x28;

input::Pad Player1Pad() { return input::Poll(G<uint8_t>(kPlayer1Port) & 3); }

float Stick(int16_t value) {
    float v = std::clamp(float(value) / 32767.0f, -1.0f, 1.0f);
    float past = std::max(std::fabs(v) - kStickDeadZone, 0.0f) / (1 - kStickDeadZone);
    return std::copysign(past, v);
}

// the panel's keys and buttons
struct Presses {
    bool up;
    bool down;
    bool left;
    bool right;
    bool fold;
    bool leave;
    bool picture;
};

Presses Held(const input::Pad& pad) {
    auto key = [](int vk) { return input::KeyHeld(vk); };
    auto button = [&](uint16_t b) { return (pad.buttons & b) != 0; };
    auto analog = [&](PadAnalog a) { return pad.analog[a] > kAnalogHeld; };
    return {.up = key(kUpArrow) || button(kPadUp),
            .down = key(kDownArrow) || button(kPadDown),
            .left = key(kLeftArrow) || button(kPadLeft),
            .right = key(kRightArrow) || button(kPadRight),
            .fold = key('H') || analog(kPadX),
            .leave = key(kEscape) || key(kBackspace) || analog(kPadB) || button(kPadStart),
            .picture = analog(kPadY)};
}

bool AnyHeld(const input::Pad& pad) {
    Presses p = Held(pad);
    bool panel = p.up || p.down || p.left || p.right || p.fold || p.leave || p.picture;
    return panel || pad.analog[kPadA] > kAnalogHeld || input::Held("photo_mode");
}

// false once it has ended
bool UsePanel(const input::Pad& pad) {
    static Presses last{};
    Presses now = Held(pad);
    Presses was = std::exchange(last, now);
    if (now.leave && !was.leave) {
        Leave();
        return false;
    }
    if (now.picture && !was.picture) game::RequestScreenshot();
    int row;
    {
        std::lock_guard lock(g_lock);
        if (now.fold && !was.fold) g_folded = !g_folded;
        if (g_folded) return true;
        g_row = (g_row + int(now.down && !was.down) - int(now.up && !was.up) + kRowCount) % kRowCount;
        row = g_row;
    }
    int by = int(now.right && !was.right) - int(now.left && !was.left);
    if (by) Step(row, by);
    return true;
}

// the game's right row points to the screen's left
V3 ScreenRight() { return Unit(Cross(kUp, g_camera.forward)) * -g_camera.right_sign; }

void Turn(const input::Pad& pad, float seconds) {
    float dx = 0;
    float dy = 0;
    if (!input::TakeMouse(dx, dy)) dx = dy = 0;
    float angle;
    {
        std::lock_guard lock(g_lock);
        angle = g_settings.angle;
    }
    float slower = std::min(angle / kPlainAngle, 1.0f);  // as zoomed in
    float yaw = (dx * kRadiansPerCount + Stick(pad.rx) * kStickYaw * seconds) * slower;
    float pitch = (-dy * kRadiansPerCount + Stick(pad.ry) * kStickPitch * seconds) * slower;
    V3 turned = Unit(g_camera.forward * std::cos(yaw) + ScreenRight() * std::sin(yaw));
    V3 up = Unit(Cross(turned, Unit(Cross(kUp, turned))));
    V3 tilted = Unit(turned * std::cos(pitch) + up * std::sin(pitch));
    g_camera.forward = std::fabs(tilted.y) < kSteepest ? tilted : turned;
}

void Move(const input::Pad& pad, float seconds) {
    auto held = [](const char* id) { return float(input::Held(id)); };
    auto key = [](int vk) { return float(input::KeyHeld(vk)); };
    auto farther = [](float a, float b) { return std::fabs(a) > std::fabs(b) ? a : b; };
    float forward = farther(held("move_forward") - held("move_back"), Stick(pad.ly));
    float side = farther(held("strafe_right") - held("strafe_left"), Stick(pad.lx));
    float rise = farther(key('E') - key('Q'), float(pad.analog[kPadRt] - pad.analog[kPadLt]) / 255.0f);
    float speed = kSpeed;
    if (input::KeyHeld(kShift) || pad.analog[kPadBlack] > kAnalogHeld) speed *= kFaster;
    if (input::KeyHeld(kCtrl) || pad.analog[kPadWhite] > kAnalogHeld) speed *= kSlower;
    V3 step = g_camera.forward * forward + ScreenRight() * side + kUp * rise;
    g_camera.position = g_camera.position + step * (speed * seconds);
}

// The frame's views

struct Kept {
    uint32_t view = 0;
    uint32_t room = 0;
    float zoom = 1;
    float angle = 1;
    float world[kMatrixFloats] = {};
    float copy[kMatrixFloats] = {};
    uint32_t player = 0;
    uint32_t player_flags = 0;
    uint16_t player_mask = 0;
    uint32_t instance = 0;
    uint32_t instance_frame = 0;
    uint32_t instance_flags = 0;
    std::vector<std::pair<uint32_t, uint32_t>> gun;  // its parts' flags
};
Kept g_kept;

uint32_t RoomAt(X86Context& ctx, V3 at) {
    static const uint32_t scratch = mem::AllocSystem(sizeof(V3));
    G<V3>(scratch) = at;
    X86Context saved = ctx;
    uint32_t room = kernel::CallGuest(ctx, kRoomAt, {scratch, R32(kScene)});
    ctx = saved;
    return room;
}

// how far it is clear from a point along a way, up to the start's distance
float Clear(X86Context& ctx, uint32_t room, V3 from, V3 way) {
    static const uint32_t scratch = mem::AllocSystem(sizeof(V3) * 2 + 4);
    constexpr uint32_t kTo = sizeof(V3);
    constexpr uint32_t kOut = sizeof(V3) * 2;
    G<V3>(scratch) = from;
    G<V3>(scratch + kTo) = from + way * (kStartBehind + kStartFromWall);
    kernel::W32(scratch + kOut, 0);
    X86Context saved = ctx;
    kernel::CallGuest(ctx, kRay, {scratch, scratch + kTo, room, R32(kPlayers), 0, scratch + kOut, 1, 0, 0});
    float clear = kStartBehind;
    if (uint32_t contact = R32(scratch + kOut)) {
        clear = std::max(Dot(ReadRow(contact + kContactPosition) - from, way) - kStartFromWall, 0.0f);
        kernel::CallGuest(ctx, kFreeContacts, {scratch + kOut});
    }
    ctx = saved;
    clear = std::min(clear, kStartBehind);
    // a level can end without a wall, behind where a mission starts
    while (clear > 0 && !RoomAt(ctx, from + way * clear)) clear -= kStartStep;
    return std::max(clear, 0.0f);
}

// behind Bond, or where a wall is in the way on the nearest side that is clear, and looking at him
void PlaceCamera(X86Context& ctx, uint32_t view) {
    V3 right = ReadRow(view + kViewWorld);
    V3 up = ReadRow(view + kViewWorld + 0x10);
    V3 forward = Unit(ReadRow(view + kViewWorld + 0x20));
    V3 eyes = ReadRow(view + kViewWorld + kPosition);
    V3 across = Unit(Cross(kUp, forward));
    g_camera.right_sign = Dot(right, across) < 0 ? -1.0f : 1.0f;
    g_camera.up_sign = Dot(up, Cross(forward, across)) < 0 ? -1.0f : 1.0f;
    V3 back = Unit(V3{-forward.x, 0, -forward.z});
    V3 aside = Cross(kUp, back);
    float best = -1;
    for (int i = 0; i < kStartSides && best < kStartEnough; i++) {
        float turn = float((i + 1) / 2 * (i % 2 ? 1 : -1)) * 2 * kPi / kStartSides;  // 0, then to each side in turn
        V3 way = Unit(back * std::cos(turn) + aside * std::sin(turn) + kUp * (kStartAbove / kStartBehind));
        float clear = Clear(ctx, R32(view + kViewRoom), eyes, way);
        if (clear <= best) continue;
        best = clear;
        g_camera.position = eyes + way * clear;
    }
    g_camera.forward = Unit(eyes - kUp * kStartAimBelow - g_camera.position);
    g_camera.room = R32(view + kViewRoom);
    g_camera.placed = true;
}

void WriteMatrix(uint32_t at, const float (&m)[kMatrixFloats]) { std::memcpy(kernel::HostPtr(at), m, sizeof(m)); }

void WriteCamera(uint32_t view, float angle) {
    V3 forward = g_camera.forward;
    V3 across = Unit(Cross(kUp, forward));
    V3 rows[kRows] = {across * g_camera.right_sign, Unit(Cross(forward, across)) * g_camera.up_sign, forward,
                      g_camera.position};
    float m[kMatrixFloats];
    std::memcpy(m, g_kept.world, sizeof(m));  // the fourth column stays
    for (uint32_t r = 0; r < kRows; r++) {
        m[r * kRows] = rows[r].x;
        m[r * kRows + 1] = rows[r].y;
        m[r * kRows + 2] = rows[r].z;
    }
    WriteMatrix(view + kViewWorld, m);
    WriteMatrix(view + kViewWorldCopy, m);
    G<float>(view + kViewAngle) = angle / kDegrees;
    G<float>(view + kViewZoom) = 1.0f;
}

// the rooms draw from the one the view is in; past them all, from the last it was in
void FindRoom(X86Context& ctx, uint32_t view) {
    if (uint32_t room = RoomAt(ctx, g_camera.position)) g_camera.room = room;
    if (g_camera.room) kernel::W32(view + kViewRoom, g_camera.room);
}

void ShowCharacter(bool show) {
    uint32_t player = R32(kPlayers);
    g_kept.player = player;
    g_kept.instance = 0;
    uint16_t& mask = G<uint16_t>(player + kViewMask);
    g_kept.player_mask = mask;
    g_kept.player_flags = R32(player + kFlags);
    mask = uint16_t(show ? mask | 1 : mask & ~1);
    if (!show) return;
    kernel::W32(player + kFlags, g_kept.player_flags & ~kHidden);
    uint32_t instance = R32(player + kInstance);
    if (!instance) return;
    g_kept.instance = instance;
    g_kept.instance_frame = R32(instance + kInstanceFrame);
    g_kept.instance_flags = R32(instance + kInstanceFlags);
    kernel::W32(instance + kInstanceFrame, R32(kRenderFrame));
}

// the gun and the objects on it: a magazine, a silencer
void HideGun(uint32_t object) {
    auto same = [object](const auto& part) { return part.first == object; };
    if (!object || g_kept.gun.size() >= kMostParts || std::any_of(g_kept.gun.begin(), g_kept.gun.end(), same)) return;
    uint32_t flags = R32(object + kFlags);
    g_kept.gun.emplace_back(object, flags);
    kernel::W32(object + kFlags, flags | kHidden);
    uint32_t instance = R32(object + kInstance);
    uint32_t model = instance ? R32(instance + kInstanceModel) : 0;
    uint32_t parts = instance ? R32(instance + kInstanceParts) : 0;
    if (!model || !parts) return;
    uint32_t count = G<uint8_t>(model + kModelParts);
    for (uint32_t i = 0; i < count; i++) HideGun(R32(parts + i * 4));
}

std::string OneDecimal(float v) {
    char text[16];
    std::snprintf(text, sizeof(text), "%.1f", v);
    return text;
}

}  // namespace

namespace game {

bool HasPhotoMode() { return true; }

void RequestPhotoMode() { g_requested = true; }

bool PhotoActive() { return g_state == State::On; }

void PhotoFrame(X86Context&) {
    using Clock = std::chrono::steady_clock;
    static Clock::time_point last;
    Clock::time_point now = Clock::now();
    float seconds = std::min(std::chrono::duration<float>(now - last).count(), kMostStep);
    last = now;
    bool asked = g_requested.exchange(false);
    if (g_state == State::On) {
        // the pause or the level ended under it
        if (asked || !PausePageUp() || !OneView()) return Leave();
        input::Pad pad = Player1Pad();
        if (!UsePanel(pad) || !g_camera.placed || app::MenuOpen()) return;
        Turn(pad, seconds);
        Move(pad, seconds);
        return;
    }
    if (g_state == State::Pausing) {
        if (PausePageUp()) {
            Enter(true);
        } else if (++g_waited > kPauseFrames) {
            g_state = State::Off;
        }
        return;
    }
    if (!asked || g_releasing || !OneView()) return;
    if (PausePageUp()) return Enter(false);
    if (R32(kRecords + kRecordPage)) return;  // another menu
    g_waited = 0;
    g_press_start = true;
    g_state = State::Pausing;
}

void PhotoActions(float* values) {
    if (g_state == State::On || g_releasing) {
        std::fill(values, values + input::kActionValues, 0.0f);
        if (g_state == State::On || AnyHeld(Player1Pad())) return;
        g_releasing = false;
        g_press_start = std::exchange(g_from_play, false) && PausePageUp();
        return;
    }
    if (!std::exchange(g_press_start, false)) return;
    values[kStart] = 1.0f;
    values[kAny] = 1.0f;
}

void PhotoBeforeViews(X86Context& ctx) {
    g_kept.view = 0;
    if (g_state != State::On || !OneView()) return;
    uint32_t view = R32(kViews);
    if (!g_camera.placed) PlaceCamera(ctx, view);
    Settings s;
    {
        std::lock_guard lock(g_lock);
        s = g_settings;
    }
    g_kept.view = view;
    g_kept.room = R32(view + kViewRoom);
    g_kept.zoom = G<float>(view + kViewZoom);
    g_kept.angle = G<float>(view + kViewAngle);
    std::memcpy(g_kept.world, kernel::HostPtr(view + kViewWorld), sizeof(g_kept.world));
    std::memcpy(g_kept.copy, kernel::HostPtr(view + kViewWorldCopy), sizeof(g_kept.copy));
    WriteCamera(view, s.angle);
    FindRoom(ctx, view);
    ShowCharacter(s.character);
    g_kept.gun.clear();
    uint32_t controller = R32(kController1);
    if (controller) HideGun(R32(controller + kGun));
}

void PhotoAfterViews() {
    uint32_t view = std::exchange(g_kept.view, 0);
    if (!view) return;
    WriteMatrix(view + kViewWorld, g_kept.world);
    WriteMatrix(view + kViewWorldCopy, g_kept.copy);
    G<float>(view + kViewZoom) = g_kept.zoom;
    G<float>(view + kViewAngle) = g_kept.angle;
    kernel::W32(view + kViewRoom, g_kept.room);
    if (g_kept.instance) {
        kernel::W32(g_kept.instance + kInstanceFrame, g_kept.instance_frame);
        kernel::W32(g_kept.instance + kInstanceFlags, g_kept.instance_flags);
    }
    G<uint16_t>(g_kept.player + kViewMask) = g_kept.player_mask;
    kernel::W32(g_kept.player + kFlags, g_kept.player_flags);
    for (const auto& [part, flags] : g_kept.gun) kernel::W32(part + kFlags, flags);
}

bool PhotoPanelToShow(PhotoPanel& panel) {
    if (g_state != State::On) return false;
    std::lock_guard lock(g_lock);
    const Settings& s = g_settings;
    const std::string values[kRowCount] = {std::to_string(int(std::lround(s.angle))), OneDecimal(s.exposure),
                                           PanelText(kFilters[s.filter].label), PanelText(s.character ? "ON" : "OFF")};
    for (int i = 0; i < kRowCount; i++) panel.lines.push_back({PanelText(kRowLabels[i]), values[i]});
    panel.selected = g_row;
    panel.folded = g_folded;
    if (input::KeyboardActive()) {
        std::string picture = input::FirstKey("screenshot");
        if (!picture.empty()) picture += ": picture   ";
        panel.help = {"Mouse: look   Move keys: fly   Q, E: down, up", "Shift, Ctrl: faster, slower   Arrows: change",
                      picture + "H: hide this   Esc: leave"};
    } else {
        panel.help = {"Right stick: look   Left stick: fly   LT, RT: down, up", "RB, LB: faster, slower   D-pad: change",
                      "Y: picture   X: hide this   B: leave"};
    }
    return true;
}

bool PhotoColour(std::array<float, 9>& m) {
    if (g_state != State::On) return false;
    std::lock_guard lock(g_lock);
    if (g_settings.filter == 0 && g_settings.exposure == 1.0f) return false;
    float light = std::pow(g_settings.exposure, 1 / kGamma);  // the shown picture is gamma coded
    for (size_t i = 0; i < m.size(); i++) m[i] = kFilters[g_settings.filter].m[i] * light;
    return true;
}

}  // namespace game

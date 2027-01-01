#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <unordered_map>

#include "common/guest_call.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "d3d/occlusion.h"
#include "game/blood.h"
#include "game/bomb_draw.h"
#include "game/crouch_height.h"
#include "game/gadget_beam.h"
#include "game/grapple_ropes.h"
#include "game/gun_look.h"
#include "game/knife.h"
#include "game/laser_sight.h"
#include "game/mission_bodies.h"
#include "game/mission_notice.h"
#include "game/pc_guns.h"
#include "game/pc_water.h"
#include "game/phone_gadget.h"
#include "game/weapon_holds.h"
#include "game/match_poses.h"
#include "game/xray.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// Field of view in first person play, and the first person model's own (the gun and arms): cutscenes, the other
// cameras and the zoom keep the game's angle. The model is drawn with its own projection, and where something asks
// for one of its bones (the shells, the tracers) it gets the bone where that projection shows it.
namespace {

using game::Bits;
using kernel::G;
using kernel::R32;

constexpr uint32_t kViews = 0x1F661C;  // the players' first
constexpr uint32_t kPlayers = 4;
constexpr uint32_t kMatch = 0x260018, kLevel = 0x1F658C;
// view: 0x25190 sets the angle and the world to screen scales from it, 0xDD950 projects with angle / zoom
constexpr uint32_t kViewScreenX = 0xEC;  // both by the cotangent of the half angle
constexpr uint32_t kViewScreenY = 0xF0;
constexpr uint32_t kViewZoom = 0xF4;
constexpr uint32_t kViewAspect = 0x100;
constexpr uint32_t kViewAngle = 0x104;  // vertical, radians

constexpr uint32_t kPlayerController = 0xBC;
constexpr uint32_t kPlayerMatrix = 0x70;
// controller
constexpr uint32_t kControllerModel = 0x778;  // the first person model
constexpr uint32_t kControllerPitch = 0x838;  // quarter turns
constexpr uint32_t kControllerCraft = 0x808;  // the missile, helicopter or tank it steers
constexpr uint32_t kControllerPlayer = 0x8DE;
constexpr uint32_t kControllerCamera = 0x8E0;  // 0xA8A60's camera: 0 and 0xE the player's own eyes
constexpr uint8_t kCameraEyes = 0;
constexpr uint8_t kCameraEyesToo = 0xE;

// 0xE84A0 (out, aspect, 0, vertical degrees, near, far) makes it, 0xE3AA0 (matrix) sets it into the globals below;
// the draws read the projection times the view, which 0xE4E80 (view matrix) remakes
constexpr uint32_t kMakeProjection = 0xE84A0;
constexpr uint32_t kSetProjection = 0xE3AA0;
constexpr uint32_t kSetView = 0xE4E80;
constexpr uint32_t kViewMatrix = 0x2FF16C;
constexpr float kNear = 0.01f;  // as 0xDD950
constexpr float kFar = 3000.0f;
constexpr uint32_t kProjectionSize = 64;
constexpr uint32_t kProjection = 0x2FF0EC;  // the matrix, then a scaled copy
constexpr uint32_t kProjectionBytes = 2 * kProjectionSize;
constexpr uint32_t kProjectionScale = 0x2FF26C;

// a world matrix, 0x3C bytes: rows 0 to 2 the axes (right, up, forward), 4 floats apart, then the position
constexpr uint32_t kMatrixSize = 0x3C;
constexpr uint32_t kMatrixPosition = 0x30;
constexpr uint32_t kRowStride = 16;
// the eyes as 0xB7C00 makes them: (angle, out) about the side axis, then (by, in out) in out times by
constexpr uint32_t kPitchMatrix = 0xD67B0;
constexpr uint32_t kMultiply = 0xD6D20;
constexpr uint32_t kEyePosition = 0xA89A0;  // (out, player, 0)
constexpr float kRadiansPerQuarter = 1.5707964f;

constexpr float kDegrees = 57.29578f;
constexpr float kHalfGameFov = float(game::kGameFov) / 2 / kDegrees;

struct ViewFov {
    float game_angle = 0;  // as 0x25190 last set it, 0 until then
    uint32_t player = 0;   // while in first person play
    uint32_t model = 0;
};
std::array<ViewFov, kPlayers> g_views;
bool g_drawing = false;  // a first person model draws with its own projection
save::Keep g_keep{g_views};

// the game's vertical angle widened as the setting's 4:3 horizontal one is from the game's
float Widen(float angle, uint32_t fov) {
    float scale = std::tan(float(fov) / 2 / kDegrees) / std::tan(kHalfGameFov);
    return 2 * std::atan(std::tan(angle / 2) * scale);
}

void ApplyAngle(uint32_t view, float angle) {
    float now = G<float>(view + kViewAngle);
    if (now == angle) return;
    float scale = std::tan(now / 2) / std::tan(angle / 2);
    G<float>(view + kViewScreenX) *= scale;
    G<float>(view + kViewScreenY) *= scale;
    G<float>(view + kViewAngle) = angle;
}

bool FirstPersonPlay(uint32_t controller, uint32_t view) {
    uint8_t camera = G<uint8_t>(controller + kControllerCamera);
    bool eyes = camera == kCameraEyes || camera == kCameraEyesToo;
    return eyes && G<float>(view + kViewZoom) == 1.0f;
}

void UpdateView(uint32_t player) {
    uint32_t controller = R32(player + kPlayerController);
    int index = G<int8_t>(controller + kControllerPlayer);
    if (index < 0 || index >= int(kPlayers)) return;
    uint32_t view = R32(kViews + uint32_t(index) * 4);
    ViewFov& fov = g_views[size_t(index)];
    if (!view || fov.game_angle == 0) return;
    // What is flown by remote has no zoom: the scope's it was fired through would stay. One who died flying it comes back
    // with the craft still written down, seeing through their own eyes: without a look at the camera no scope of theirs
    // zoomed until the match was over.
    const uint8_t camera = G<uint8_t>(controller + kControllerCamera);
    const bool own_eyes = camera == kCameraEyes || camera == kCameraEyesToo;
    if (R32(controller + kControllerCraft) && !own_eyes) G<float>(view + kViewZoom) = 1.0f;
    bool play = FirstPersonPlay(controller, view);
    fov.player = play ? player : 0;
    fov.model = play ? R32(controller + kControllerModel) : 0;
    ApplyAngle(view, play ? Widen(fov.game_angle, game::Opt().fov) : fov.game_angle);
}

// the view whose first person model, or a part of it, this is while it has an angle of its own; -1 otherwise
int ModelView(uint32_t object) {
    for (uint32_t i = 0; i < kPlayers; i++) {
        const ViewFov& fov = g_views[i];
        if (!object || !game::PartOf(fov.model, object)) continue;
        uint32_t view = R32(kViews + i * 4);
        float own = Widen(fov.game_angle, game::Opt().viewmodel_fov);
        return own != G<float>(view + kViewAngle) ? int(i) : -1;
    }
    return -1;
}

float ModelAngle(int index) { return Widen(g_views[size_t(index)].game_angle, game::Opt().viewmodel_fov); }

// Drawing the model with its own projection

struct Projection {
    uint8_t matrices[kProjectionBytes];
    float scale;
};

Projection SaveProjection() {
    Projection p;
    for (uint32_t i = 0; i < kProjectionBytes; i++) p.matrices[i] = G<uint8_t>(kProjection + i);
    p.scale = G<float>(kProjectionScale);
    return p;
}

void RestoreProjection(X86Context& ctx, const Projection& p) {
    for (uint32_t i = 0; i < kProjectionBytes; i++) G<uint8_t>(kProjection + i) = p.matrices[i];
    G<float>(kProjectionScale) = p.scale;
    kernel::CallGuest(ctx, kSetView, {kViewMatrix});
}

void SetProjection(X86Context& ctx, uint32_t view, float angle) {
    static const uint32_t matrix = mem::AllocSystem(kProjectionSize);
    float degrees = angle / G<float>(view + kViewZoom) * kDegrees;
    uint32_t aspect = R32(view + kViewAspect);
    kernel::CallGuest(ctx, kMakeProjection, {matrix, aspect, 0, Bits(degrees), Bits(kNear), Bits(kFar)});
    kernel::CallGuest(ctx, kSetProjection, {matrix});
    kernel::CallGuest(ctx, kSetView, {kViewMatrix});
}

// Bones where the model's projection shows them

struct Vec {
    float x;
    float y;
    float z;
};

Vec Read(uint32_t at) { return {G<float>(at), G<float>(at + 4), G<float>(at + 8)}; }

void Write(uint32_t at, Vec v) {
    G<float>(at) = v.x;
    G<float>(at + 4) = v.y;
    G<float>(at + 8) = v.z;
}

float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// the eyes' axes and position; a point's sides and height in the eyes' space grow by scale
struct Squash {
    Vec right;
    Vec up;
    Vec forward;
    Vec eye;
    float scale;

    Vec Direction(Vec v) const {
        float x = Dot(v, right) * scale;
        float y = Dot(v, up) * scale;
        float z = Dot(v, forward);
        return {x * right.x + y * up.x + z * forward.x, x * right.y + y * up.y + z * forward.y,
                x * right.z + y * up.z + z * forward.z};
    }

    Vec Point(Vec p) const {
        Vec moved = Direction({p.x - eye.x, p.y - eye.y, p.z - eye.z});
        return {eye.x + moved.x, eye.y + moved.y, eye.z + moved.z};
    }
};

Squash MakeSquash(X86Context& ctx, int index) {
    static const uint32_t eyes = mem::AllocSystem(kMatrixSize);
    static const uint32_t eye = mem::AllocSystem(sizeof(Vec));
    uint32_t player = g_views[size_t(index)].player;
    uint32_t controller = R32(player + kPlayerController);
    float pitch = -G<float>(controller + kControllerPitch) * kRadiansPerQuarter;
    kernel::CallGuest(ctx, kPitchMatrix, {Bits(pitch), eyes});
    kernel::CallGuest(ctx, kMultiply, {player + kPlayerMatrix, eyes});
    kernel::CallGuest(ctx, kEyePosition, {eye, player, 0});
    float scene = G<float>(R32(kViews + uint32_t(index) * 4) + kViewAngle);
    float scale = std::tan(scene / 2) / std::tan(ModelAngle(index) / 2);
    return {Read(eyes), Read(eyes + kRowStride), Read(eyes + 2 * kRowStride), Read(eye), scale};
}

// a bone's position, and its matrix when asked for, as the model's projection shows them
void SquashBone(const Squash& squash, uint32_t position, uint32_t matrix) {
    Write(position, squash.Point(Read(position)));
    if (!matrix) return;
    for (uint32_t row = 0; row < 3; row++) {
        uint32_t axis = matrix + row * kRowStride;
        Write(axis, squash.Direction(Read(axis)));
    }
    Write(matrix + kMatrixPosition, squash.Point(Read(matrix + kMatrixPosition)));
}

}  // namespace

namespace game {
void ShapeView(X86Context& ctx, uint8_t* base, void (*shape)(X86Context&, uint8_t*));  // widescreen.cpp
}

// a view's angle (view index, radians), cdecl
X86_EXTERN_FUNC(__imp__sub_00025190);
X86_FUNC(sub_00025190) {
    uint16_t index = kernel::R16(ctx.esp + 4);
    float angle = G<float>(ctx.esp + 8);
    game::ShapeView(ctx, base, __imp__sub_00025190);
    if (index >= kPlayers) return;
    uint32_t view = R32(kViews + index * 4u);
    if (view && G<float>(view + kViewAngle) == angle) g_views[index].game_angle = angle;
}

// the map loader starts the game's heap over (0x70AE0 allocates from it), so the models in it are gone
X86_EXTERN_FUNC(__imp__sub_00070A40);
X86_FUNC(sub_00070A40) {
    for (ViewFov& fov : g_views) {
        fov.player = 0;
        fov.model = 0;
    }
    game::ForgetMissionNotices();
    __imp__sub_00070A40(ctx, base);
}

// a player's camera each frame (player)
X86_EXTERN_FUNC(__imp__sub_000A8A60);
X86_FUNC(sub_000A8A60) {
    uint32_t player = R32(ctx.esp + 4);
    {
        game::CrouchedEyes crouched(player);
        game::PcMapEyes eyes(player);
        __imp__sub_000A8A60(ctx, base);
    }
    UpdateView(player);
}

namespace {

using GuestFn = void (*)(X86Context&, uint8_t*);

// whether a thing has moved in the last second, as The Exchange's truck on its way: the truck stopped, rocking in place,
// and what stands still with the ground's snow on it keep their glints
bool Moved(uint32_t object) {
    using Clock = std::chrono::steady_clock;
    constexpr uint32_t kAt = 0x24;  // x, y, z
    constexpr float kStep = 0.3f;  // metres from where it last stood: a stopped truck still rocks a little
    constexpr auto kLately = std::chrono::seconds(1);
    struct Seen {
        float at[3];
        Clock::time_point moved;
    };
    static std::unordered_map<uint32_t, Seen> seen;
    float at[3] = {G<float>(object + kAt), G<float>(object + kAt + 4), G<float>(object + kAt + 8)};
    auto now = Clock::now();
    auto [it, fresh] = seen.try_emplace(object, Seen{{at[0], at[1], at[2]}, now - kLately});
    Seen& s = it->second;
    if (!fresh && std::fabs(at[0] - s.at[0]) + std::fabs(at[1] - s.at[1]) + std::fabs(at[2] - s.at[2]) > kStep) {
        s.moved = now;
        std::copy(at, at + 3, s.at);
    }
    return now - s.moved < kLately;
}

// Contact shadows are cast by people, bodies and loose things: not by the level, its doors, or what just stands in it.
// Things besides people that are moving are marked too: snow on them gets no glints or prints (backend_common.cpp
// MarkRef).
class Casting {
public:
    Casting(uint32_t object, bool figure) {
        constexpr uint32_t kObjectType = 0xDB;  // byte
        constexpr uint8_t kStill = 1;           // up to it: scenery
        constexpr uint8_t kDoor = 0x1C;
        if (on_) return;
        uint8_t type = G<uint8_t>(object + kObjectType);
        bool moving = !figure && type > kStill && Moved(object);
        bool casts = game::Opt().contact_shadows && type != kDoor && (figure || type > kStill);
        if (!casts && !moving) return;
        own_ = on_ = true;
        d3d::CastsShadows(casts, moving);
    }
    ~Casting() {
        if (!own_) return;
        on_ = false;
        d3d::CastsShadows(false, false);
    }
    Casting(const Casting&) = delete;
    Casting& operator=(const Casting&) = delete;

private:
    static inline bool on_ = false;  // a figure draws what it holds
    bool own_ = false;
};

// round a draw of the player's weapon or the hands with it: through a view that has them lower as the weapon is put away for
// the bomb (bomb_props.cpp)
class WeaponDown {
public:
    WeaponDown(X86Context& ctx, uint32_t owner) : ctx_(ctx) {
        const float down = owner ? game::BombLowers(owner) : 0;
        if (down <= 0) return;
        on_ = true, was_ = G<float>(kViewMatrix + kUpMoves);
        Set(was_ + down);
    }
    ~WeaponDown() {
        if (on_) Set(was_);
    }
    WeaponDown(const WeaponDown&) = delete;
    WeaponDown& operator=(const WeaponDown&) = delete;

private:
    static constexpr uint32_t kUpMoves = 7 * 4;  // the second row's last, which goes down
    void Set(float moves) {
        const X86Context before = ctx_;
        G<float>(kViewMatrix + kUpMoves) = moves;
        kernel::CallGuest(ctx_, kSetView, {kViewMatrix});
        ctx_ = before;
    }
    X86Context& ctx_;
    float was_ = 0;
    bool on_ = false;
};

// round a draw of the player's phone or the hands with it: through a view that has them up at the eyes while they aim it
class PhoneNear {
public:
    PhoneNear(X86Context& ctx, uint32_t owner, uint32_t view, float angle) : ctx_(ctx) {
        if (!owner) return;
        const float tall = std::tan(angle / 2) / G<float>(view + kViewZoom);
        float moved[kWords];
        for (uint32_t i = 0; i < kWords; i++) moved[i] = scene_[i] = G<float>(kViewMatrix + i * 4);
        on_ = game::PhoneView(0, moved, tall, tall * G<float>(view + kViewAspect));
        if (on_) Set(moved);
    }
    ~PhoneNear() {
        if (on_) Set(scene_);
    }
    PhoneNear(const PhoneNear&) = delete;
    PhoneNear& operator=(const PhoneNear&) = delete;

private:
    static constexpr uint32_t kWords = 16;
    void Set(const float (&matrix)[kWords]) {
        const X86Context before = ctx_;
        for (uint32_t i = 0; i < kWords; i++) G<float>(kViewMatrix + i * 4) = matrix[i];
        kernel::CallGuest(ctx_, kSetView, {kViewMatrix});
        ctx_ = before;
    }
    X86Context& ctx_;
    float scene_[kWords];
    bool on_ = false;
};

// Skyrail's level gives people and guns hardly any light though the snow about them is bright: the light its rooms cast
// on them is raised, nearly in its own colour
class SkyrailLight {
public:
    explicit SkyrailLight(uint32_t object) {
        constexpr uint32_t kDrawing = 0xCC, kRoomLight = 0x800, kSkyrail = 0x07000024;
        if (!object || !R32(kMatch) || R32(kLevel) != kSkyrail || !(R32(object + kDrawing) & kRoomLight)) return;
        object_ = object;
        for (uint32_t i = 0; i < 3; i++) was_[i] = G<uint8_t>(object + kColour + i);
        const uint32_t grey = (was_[0] + was_[1] + was_[2]) / 3;
        for (uint32_t i = 0; i < 3; i++) {
            const uint32_t more = (was_[i] * 3 + grey) / 4 * kMore / 100;  // a little less blue as well
            G<uint8_t>(object + kColour + i) = uint8_t(std::max(was_[i], std::min(more, kMost)));
        }
    }
    ~SkyrailLight() {
        for (uint32_t i = 0; object_ && i < 3; i++) G<uint8_t>(object_ + kColour + i) = uint8_t(was_[i]);
    }
    SkyrailLight(const SkyrailLight&) = delete;
    SkyrailLight& operator=(const SkyrailLight&) = delete;

private:
    static constexpr uint32_t kColour = 0xDC;
    static constexpr uint32_t kMore = 157, kMost = 145;  // percent, of 255
    uint32_t object_ = 0, was_[3] = {};
};

// a model draw (object, view, ...) from a view's object lists (0xDA890)
void DrawModel(X86Context& ctx, uint8_t* base, GuestFn original) {
    uint32_t object = R32(ctx.esp + 4);
    int index = ModelView(object);
    uint32_t view = R32(ctx.esp + 8);
    game::GunLook look(ctx, object, view);
    uint32_t owner = 0;
    for (uint32_t i = 0; i < kPlayers; i++) {
        if (object && game::PartOf(g_views[i].model, object) && view == R32(kViews + i * 4))
            owner = g_views[i].player;
    }
    uint32_t previous = owner ? game::SetFirstPersonFighter(owner) : 0;
    const bool own_angle = index >= 0 && view == R32(kViews + uint32_t(index) * 4);
    float angle = own_angle ? ModelAngle(index) : view ? G<float>(view + kViewAngle) : 0;
    const bool near_eyes = owner && game::PhoneNarrows(owner, angle);
    const PhoneNear phone(ctx, near_eyes ? owner : 0, view, angle);
    const WeaponDown down(ctx, owner);
    if (!own_angle && !near_eyes) {
        original(ctx, base);
        if (owner) game::SetFirstPersonFighter(previous);
        return;
    }
    Projection scene = SaveProjection();
    SetProjection(ctx, view, angle);
    g_drawing = true;
    original(ctx, base);
    g_drawing = false;
    RestoreProjection(ctx, scene);
    if (owner) game::SetFirstPersonFighter(previous);
}

}  // namespace

// sets the light an object is drawn in from its own (view, object), before its render below
X86_EXTERN_FUNC(__imp__sub_000D9900);
X86_FUNC(sub_000D9900) {
    const SkyrailLight light(R32(ctx.esp + 8));
    __imp__sub_000D9900(ctx, base);
}

// an actor's render, every character: also kept out of ambient occlusion so their low poly corners stay lit
X86_EXTERN_FUNC(__imp__sub_00016C20);
X86_FUNC(sub_00016C20) {
    bool marked = game::MarksCharacters() || game::MarksSurfaces();
    if (marked) d3d::MarkCharacters(true);
    const bool bomb = game::BombHidesWeapon(R32(ctx.esp + 4));
    if (!bomb) game::BeginHeldGun(ctx, R32(ctx.esp + 4));
    game::BeginKnife(bomb ? 0 : R32(ctx.esp + 4));
    game::DrawingFigure(R32(ctx.esp + 4));
    {
        const game::BombDraw with(ctx, R32(ctx.esp + 4), R32(ctx.esp + 8));
        Casting casting(R32(ctx.esp + 4), true);
        DrawModel(ctx, base, __imp__sub_00016C20);
    }
    game::DrawingFigure(0);
    game::EndKnife();
    game::EndHeldGun();
    if (marked) d3d::MarkCharacters(false);
}

// the grapple's rope from its hook to the gun (edi the player). The game stretches it before the view has moved, which
// the console's phone hid: once more as it is drawn, or it starts beside the muzzle
X86_EXTERN_FUNC(__imp__sub_000AA190);
X86_FUNC(sub_000AA190) {
    constexpr uint32_t kMultiplayer = 0x260018, kSecondPlayer = 0x1F6658;
    const uint32_t player = ctx.edi;
    game::RopeComesBack(player, __imp__sub_000AA190, ctx, base, false);
    if (!kernel::R32(kMultiplayer) || !kernel::R32(kSecondPlayer)) return;
    float hook[3];
    game::ShareRope(ctx, player, game::HookOut(player, hook) ? hook : nullptr);
}

void game::PlaceForModel(X86Context& ctx, uint32_t object, float (&at)[3]) {
    const int index = ModelView(object);
    if (index < 0) return;
    Squash back = MakeSquash(ctx, index);
    back.scale = 1 / back.scale;
    const Vec v = back.Point({at[0], at[1], at[2]});
    at[0] = v.x, at[1] = v.y, at[2] = v.z;
}

static void StretchRope(X86Context& ctx, uint8_t* base, uint32_t object) {
    const uint32_t player = game::RopeOwner(object);
    if (!player) return;
    const X86Context before = ctx;
    ctx.edi = player;
    ctx.esp -= 4;  // where it returns to
    game::RopeComesBack(player, __imp__sub_000AA190, ctx, base, true);
    ctx = before;
    constexpr uint32_t kLong = 0x90, kLength = 0xC4;  // of the rope: its matrix's row along it, which is as long as it is
    // to its length, not times it: the game leaves the matrix as it was, already that long, when the rope has just gone
    float row[3], long_ = 0;
    for (uint32_t i = 0; i < 3; i++) row[i] = G<float>(object + kLong + i * 4), long_ += row[i] * row[i];
    if (long_ <= 0) return;
    for (uint32_t i = 0; i < 3; i++) G<float>(object + kLong + i * 4) = row[i] * G<float>(object + kLength) / std::sqrt(long_);
}

// The muzzle flash of a PC or RetroWars gun is put at its muzzle in the player's update, before the view, the steps and
// the sway have moved the gun: once more as it is drawn, or it trails the gun.
static void PlaceFlash(X86Context& ctx, uint32_t object) {
    const uint32_t figure = game::FlashOwner(object);
    if (!figure) return;
    constexpr uint32_t kNodePlace = 0x13070, kAt = 0x24, kMatrixAt = 0xA0;
    static const uint32_t place = mem::AllocSystem(3 * sizeof(float));
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kNodePlace, {figure, 0, 0, place, 0});
    ctx = before;
    for (uint32_t i = 0; i < 3; i++)
        G<float>(object + kAt + i * 4) = G<float>(object + kMatrixAt + i * 4) = G<float>(place + i * 4);
}

// a part of a player's weapon while their hands have the bomb
static bool HiddenForBomb(uint32_t object) {
    for (const ViewFov& v : g_views)
        if (object && v.model && object != v.model && game::PartOf(v.model, object) && game::BombHidesWeapon(v.model)) return true;
    return false;
}

X86_EXTERN_FUNC(__imp__sub_000DA750);
X86_FUNC(sub_000DA750) {
    if (game::DrawBloodParticle(ctx, kernel::R32(ctx.esp + 4), kernel::R32(ctx.esp + 8))) {
        kernel::Return(ctx, ctx.eax, 0);
        return;
    }
    if (game::HidesPart(R32(ctx.esp + 4)) || HiddenForBomb(R32(ctx.esp + 4))) return kernel::Return(ctx, ctx.eax, 0);
    const game::BombDraw with(ctx, R32(ctx.esp + 4), R32(ctx.esp + 8));
    if (with.Skipped()) return kernel::Return(ctx, ctx.eax, 0);
    if (game::HidesSharedRope(R32(ctx.esp + 4), R32(ctx.esp + 8))) return kernel::Return(ctx, ctx.eax, 0);
    StretchRope(ctx, base, R32(ctx.esp + 4));
    PlaceFlash(ctx, R32(ctx.esp + 4));
    game::PlaceGadgetBeam(ctx, R32(ctx.esp + 4));
    game::BeginHeldPart(ctx, R32(ctx.esp + 4));
    game::FromMuzzle from_muzzle(ctx, R32(ctx.esp + 4), R32(ctx.esp + 8));
    if (from_muzzle.Skipped()) return kernel::Return(ctx, ctx.eax, 0);
    Casting casting(R32(ctx.esp + 4), false);
    DrawModel(ctx, base, __imp__sub_000DA750);
    game::EndHeldGun();
}

X86_EXTERN_FUNC(__imp__sub_00068930);
X86_FUNC(sub_00068930) {
    if (game::HidesPart(R32(ctx.esp + 4)) || HiddenForBomb(R32(ctx.esp + 4))) return kernel::Return(ctx, ctx.eax, 0);
    const game::BombDraw with(ctx, R32(ctx.esp + 4), R32(ctx.esp + 8));
    if (with.Skipped()) return kernel::Return(ctx, ctx.eax, 0);
    if (game::HidesSharedRope(R32(ctx.esp + 4), R32(ctx.esp + 8))) return kernel::Return(ctx, ctx.eax, 0);
    StretchRope(ctx, base, R32(ctx.esp + 4));
    PlaceFlash(ctx, R32(ctx.esp + 4));
    game::PlaceGadgetBeam(ctx, R32(ctx.esp + 4));
    game::BeginHeldPart(ctx, R32(ctx.esp + 4));
    game::FromMuzzle from_muzzle(ctx, R32(ctx.esp + 4), R32(ctx.esp + 8));
    if (from_muzzle.Skipped()) return kernel::Return(ctx, ctx.eax, 0);
    Casting casting(R32(ctx.esp + 4), false);
    DrawModel(ctx, base, __imp__sub_00068930);
    game::EndHeldGun();
}

// a bone of an animated model (object, bone, part, position out, matrix out or 0), cdecl
X86_EXTERN_FUNC(__imp__sub_00013070);
X86_FUNC(sub_00013070) {
    uint32_t object = R32(ctx.esp + 4);
    uint32_t bone = R32(ctx.esp + 8);
    uint32_t position = R32(ctx.esp + 16);
    uint32_t matrix = R32(ctx.esp + 20);
    __imp__sub_00013070(ctx, base);
    game::PlaceGunPoint(object, bone, position, matrix);
    game::MoveMuzzle(object, bone, position, matrix);
    int index = g_drawing ? -1 : ModelView(object);
    if (index >= 0) SquashBone(MakeSquash(ctx, index), position, matrix);
    game::AimLaserSight(matrix);
}

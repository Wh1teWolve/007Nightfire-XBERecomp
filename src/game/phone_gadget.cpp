#include "game/phone_gadget.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "common/options.h"
#include "common/save_keep.h"
#include "game/bones.h"
#include "game/fpsfixes/step.h"
#include "game/gadget_art.h"
#include "game/phone_calls.h"
#include "game/phone_model.h"
#include "game/play_clock.h"
#include "game/radar_arrows.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using bones::M;
using bones::V;
using game::kPhoneRecord;
using game::gadget_art::Goal;
using game::gadget_art::Pip;
using kernel::G;
using kernel::R32;
using kernel::W32;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C;
constexpr uint32_t kGrapple = 0x50;  // whose figure and animations it has
constexpr uint32_t kName = 0x1000E40;  // text id, ours
constexpr uint32_t kMultiplayer = 0x260018, kLevel = 0x1F658C;
constexpr uint32_t kEquinox = 0x0700001B;  // in a spacesuit
constexpr uint32_t kObjects = 0x1F6654, kViews = 0x1F661C, kViewWorld = 0x108;  // the camera, as an object's matrix
constexpr uint32_t kCharacter = 0xB8, kController = 0xBC;
constexpr uint32_t kAims = 0x50, kInHand = 0x52, kWanted = 0x53, kBefore = 0x54;  // of the character: bit 0, bytes
constexpr uint32_t kHand = 0x778, kHandState = 0xD0, kLatestGadget = 0x8C2;
constexpr uint32_t kSlots = 0x15C, kSlotSize = 12, kSlotHas = 2;
constexpr uint32_t kFindResource = 0x6B610, kGameText = 0x6D460;
constexpr uint8_t kLivingPlayer = 3;
constexpr uint8_t kFirstGadget = 0x4A, kLastGadget = 0x5E;  // of the game's own
constexpr uint8_t kUntouched = 0x7F;

bool g_in_matches = false;
bool NoPhone() { return R32(kMultiplayer) && !g_in_matches; }

uint32_t Record(uint32_t r) { return kRecords + r * kRecordSize; }

// ---- the record

// the grapple's, without what it fires
void MakeRecord() {
    constexpr uint32_t kText = 0x38;
    const uint32_t r = Record(kPhoneRecord);
    if (R32(r + kText) == kName) return;
    std::memcpy(&G<uint8_t>(r), &G<uint8_t>(Record(kGrapple)), kRecordSize);
    G<uint16_t>(r) = G<uint16_t>(r + 2) = uint16_t(kPhoneRecord);
    for (uint32_t text : {0x30u, 0x38u, 0x3Cu}) W32(r + text, kName);
    constexpr uint32_t kPlain = 0x20A0;  // the bits of the gadgets that only show something
    W32(r + 0x68, kPlain);
    for (uint32_t none : {0x6Cu, 0x70u, 0x84u, 0xB0u, 0xB4u}) W32(r + none, 0);
}

bool Loaded(X86Context& ctx) {
    for (uint32_t field : {0xA0u, 0xC0u, 0xC4u, 0xDCu})
        if (!kernel::CallGuest(ctx, kFindResource, {R32(Record(kPhoneRecord) + field)})) return false;
    return true;
}

// ---- the objectives

struct Shown {
    std::vector<Goal> goals;
    std::vector<Pip> pips;
    float heading = 0;
};
Shown g_shown;

// the rows of the pause menu's page (0x9BE20): the mission's parts up to this one, what they ask for and how it stands
void ReadGoals(X86Context& ctx) {
    constexpr uint32_t kParts = 0x17E180, kPartSize = 0x28, kPartCount = 0x18;
    constexpr uint32_t kMission = 0x25FE20, kPart = 0x25FE24;
    constexpr uint32_t kGoalSize = 0x18, kState = 0x14;
    enum { kKeepSo = 2, kOpen, kDone, kFailed };
    std::vector<Goal> goals;
    for (uint32_t i = 0; i < kPartCount; i++) {
        const uint32_t part = kParts + i * kPartSize;
        if (R32(part + 4) != R32(kMission) || R32(part + 8) > R32(kPart)) continue;
        const uint32_t list = R32(part + 0xC), count = R32(part + 0x10);
        for (uint32_t k = 0; list && k < count && k < 32; k++) {
            const uint32_t goal = list + k * kGoalSize, state = R32(goal + kState);
            if (state < kKeepSo || state > kFailed) continue;
            const uint32_t text = kernel::CallGuest(ctx, kGameText, {R32(goal), 0});
            if (!text) continue;
            std::string words;
            for (uint32_t c = 0; c < 200 && G<char>(text + c); c++) words += G<char>(text + c);
            goals.push_back({game::gadget_art::Plain(words), state == kDone     ? Goal::State::Done
                                                             : state == kFailed ? Goal::State::Failed
                                                                                : Goal::State::Open});
        }
    }
    g_shown.goals = std::move(goals);
}

// ---- the map

// Night Shift's security guards, not Phoenix's men, are bystanders to the game. The Exchange has one of their class, who
// is no threat.
bool IsThreat(uint32_t data) {
    constexpr uint32_t kSide = 0x44, kClass = 0xAB;
    constexpr uint8_t kEnemy = 1, kBystander = 3, kSecurity = 0xD;
    constexpr uint32_t kNightShift = 0x07000009, kNightShiftOffices = 0x0700000A;  // the roof's are enemies
    const uint8_t side = G<uint8_t>(data + kSide);
    if (side == kEnemy) return true;
    const uint32_t level = R32(kLevel);
    return side == kBystander && G<uint8_t>(data + kClass) == kSecurity && (level == kNightShift || level == kNightShiftOffices);
}

// everyone who would shoot the player and still can, seen or not, as the matches' radar has them
void ReadPips(uint32_t player, const M& eyes) {
    constexpr uint32_t kFirst = 0x1DF34C, kNext = 0x14, kFlags = 0xCC, kGone = 0x10;
    const V ahead = bones::Unit({eyes.r[2].x, 0, eyes.r[2].z});
    // the camera's first axis points left
    const V right = bones::Unit({-eyes.r[0].x, 0, -eyes.r[0].z});
    const float east = right.x * ahead.z - right.z * ahead.x < 0 ? -1.0f : 1.0f;
    g_shown.heading = std::atan2(east * ahead.x, ahead.z);
    g_shown.pips.clear();
    const V own = {G<float>(player + bones::kPosition), G<float>(player + bones::kPosition + 4), G<float>(player + bones::kPosition + 8)};
    for (uint32_t o = R32(kFirst), n = 0; o && n < 4000; o = R32(o + kNext), n++) {
        if (G<uint8_t>(o + bones::kObjectType) != bones::kCharacter || !R32(o + bones::kRoom) || R32(o + kFlags) & kGone) continue;
        const uint32_t data = R32(o + bones::kObjectData);
        if (!data || !IsThreat(data) || !(G<float>(data + bones::kHealth) > 0)) continue;
        const V to = V{G<float>(o + bones::kPosition), G<float>(o + bones::kPosition + 4), G<float>(o + bones::kPosition + 8)} - own;
        constexpr float kReach = game::gadget_art::kMapReach;
        Pip pip{bones::Dot(to, right), bones::Dot(to, ahead), to.y > game::kRadarStorey ? 1 : to.y < -game::kRadarStorey ? -1 : 0};
        const float far = std::max(std::fabs(pip.right), std::fabs(pip.ahead));
        if (far >= kReach) continue;
        pip.seen = std::clamp((kReach - far) / 3, 0.0f, 1.0f);  // they fade in at its sides
        g_shown.pips.push_back(pip);
    }
}

// ---- the way up to the eyes

struct Near {
    float up = 0;  // 1 at the eyes
    M at{};        // its screen from the camera, as the figure had it when last drawn
    bool seen = false;
    uint32_t frame = ~0u;  // the one by is made for
    M by{};                // what moves the figure in the world
    Clock::time_point last;
};
Near g_near[4];

M Mix(const M& a, const M& b, float w) {
    M m;
    m.r[0] = bones::Unit(bones::Mix(a.r[0], b.r[0], w));
    const V up = bones::Mix(a.r[1], b.r[1], w);
    m.r[1] = bones::Unit(up - m.r[0] * bones::Dot(up, m.r[0]));
    m.r[2] = bones::Cross(m.r[0], m.r[1]);
    m.t = bones::Mix(a.t, b.t, w);
    return m;
}

float Eased(float t) { return t * t * (3 - 2 * t); }

bool Whole(const M& m) { return bones::Finite(m.r[0]) && bones::Finite(m.r[1]) && bones::Finite(m.t); }

const bool g_forgets = [] {
    save::Register([]() -> save::Copy { return nullptr; }, [](const void*) { for (Near& n : g_near) n = {}; });
    return true;
}();

// the phone's screen in its mesh: the middle, across and up
constexpr char kScreenMesh[] = "CellPhoneBase_GLOW";
constexpr V kMiddle{0.0077f, 0.0567f, 0.0138f}, kAcross{-0.0092f, 0.0203f, -0.0786f}, kUpward{-0.0046f, 0.0750f, 0.0199f};

// the screen from the camera, whose axes are left, up and ahead, as the figure holds it at rest
constexpr V kIdleAxes[]{{-0.8818f, -0.1643f, -0.4420f}, {-0.3207f, 0.8961f, 0.3068f}, {0.3457f, 0.4123f, -0.8429f}},
            kIdlePlace{-0.1982f, -0.2519f, 0.7117f};

uint32_t Held(uint32_t player) {
    const uint32_t character = player ? R32(player + kCharacter) : 0;
    return character ? G<uint8_t>(character + kInHand) : 0;
}

}  // namespace

void game::PhoneInMatches(bool there) { g_in_matches = there; }

bool game::PhoneInHand(uint32_t player) {
    return player && !NoPhone() && G<uint8_t>(player + bones::kObjectType) == kLivingPlayer && Held(player) == kPhoneRecord;
}

bool game::PhoneIsOut(uint32_t player) {
    if (!PhoneInHand(player)) return false;
    const uint32_t controller = R32(player + kController), hand = controller ? R32(controller + kHand) : 0;
    const int16_t state = hand ? G<int16_t>(hand + kHandState) : 0;
    return hand && !(state >= 1 && state <= 4);
}

bool game::HasPhone(uint32_t player) {
    if (!player || NoPhone() || G<uint8_t>(player + bones::kObjectType) != kLivingPlayer) return false;
    const uint32_t controller = R32(player + kController);
    return controller && G<uint8_t>(controller + kSlots + kPhoneRecord * kSlotSize + kSlotHas);
}

bool game::PhoneRaised(uint32_t player) { return g_near[0].up > 0 && R32(kObjects) == player && PhoneInHand(player); }

void game::PhoneFrame(X86Context& ctx, uint32_t player) {
    PhoneCallsFrame(ctx, player);
    if (!player || NoPhone() || R32(kObjects) != player || G<uint8_t>(player + bones::kObjectType) != kLivingPlayer) return;
    const uint32_t controller = R32(player + kController), character = R32(player + kCharacter);
    const uint32_t hand = controller ? R32(controller + kHand) : 0, view = R32(kViews);
    if (!hand || !character || !view) return;
    const X86Context before = ctx;
    const auto now = game::PlayNow();
    const uint32_t slot = controller + kSlots + kPhoneRecord * kSlotSize;
    if (!G<uint8_t>(slot + kSlotHas) && R32(kLevel) != kEquinox) {
        constexpr auto kAgain = std::chrono::seconds(1);
        static Clock::time_point tried;
        if (now - tried > kAgain) {
            tried = now;
            MakeRecord();
            if (Loaded(ctx)) G<uint16_t>(slot) = 1, G<uint8_t>(slot + kSlotHas) = 1, G<uint8_t>(slot + kSlotHas + 2) = 0;
        }
    }
    Near& n = g_near[0];
    const float step = std::min(std::chrono::duration<float>(now - n.last).count(), 0.1f);
    n.last = now;
    if (!PhoneInHand(player)) {
        n = {.last = now};
        ctx = before;
        return;
    }
    constexpr auto kReads = std::chrono::milliseconds(250);
    static Clock::time_point read;
    if (now - read > kReads) read = now, ReadGoals(ctx);
    ReadPips(player, bones::Load(view + kViewWorld));
    constexpr float kTakes = 0.32f;  // seconds up and down
    const int16_t state = G<int16_t>(hand + kHandState);
    const bool changes = state >= 1 && state <= 4;  // it is put away or taken out
    const bool aims = G<uint8_t>(character + kAims) & 1 && !changes && n.seen;
    n.up = std::clamp(n.up + (aims ? step : -step) / kTakes, 0.0f, 1.0f);
    ctx = before;
}

void game::FillPhone(gadget_art::Moment& m) {
    m.goals = g_shown.goals;
    m.pips = g_shown.pips;
    m.heading = g_shown.heading;
    FillCall(m.call);
}

game::PhoneStep::PhoneStep(uint32_t player, int step, bool gadgets) : step_(step), gadgets_(gadgets) {
    if (!player || NoPhone() || R32(kObjects) != player) return;
    const uint32_t character = R32(player + kCharacter), controller = R32(player + kController);
    if (!character || !controller || !G<uint8_t>(controller + kSlots + kPhoneRecord * kSlotSize + kSlotHas)) return;
    character_ = character, controller_ = controller;
    held_ = G<uint8_t>(character + kInHand);
    if (held_ == kPhoneRecord) G<uint8_t>(character + kInHand) = kFirstGadget;
    was_before_ = std::exchange(G<uint8_t>(character + kBefore), kUntouched);
}

game::PhoneStep::~PhoneStep() {
    if (!character_) return;
    uint8_t &wanted = G<uint8_t>(character_ + kWanted), &before = G<uint8_t>(character_ + kBefore);
    const bool steps = before != kUntouched;  // the game looked for the next one
    if (steps) before = held_;
    else before = was_before_;
    if (held_ == kPhoneRecord) {
        G<uint8_t>(character_ + kInHand) = kPhoneRecord;
        uint16_t& last = G<uint16_t>(controller_ + kLatestGadget);
        if (last == kFirstGadget && (steps || wanted != kPhoneRecord)) last = kPhoneRecord;
        const bool has = G<uint8_t>(controller_ + kSlots + kFirstGadget * kSlotSize + kSlotHas);
        if (wanted == kFirstGadget && !has) wanted = kPhoneRecord;  // there is no other
        return;
    }
    if (!gadgets_ || !steps) return;
    // it comes where the gadgets' round starts over, and when there is none
    const bool gadget = held_ >= kFirstGadget && held_ <= kLastGadget;
    const bool over = !gadget ? wanted == held_ : step_ > 0 ? wanted <= held_ : wanted >= held_;
    if (over) wanted = kPhoneRecord;
}

void game::SeePhone(uint32_t item, uint32_t matrix) {
    constexpr uint32_t kMeshes = 0x2A0E68, kMeshName = 0x2C;
    const uint32_t player = R32(kObjects);
    if (!item || !matrix || !PhoneInHand(player)) return;
    const uint32_t number = R32(item + 4), mesh = number < 0x800 ? R32(kMeshes + number * 4) : 0, view = R32(kViews);
    if (!mesh || !view || std::strncmp(&G<char>(mesh + kMeshName), kScreenMesh, sizeof kScreenMesh)) return;
    const M held = bones::Load(matrix);
    M screen, from_eyes;
    screen.r[0] = bones::Unit(bones::Turned(kAcross, held));
    const V up = bones::Turned(kUpward, held);
    screen.r[1] = bones::Unit(up - screen.r[0] * bones::Dot(up, screen.r[0]));
    screen.r[2] = bones::Cross(screen.r[0], screen.r[1]);
    screen.t = held.t + bones::Turned(kMiddle, held) - screen.r[1] * PhoneGlass().below;
    if (!bones::Inverse(bones::Load(view + kViewWorld), from_eyes)) return;
    Near& n = g_near[0];
    n.at = bones::Then(screen, from_eyes);
    n.seen = Whole(n.at);
}

bool game::PhoneNarrows(uint32_t player, float& angle) {
    constexpr float kAngle = 0.46f;  // radians, up and down
    const Near& n = g_near[0];
    if (R32(kObjects) != player || !n.seen || !PhoneInHand(player)) return false;
    angle = std::min(angle, kAngle);
    return true;
}

bool game::PhoneView(uint32_t index, float camera[16], float tall, float wide) {
    // how it is held: the screen's height of the view's, and how far right of the middle and how high its own middle is,
    // of half the view's; radians turned to the eyes; how much of its sway is left
    struct Hold {
        float fills, right, high, leans, tips, sways;
    };
    constexpr Hold kRest{0.21f, 0.42f, -0.31f, 0.18f, 0.14f, 0.55f}, kRaised{0.38f, 0.40f, 0.02f, 0.12f, 0.02f, 0.35f};
    const M idle{{kIdleAxes[0], kIdleAxes[1], kIdleAxes[2]}, kIdlePlace};
    if (index != 0 || !PhoneInHand(R32(kObjects))) return false;
    Near& n = g_near[0];
    const uint32_t view = R32(kViews), frame = R32(kFrameCount);
    if (!n.seen || !view) return false;
    const M eyes = bones::Load(view + kViewWorld);
    if (n.frame != frame) {  // once, or its parts would come apart
        n.frame = frame;
        const PhoneScreen glass = PhoneGlass();
        auto held = [&](const Hold& hold) {
            const float far = glass.tall / (2 * hold.fills * tall);
            const float c = std::cos(hold.leans), s = std::sin(hold.leans), u = std::cos(hold.tips), v = std::sin(hold.tips);
            M m;
            m.r[0] = {-c, 0, -s}, m.r[1] = {-s * v, u, c * v}, m.r[2] = bones::Cross(m.r[0], m.r[1]);
            m.t = {-hold.right * wide * far, hold.high * tall * far, far};
            return m;
        };
        M still, back;
        if (!bones::Inverse(idle, still) || !bones::Inverse(n.at, back)) return false;
        const M moved = bones::Then(n.at, still);  // from how it rests, in the screen's own axes
        // small moves are its sway; on its way in and out of the view the figure has all of its own
        constexpr float kSway = 0.03f, kGoes = 0.10f;  // metres
        const float far = bones::Length(n.at.t - idle.t) + 0.1f * (1 - bones::Dot(n.at.r[1], idle.r[1]));
        const float goes = Eased(std::clamp((far - kSway) / (kGoes - kSway), 0.0f, 1.0f)), up = Eased(n.up);
        const Hold hold{std::lerp(kRest.fills, kRaised.fills, up), std::lerp(kRest.right, kRaised.right, up), std::lerp(kRest.high, kRaised.high, up),
                        std::lerp(kRest.leans, kRaised.leans, up), std::lerp(kRest.tips, kRaised.tips, up), std::lerp(kRest.sways, kRaised.sways, up)};
        const M there = held(hold);
        const M now = Mix(there, bones::Then(moved, there), hold.sways + (1 - hold.sways) * goes);
        n.by = bones::Then(back, now);
    }
    M from_eyes, stays;
    if (!bones::Inverse(eyes, from_eyes)) return false;
    const M moves = bones::Then(bones::Then(from_eyes, n.by), eyes);
    if (!bones::Inverse(moves, stays)) return false;
    // the camera goes the other way instead; its axes are the matrix's columns, its place the last
    M sees;
    for (int k = 0; k < 3; k++) sees.r[k] = {camera[k], camera[4 + k], camera[8 + k]};
    sees.t = {camera[3], camera[7], camera[11]};
    sees = bones::Then(sees, stays);
    for (int k = 0; k < 3; k++) camera[k] = sees.r[k].x, camera[4 + k] = sees.r[k].y, camera[8 + k] = sees.r[k].z;
    camera[3] = sees.t.x, camera[7] = sees.t.y, camera[11] = sees.t.z;
    return true;
}

bool game::PosesPhoneHand(uint32_t object) {
    const uint32_t player = R32(kObjects);
    if (!object || !PhoneInHand(player)) return false;
    const uint32_t controller = R32(player + kController);
    return controller && object == R32(controller + kHand);
}

// How far down the phone the hand is, 1 in its hold: it is drawn by its middle, as the figure grips what it draws, and the
// hand slides down as it comes up. It goes the other way as it is put away.
static float HandSlid() {
    constexpr uint32_t kFigure = 0xB8, kFigureAnimation = 0x7C, kDraw = 0xC0, kAway = 0xC4;
    constexpr uint32_t kAnimationId = 0x70, kAnimationFrame = 0x8C, kAnimationFrames = 0xAC;  // pc_guns.cpp
    const uint32_t player = R32(kObjects), controller = player ? R32(player + kController) : 0, hand = controller ? R32(controller + kHand) : 0;
    const uint32_t body = hand ? R32(hand + kFigure) : 0, animation = body ? R32(body + kFigureAnimation) : 0;
    const uint32_t id = animation ? R32(animation + kAnimationId) : 0;
    const float frames = animation ? float(G<uint16_t>(animation + kAnimationFrames)) : 0;
    if (!id || frames < 2) return 1;
    const float at = std::clamp((G<float>(animation + kAnimationFrame) - 1) / (frames - 1), 0.0f, 1.0f);
    if (id == R32(Record(kPhoneRecord) + kDraw)) return Eased(std::clamp((at - 0.38f) / 0.57f, 0.0f, 1.0f));
    if (id == R32(Record(kPhoneRecord) + kAway)) return 1 - Eased(std::clamp((at - 0.05f) / 0.5f, 0.0f, 1.0f));
    return 1;
}

void game::PosePhoneHand(uint32_t instance) {
    constexpr uint32_t kSkinMade = 8;  // in bones::kMade
    constexpr uint32_t kUpperArm = 19, kPalm = 21, kEnd = 37;  // the palm, then the fingers' joints
    // how the hand turns and moves from where the figure has it, in the palm's own axes
    static constexpr M kHolds{{{0.9540f, 0.2999f, -0.0046f}, {-0.2904f, 0.9197f, -0.2640f}, {-0.0750f, 0.2532f, 0.9645f}},
                             {0.0638f, -0.1725f, -0.0108f}};
    const uint32_t world = R32(instance + bones::kWorld);
    if (!world) return;
    auto bone = [&](uint32_t i) { return world + i * bones::kMatrixSize; };
    const M palm = bones::Load(bone(kPalm));
    M from_palm;
    if (!bones::Inverse(palm, from_palm)) return;
    constexpr float kDrawnBy = 0.35f;  // of the way down
    M hold = kHolds;
    hold.t = hold.t * std::lerp(kDrawnBy, 1.0f, HandSlid());
    const M held = bones::Then(hold, palm), turn = bones::Then(from_palm, held);
    for (uint32_t i = kUpperArm; i < kEnd; i++) {
        M m = bones::Load(bone(i));
        if (i < kPalm) m.t = m.t + held.t - palm.t;
        else m = bones::Then(m, turn);
        bones::Store(bone(i), m);
    }
    W32(instance + bones::kMade, R32(instance + bones::kMade) & ~kSkinMade);
}

uint32_t game::PhoneText(uint32_t id) {
    if (id != kName) return 0;
    const char* name = "Phone";
    switch (GameLanguage()) {
        case kFrench: name = "T\xE9l\xE9phone"; break;
        case kGerman: name = "Handy"; break;
        case kSpanish: name = "Tel\xE9" "fono"; break;
        case kItalian: name = "Telefono"; break;
        case kDutch: name = "Telefoon"; break;
        case kSwedish: name = "Telefon"; break;
        default: break;
    }
    constexpr uint32_t kSize = 0x20;
    static const uint32_t text = mem::AllocSystem(kSize);
    // under the ammo counter it would stand on the phone's own screen
    strcpy_s(&G<char>(text), kSize, g_near[0].up > 0 ? "" : name);
    return text;
}

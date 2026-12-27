// The laser watch in an enemy's face blinds them for a moment. The game has characters blinded already, by a flash
// grenade (message 0x18, state 0x4D and on), and knows there who can be and when. The watch's shots reach a character
// (0x364F0) but are passed over there, so one that meets the face sends the grenade's message.
//
// A grenade's victims drop their gun, sink down and stay so for some ten seconds, and any hit is death to them. Those the
// watch blinded enter the state another way: they keep the gun, take their hands to their face and stagger for kSeconds,
// then go back to the fight as after a grenade, and a hit or a punch meanwhile hurts as it would at any other time. The upgraded
// watch, a record of its own with twice the reach, blinds for longer. It blinds civilians too, and a blinded civilian
// fails the mission as a dead one does (0x3E010): with the same words, where the game would have that one's death.
#include <unordered_set>

#include "common/guest_call.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "game/bones.h"
#include "game/character_hit.h"
#include "game/fpsfixes/step.h"
#include "game/pc_guns.h"

namespace {

using namespace bones;

constexpr float kSeconds = 2.5f;
constexpr float kUpgradedSeconds = 5.0f;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kMostPlayers = 4;
constexpr uint32_t kPlayers = 0x1F6654;

// a shot's contact and the shot
constexpr uint32_t kContactObject = 0x4C;
constexpr uint8_t kShot = 5;
constexpr uint32_t kShooter = 0x24;  // in the shot's data
constexpr uint32_t kRecord = 0x38;   // its weapon record
constexpr uint32_t kRecordBase = 0x02;
constexpr uint16_t kLaserWatch = 0x4E;
constexpr uint16_t kUpgradedWatch = 0x4F;

// the character's data
constexpr uint32_t kSide = 0x44;  // byte
constexpr uint8_t kFriend = 2, kBystander = 3;
constexpr uint32_t kState = 0xF0;
constexpr uint32_t kTimerOn = 0x918;    // byte
constexpr uint32_t kTimerFrame = 0x91C;  // the frame count it runs out at
constexpr uint32_t kTimerSource = 0x920;

constexpr uint32_t kBlinded = 0x4D, kRecovers = 0x4F;
constexpr uint32_t kFights = 0x56;  // picks what to do next, as after a grenade

// the mission failed by harm to a civilian, as 0x3E010 has it when one dies
constexpr uint32_t kLevel = 0x1F658C;
constexpr uint32_t kNightShift = 0x7000009, kNightShiftEnd = 0x700000A;  // their guards are civilians who may come to harm
constexpr uint32_t kBrain = 0x0C;          // in the character's data
constexpr uint32_t kMayBeHarmed = 0x64BE0;  // cdecl (brain), a byte
constexpr uint32_t kFailWith = 0x9BDB0;     // cdecl (text)
constexpr uint32_t kHarmedCivilian = 0x4000034;
constexpr uint32_t kFailedByHarm = 0x1DF198, kFailedAt = 0x1DF5A8, kClock = 0x1F65B4;

// what a state is told (its fourth argument, the kind first)
constexpr uint32_t kEnters = 1;
constexpr uint32_t kPunched = 6, kShotHit = 8, kBlastHit = 9, kStunned = 0x19;  // by a stunner
constexpr uint32_t kTimer = 0xC;
constexpr uint32_t kFlash = 0x18;

constexpr uint32_t kTell = 0x31830;      // cdecl (object, message, source, frames from now)
constexpr uint32_t kSetState = 0x4E320;  // cdecl (brain, state, 0)
constexpr uint32_t kSetMood = 0x31D30;   // cdecl (mood, actor)
constexpr uint32_t kShaken = 2;
constexpr uint32_t kPlay = 0x341C0;      // cdecl (action, variant, state after, message after, 0, 0, actor)
constexpr uint32_t kReels = 0x2D;        // the action: one of the two a grenade starts with
constexpr uint32_t kReady = 0x0A;        // stands with the gun ready; the game has another for those without
constexpr uint32_t kTakeHit = 0x3E6A0;   // cdecl (actor, message, state after, flinches)
constexpr uint32_t kActorData = 0x04;
constexpr uint32_t kActorBrain = 0x0C;

constexpr uint32_t kHead = 5;  // the bone, where the neck ends

std::unordered_set<uint32_t> g_blinded;  // the data of those the watch blinded
save::Keep g_keep{g_blinded};
bool g_telling = false;
float g_seconds = kSeconds;  // of the one being told

// how long a player's watch shot blinds, 0 if it is not one
float FromWatch(uint32_t contact) {
    uint32_t shot = R32(contact + kContactObject);
    if (!shot || G<uint8_t>(shot + kObjectType) != kShot) return 0;
    uint32_t data = R32(shot + kObjectData);
    uint32_t record = data ? R32(data + kRecord) : 0;
    uint16_t watch = record ? G<uint16_t>(record + kRecordBase) : 0;
    if (watch != kLaserWatch && watch != kUpgradedWatch) return 0;
    uint32_t shooter = R32(data + kShooter);
    for (uint32_t i = 0; i < kMostPlayers; i++) {
        if (shooter && shooter == R32(kPlayers + i * 4)) return watch == kUpgradedWatch ? kUpgradedSeconds : kSeconds;
    }
    return 0;
}

bool CanBeBlinded(uint32_t object, uint32_t data) {
    if (!data || G<uint8_t>(object + kObjectType) != kCharacter || G<float>(data + kHealth) <= 0.0f) return false;
    uint8_t side = G<uint8_t>(data + kSide);
    uint32_t state = R32(data + kState);
    return side != kFriend && (state < kBlinded || state > kRecovers);
}

// the beam meets the front of the head
bool InTheFace(X86Context& ctx, uint32_t object, uint32_t contact) {
    constexpr float kChin = -0.02f;   // over the neck's end
    constexpr float kCrown = 0.3f;
    constexpr float kAside = 0.2f;
    constexpr float kFrom = 0.25f;    // how much the beam comes from ahead: the cosine
    uint32_t holder = R32(object + kHolder), parents = 0;
    if (!holder || !Human(holder + 0x58, parents)) return false;
    game::Wound met = game::WoundOf(ctx, R32(contact + kContactObject), contact, object);
    M head = Load(R32(holder + 0x58 + kWorld) + kHead * kMatrixSize);
    V off = V{met.at[0], met.at[1], met.at[2]} - head.t;
    V way{met.shot[0], met.shot[1], met.shot[2]};
    float up = Dot(off, head.r[1]);
    return up > kChin && up < kCrown && Length(off - head.r[1] * up) < kAside && Dot(way, head.r[2]) < -kFrom;
}

// a state's function, cdecl (actor, state, object's id, message)
uint32_t DataOf(X86Context& ctx) { return R32(R32(ctx.esp + 4) + kActorData); }
uint32_t MessageOf(X86Context& ctx) { return R32(R32(ctx.esp + 0x10)); }

}  // namespace

// what a character touched, cdecl (object, contact) with its data in eax
X86_EXTERN_FUNC(__imp__sub_000364F0);
X86_FUNC(sub_000364F0) {
    uint32_t data = ctx.eax, object = R32(ctx.esp + 4), contact = R32(ctx.esp + 8);
    {
        game::ShotAsLender as_lender(contact);  // a mission P90 does not put to sleep, its MP9 and minigun do hurt
        __imp__sub_000364F0(ctx, base);
    }
    float seconds = game::Opt().laser_blinds && !R32(kMultiplayer) && contact ? FromWatch(contact) : 0;
    if (!seconds || !CanBeBlinded(object, data)) return;
    X86Context before = ctx;
    if (InTheFace(ctx, object, contact)) {
        g_seconds = seconds;
        g_telling = true;
        kernel::CallGuest(ctx, kTell, {object, kFlash, 0, 0});
        g_telling = false;
        uint32_t level = R32(kLevel);
        bool civilian = G<uint8_t>(data + kSide) == kBystander && (level < kNightShift || level > kNightShiftEnd);
        if (civilian && g_blinded.contains(data) && !(kernel::CallGuest(ctx, kMayBeHarmed, {R32(data + kBrain)}) & 0xFF)) {
            kernel::CallGuest(ctx, kFailWith, {kHarmedCivilian});
            G<uint8_t>(kFailedByHarm) = 1;
            G<uint32_t>(kFailedAt) = R32(kClock);
        }
    }
    ctx = before;
}

X86_EXTERN_FUNC(__imp__sub_00055FC0);
X86_FUNC(sub_00055FC0) {
    uint32_t actor = R32(ctx.esp + 4), data = DataOf(ctx), message = MessageOf(ctx);
    if (message == kEnters) {
        g_blinded.erase(data);
        if (!g_telling) return __imp__sub_00055FC0(ctx, base);
        g_blinded.insert(data);
        kernel::CallGuest(ctx, kSetMood, {kShaken, actor});
        kernel::CallGuest(ctx, kPlay, {kReels, 0, 0, 0, 0, 0, actor});
        G<uint32_t>(data + kTimerFrame) = R32(game::kFrameCount) + uint32_t(g_seconds * G<float>(game::kRate));
        G<uint32_t>(data + kTimerSource) = 0;
        G<uint8_t>(data + kTimerOn) = 1;
    } else if (!g_blinded.contains(data)) {
        return __imp__sub_00055FC0(ctx, base);
    } else if (message == kTimer) {
        // the action runs on for twice as long, and the fight would wait for it
        kernel::CallGuest(ctx, kPlay, {kReady, 0, 0, 0, 0, 0, actor});
        kernel::CallGuest(ctx, kSetState, {R32(actor + kActorBrain), kFights, 0});
    } else if (message == kPunched || message == kShotHit || message == kBlastHit || message == kStunned) {
        kernel::CallGuest(ctx, kTakeHit, {actor, R32(ctx.esp + 0x10), 0, 0});
    } else {
        return __imp__sub_00055FC0(ctx, base);
    }
    kernel::Return(ctx, 1, 0);
}

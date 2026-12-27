// The Ruger MP9's silencer: see mp9_silencer.h.
#define NOMINMAX
#include "game/mp9_silencer.h"

#include <algorithm>
#include <cmath>

#include "game/gun_look.h"
#include "game/pc_guns.h"
#include "game/weapon_models.h"
#include "kernel/memory.h"

namespace {

using bones::M;
using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kPlayers = 0x1F6654, kMultiplayer = 0x260018;
constexpr uint32_t kCharacter = 0xB8, kController = 0xBC, kWeaponInHand = 0x52, kHand = 0x778, kHandState = 0xD0;
constexpr int16_t kChanging = 8;
constexpr uint32_t kFigure = 0xB8, kFigureAnimation = 0x7C, kObjectMatrix = 0x70;
constexpr uint32_t kAnimationId = 0x70, kAnimationFrame = 0x8C, kAnimationSpeed = 0x94, kAnimationFrames = 0xAC;  // pc_guns.cpp
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C, kRecordChange = 0xC8;

// The change is the console's own for its MP5K: the gun turns away to the left, the hand screws the silencer on or off out
// of the view, and both come back. What it does to that gun's bones moves this one's, from how the hands hold it at rest.
// A level without that animation has the gun go down and come up again.
constexpr uint32_t kMp5kOn = 0x600056D, kMp5kOff = 0x600056E;
constexpr uint32_t kLeftFirst = 1, kLeftForearm = 2, kLeftWrist = 3, kLeftLast = 18, kLeftSleeve = 37, kGunBone = 38;
constexpr float kDips = 1.1f, kDip = 0.5f;  // seconds, metres
constexpr float kSwaps = 0.5f;              // of the animation: the silencer is on the gun from here on, or no longer
constexpr float kBrings = 0.27f, kTakes = 0.70f;  // the hand has it from here, or up to here
constexpr float kSettles = 0.10f;                 // its way between the hand and the gun
constexpr bones::V kMiddle = {-0.0922f, 0.1926f, 0.3783f};  // of the silencer, in the gun's mesh (tools/gadgets/make_weapons.py)

struct Change {
    uint32_t figure = 0, body = 0;
    bool changes = false, on = false, console = false;  // it goes on; the MP5K's animation plays
    float at = 0;                                       // of the animation
    uint32_t count = 0;                                 // of bones, 0 before the gun was held at rest
    M rest[bones::kBones], first[bones::kBones];        // in the figure's space: at rest, and as the animation begins
    bool begun = false;
    bones::V palm;  // the free hand's, in the figure's space
} g_changes[4];
uint32_t g_own_change = 0;  // the MP9's, of the console

float Ease(float v) {
    v = std::clamp(v, 0.0f, 1.0f);
    return v * v * (3 - 2 * v);
}

Change* ChangeOf(uint32_t figure) {
    for (Change& c : g_changes)
        if (figure && c.figure == figure) return &c;
    return nullptr;
}

}  // namespace

bool game::Mp9Here() { return Mp9ModelHere(); }

uint32_t game::WithoutPcMp9(uint32_t weapon) { return weapon == kPcGun + kSilencedMp9Gun && Mp9Here() ? kMp9 : weapon; }

void game::SilenceMp9(uint32_t record) {
    constexpr uint32_t kSilencedText = 0x500000F, kModeName = 0x30;
    if (!Mp9Here() || R32(record + kModeName) == kSilencedText) return;
    const uint32_t plain = kRecords + kMp9 * kRecordSize, modes = R32(record + 4);
    if (R32(plain) != (kMp9 << 16 | kMp9)) return;  // lent
    for (uint32_t i = 4; i < kRecordSize; i += 4) W32(record + i, R32(plain + i));
    W32(record + 4, modes);
    W32(record + kModeName, kSilencedText);
    // no flash, light or noise, as the console's silenced weapons have it, and a shot of theirs: the MP5K's, which every
    // match has loaded, or Bond's P99's
    for (uint32_t at : {0x48u, 0x4Cu, 0x54u, 0x58u, 0x64u}) W32(record + at, 0);
    W32(record + 0x50, R32(record + 0x50) & 0xFF);
    W32(record + 0x68, R32(record + 0x68) | 0x880);
    W32(record + 0x60, 0x426);
}

uint32_t game::Mp9Sound(uint32_t object, uint32_t id) {
    constexpr uint32_t kRaise = 0x282, kLower = 0x283, kMp5kShot = 0x1FB, kP99Shot = 2;
    if (id == kRaise || id == kLower || !Mp9Here()) return id;
    for (uint32_t i = 0; object && i < 4; i++) {
        if (R32(kPlayers + i * 4) != object) continue;
        const uint32_t character = R32(object + kCharacter), controller = R32(object + kController), hand = controller ? R32(controller + kHand) : 0;
        if (!character || !hand || G<int8_t>(character + kWeaponInHand) != int8_t(kMp9Silenced) || PcGunAt(kMp9Silenced) >= 0) return id;
        if (G<int16_t>(hand + kHandState) == kHandFiring) return R32(kMultiplayer) ? kMp5kShot : kP99Shot;
    }
    return id;
}

void game::ForgetMp9Changes() {
    for (Change& c : g_changes) c.figure = c.count = 0, c.changes = c.begun = false;
    // the next level may not have the MP5K's animation, and what lends its record to another gun wants all it names
    if (!g_own_change) return;
    for (uint32_t mode : {kMp9, kMp9Silenced}) {
        uint32_t& change = G<uint32_t>(kRecords + mode * kRecordSize + kRecordChange);
        if (change == kMp5kOn || change == kMp5kOff) change = g_own_change;
    }
}

void game::Mp9Frame(X86Context& ctx, uint32_t player) {
    constexpr uint32_t kFindResource = 0x6B610;
    for (uint32_t i = 0; player && i < 4; i++) {
        if (R32(kPlayers + i * 4) != player) continue;
        Change& c = g_changes[i];
        const bool changed = c.changes;
        const uint32_t had = c.figure;
        c.figure = 0, c.changes = false;
        const uint32_t character = R32(player + kCharacter), controller = R32(player + kController), hand = controller ? R32(controller + kHand) : 0;
        if (!character || !hand || !Mp9Here()) return;
        const uint32_t weapon = uint32_t(G<int8_t>(character + kWeaponInHand)), body = R32(hand + kFigure);
        const int16_t state = G<int16_t>(hand + kHandState);
        if ((weapon != kMp9 && weapon != kMp9Silenced) || PcGunAt(weapon) >= 0 || !body || (state != 0 && state != kChanging)) return;
        c.figure = hand, c.body = body;
        if (had != hand) c.count = 0;
        if (state == 0) {  // the next change's animation
            for (uint32_t mode : {kMp9, kMp9Silenced}) {
                const uint32_t wants = kRecords + mode * kRecordSize + kRecordChange, theirs = mode == kMp9 ? kMp5kOff : kMp5kOn;
                if (had == hand) break;
                if (!g_own_change) g_own_change = R32(wants);
                const X86Context before = ctx;
                W32(wants, kernel::CallGuest(ctx, kFindResource, {theirs}) ? theirs : g_own_change);
                ctx = before;
            }
            return;
        }
        const uint32_t animation = R32(body + kFigureAnimation), id = animation ? R32(animation + kAnimationId) : 0;
        if (!id || id != R32(kRecords + weapon * kRecordSize + kRecordChange)) return;
        const float frames = float(G<uint16_t>(animation + kAnimationFrames));
        if (frames < 2) return;
        c.changes = true, c.on = weapon == kMp9Silenced, c.console = id == kMp5kOn || id == kMp5kOff;
        if (!changed) c.begun = false, G<float>(animation + kAnimationFrame) = 1;
        c.at = std::clamp((G<float>(animation + kAnimationFrame) - 1) / (frames - 1), 0.0f, 1.0f);
        if (!c.console) G<float>(animation + kAnimationSpeed) = frames / 60 / kDips;
        return;
    }
}

bool game::PosesMp9Hand(uint32_t object) { return ChangeOf(object) != nullptr; }

void game::PoseMp9Hand(uint32_t instance) {
    constexpr uint32_t kSkinMade = 8, kModels = 0x1D7578, kModelKind = 0x2C;
    // of the animation: where the hand leaves the gun, and is back on it
    constexpr float kLeaves = 0.03f, kLeft = 0.16f, kReturns = 0.84f, kHolds = 0.99f;
    const uint32_t world = R32(instance + bones::kWorld), model = R32(instance + bones::kModel);
    Change* c = nullptr;
    for (Change& of : g_changes)
        if (of.figure && of.body + 0x58 == instance) c = &of;
    M back;
    if (!world || !model || !c || !bones::Inverse(bones::Load(c->figure + kObjectMatrix), back)) return;
    const M to = bones::Load(c->figure + kObjectMatrix);
    const uint32_t count = std::min<uint32_t>(G<uint8_t>(R32(kModels + G<uint8_t>(model + kModelKind) * 4) + 2), bones::kBones);
    if (count <= kGunBone) return;
    auto now = [&](uint32_t b) { return bones::Then(bones::Load(world + b * bones::kMatrixSize), back); };
    if (!c->changes) {
        c->count = count;
        for (uint32_t b = 0; b < count; b++) c->rest[b] = now(b);
        return;
    }
    if (c->count != count) return;
    if (!c->begun) {
        c->begun = true;
        for (uint32_t b = 0; b < count; b++) c->first[b] = now(b);
    }
    M gun = bones::kSame, hand = bones::kSame, undo, from, wrist;  // what moves the gun and all on it, and the free hand
    float free = 0;
    constexpr uint32_t kFirstFinger = 4, kLastFinger = 18;
    bones::V palm;
    // The left sleeve's bone, which only the missions' arms use, is hinged nine metres off the forearm: turned and moved
    // part of the way by itself, it leaves the arm by up to 0.7 m. It stays on the forearm, as the animations have it.
    M sleeve, forearm = bones::kSame;
    if (!bones::Inverse(c->rest[kLeftForearm], sleeve)) return;
    sleeve = bones::Then(c->rest[kLeftSleeve], sleeve);
    if (c->console) {
        if (!bones::Inverse(c->first[kGunBone], from) || !bones::Inverse(c->first[kLeftWrist], wrist)) return;
        gun = bones::Then(from, now(kGunBone));
        if (!bones::Inverse(gun, undo)) return;
        hand = bones::Then(bones::Then(undo, bones::Then(wrist, c->rest[kLeftWrist])), gun);
        free = Ease((c->at - kLeaves) / (kLeft - kLeaves)) * (1 - Ease((c->at - kReturns) / (kHolds - kReturns)));
    } else {
        gun.t = {0, -kDip * std::min(Ease(c->at / 0.42f), 1 - Ease((c->at - 0.58f) / 0.42f)), 0};
    }
    for (uint32_t b = 0; b < count; b++) {
        const bool left = (b >= kLeftFirst && b <= kLeftLast) || b == kLeftSleeve;
        M m = bones::Then(c->rest[b], gun);
        if (b == kLeftSleeve) m = bones::Then(sleeve, forearm);
        else if (left && free > 0) m = bones::Between(m, bones::Then(now(b), hand), free);
        if (b == kLeftForearm) forearm = m;
        bones::Store(world + b * bones::kMatrixSize, bones::Then(m, to));
        if (b >= kFirstFinger && b <= kLastFinger) palm = palm + m.t * (1.0f / float(kLastFinger - kFirstFinger + 1));
    }
    c->palm = palm;
    W32(instance + bones::kMade, R32(instance + bones::kMade) & ~kSkinMade);
}

std::optional<bones::M> game::Mp9SilencerAt(const M& gun) {
    const uint32_t weapon = uint32_t(DrawnWeapon());
    if (weapon != kMp9 && weapon != kMp9Silenced) return std::nullopt;
    if (DrawingOwnGun()) {
        for (const Change& c : g_changes) {
            if (!c.figure || !c.changes || !PartOf(c.figure, DrawnObject())) continue;
            M m = gun;
            if (c.on == (c.at >= kSwaps)) return m;
            if (!c.console || (c.on ? c.at < kBrings : c.at > kTakes)) return std::nullopt;
            const M to = bones::Load(c.figure + kObjectMatrix);
            const bones::V held = bones::Turned(c.palm, to) + to.t - bones::Turned(kMiddle, gun);
            m.t = bones::Mix(m.t, held, Ease(std::fabs(c.at - kSwaps) / kSettles));
            return m;
        }
    }
    return weapon == kMp9Silenced ? std::optional(gun) : std::nullopt;
}

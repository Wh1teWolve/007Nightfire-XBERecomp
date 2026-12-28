#include "game/bones.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_map>

#include "common/options.h"
#include "game/bomb_draw.h"
#include "game/cold_breath.h"
#include "game/fpsfixes/step.h"
#include "game/knife.h"
#include "game/lan_match.h"
#include "game/match_poses.h"
#include "game/decryptor_model.h"
#include "game/mp9_silencer.h"
#include "game/pc_guns.h"
#include "game/phone_gadget.h"
#include "game/twin_glocks.h"
#include "game/weapon_holds.h"
#include "game/weapon_models.h"

namespace bones {

namespace {

constexpr uint32_t kParents = 0x20;  // in the model
constexpr uint32_t kSkeleton = 0x2C;
constexpr uint32_t kSkeletons = 0x1D7578;
constexpr uint32_t kSkeletonBones = 2;

// cdecl (from, to, room, object to pass, 0, contacts out, 0, what to pass, 8), as the game looks for a player's floor
constexpr uint32_t kRay = 0x2C4E0;
constexpr uint32_t kFreeContacts = 0x294D0;
constexpr uint32_t kFloorWay = 8;
constexpr uint32_t kContactNormal = 0x10;
constexpr uint32_t kContactPosition = 0x38;
constexpr uint32_t kContactMaterial = 0x44;  // byte, low six bits
constexpr uint32_t kContactObject = 0x4C;

}  // namespace

M Load(uint32_t at) {
    return {{G<V>(at), G<V>(at + 0x10), G<V>(at + 0x20)}, G<V>(at + 0x30)};
}

void Store(uint32_t at, const M& m) {
    for (uint32_t i = 0; i < 3; i++) G<V>(at + i * 0x10) = m.r[i];
    G<V>(at + 0x30) = m.t;
}

M Then(const M& a, const M& b) {
    return {{Turned(a.r[0], b), Turned(a.r[1], b), Turned(a.r[2], b)}, Turned(a.t, b) + b.t};
}

bool Inverse(const M& m, M& out) {
    V c0 = Cross(m.r[1], m.r[2]);
    V c1 = Cross(m.r[2], m.r[0]);
    V c2 = Cross(m.r[0], m.r[1]);
    float det = Dot(m.r[0], c0);
    if (std::abs(det) < 1e-12f) return false;
    float k = 1 / det;
    out.r[0] = V{c0.x, c1.x, c2.x} * k;
    out.r[1] = V{c0.y, c1.y, c2.y} * k;
    out.r[2] = V{c0.z, c1.z, c2.z} * k;
    out.t = Turned(m.t, out) * -1;
    return true;
}

M TurnAbout(V a, V b, V pivot) {
    M q = kSame;
    V axis = Cross(a, b);
    float s = Length(axis);
    float c = std::clamp(Dot(a, b), -1.0f, 1.0f);
    if (s > 1e-6f) {
        auto [x, y, z] = axis * (1 / s);
        float k = 1 - c;
        q.r[0] = {c + x * x * k, x * y * k + z * s, x * z * k - y * s};
        q.r[1] = {y * x * k - z * s, c + y * y * k, y * z * k + x * s};
        q.r[2] = {z * x * k + y * s, z * y * k - x * s, c + z * z * k};
    }
    q.t = pivot - Turned(pivot, q);
    return q;
}

static Hit Cast(X86Context& ctx, uint32_t room, uint32_t object, V a, V b, uint32_t passes) {
    static const uint32_t scratch = mem::AllocSystem(sizeof(V) * 2 + 4);
    constexpr uint32_t kTo = sizeof(V);
    constexpr uint32_t kOut = sizeof(V) * 2;
    G<V>(scratch) = a;
    G<V>(scratch + kTo) = b;
    kernel::W32(scratch + kOut, 0);
    Hit hit;
    uint32_t met = kernel::CallGuest(
        ctx, kRay, {scratch, scratch + kTo, room, object, 0, scratch + kOut, 0, passes, kFloorWay});
    uint32_t contact = R32(scratch + kOut);
    if (!contact) return hit;
    if (met & 0xFF) {
        hit.at = G<V>(contact + kContactPosition);
        hit.normal = Unit(G<V>(contact + kContactNormal));
        hit.on = R32(contact + kContactObject);
        hit.material = G<uint8_t>(contact + kContactMaterial) & 0x3F;
        hit.met = Finite(hit.at) && Finite(hit.normal) && Length(hit.normal) > 0.5f;
    }
    kernel::CallGuest(ctx, kFreeContacts, {scratch + kOut});
    return hit;
}

Hit Ray(X86Context& ctx, uint32_t object, V a, V b, uint32_t passes) {
    return Cast(ctx, R32(object + kRoom), object, a, b, passes);
}

Hit RayFrom(X86Context& ctx, uint32_t room, V a, V b, uint32_t passes) { return Cast(ctx, room, 0, a, b, passes); }

uint32_t RoomAt(X86Context& ctx, V at) {
    constexpr uint32_t kFindRoom = 0x20C30, kRooms = 0x1F6674;  // cdecl (place, the level's rooms)
    static const uint32_t place = mem::AllocSystem(sizeof(V));
    uint32_t rooms = R32(kRooms);
    if (!rooms) return 0;
    G<V>(place) = at;
    return kernel::CallGuest(ctx, kFindRoom, {place, rooms});
}

bool Human(uint32_t instance, uint32_t& parents) {
    uint32_t model = R32(instance + kModel);
    if (!model) return false;
    uint32_t skeleton = R32(kSkeletons + G<uint8_t>(model + kSkeleton) * 4u);
    parents = R32(model + kParents);
    if (!skeleton || !parents || G<uint8_t>(skeleton + kSkeletonBones) != kBones) return false;
    // each leg down from the pelvis
    for (uint32_t hip : {49u, 53u}) {
        if (Parent(parents, hip) != 0) return false;
        for (uint32_t i = 1; i < 4; i++) {
            if (Parent(parents, hip + i) != hip + i - 1) return false;
        }
    }
    return true;
}

float FrameSeconds() {
    static uint32_t counted = 0;  // the frame last counted, and the pass over the screen it was drawn in
    static uint32_t drawn = 0;
    static float seconds = 0;
    constexpr uint32_t kDrawnFrame = 0x1F65BC;
    if (uint32_t now = R32(kDrawnFrame); now != drawn) {
        uint32_t frame = R32(game::kFrameCount);
        seconds = frame != counted ? std::clamp(G<float>(game::kFrameTime), 0.0f, 0.1f) : 0.0f;
        counted = frame;
        drawn = now;
    }
    return seconds;
}

}  // namespace bones

namespace {

uint64_t NowMs() {
    using namespace std::chrono;
    return uint64_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

using kernel::G;
using kernel::R32;

struct Head {
    float over = 0;
    uint64_t at = 0;
};
std::unordered_map<uint32_t, Head> g_heads;  // by object
constexpr uint64_t kHeadKept = 500;  // ms

void SeeHead(uint32_t object, uint32_t instance) {
    constexpr uint32_t kMultiplayer = 0x260018, kHead = 5;  // the bone, where the neck ends
    constexpr float kCrown = 0.26f;
    uint32_t parents = 0;
    if (!R32(kMultiplayer) || !object || !instance) return;
    uint8_t type = G<uint8_t>(object + bones::kObjectType);
    if (type != bones::kCharacter && type != bones::kPlayer) return;
    if (!(G<uint32_t>(instance + bones::kMade) & bones::kWorldMade) || !R32(instance + bones::kWorld)) return;
    if (!bones::Human(instance, parents)) return;
    bones::M head = bones::Load(R32(instance + bones::kWorld) + kHead * bones::kMatrixSize);
    float over = head.t.y + std::max(head.r[1].y, 0.0f) * kCrown - G<float>(object + bones::kPosition + 4);
    if (!std::isfinite(over) || std::fabs(over) > 1.5f) return;
    g_heads[object] = {over, NowMs()};
}

}  // namespace

bones::M bones::Between(const M& a, const M& b, float part) {
    M from = a, turn = b, back;
    from.t = turn.t = {};
    if (!Inverse(from, back)) return b;
    turn = Then(back, turn);
    const V axis = Unit({turn.r[1].z - turn.r[2].y, turn.r[2].x - turn.r[0].z, turn.r[0].y - turn.r[1].x});
    const float angle = std::acos(std::clamp((turn.r[0].x + turn.r[1].y + turn.r[2].z - 1) / 2, -1.0f, 1.0f)) * part;
    const float c = std::cos(angle), s = std::sin(angle);
    M by = kSame;
    if (Length(axis) > 0.5f)
        for (V& row : by.r) row = row * c + Cross(axis, row) * s + axis * (Dot(axis, row) * (1 - c));
    M m = Then(from, by);
    m.t = Mix(a.t, b.t, part);
    return m;
}

std::optional<float> bones::HeadOver(uint32_t object) {
    auto head = g_heads.find(object);
    if (head == g_heads.end() || NowMs() - head->second.at > kHeadKept) return {};
    return head->second.over;
}

// a character's pose, cdecl (object, instance, the skin's matrices too): the bones' world matrices, then the skin's
// from them. The bones are changed in between.
X86_EXTERN_FUNC(__imp__sub_000DD290);
X86_FUNC(sub_000DD290) {
    constexpr uint32_t kPose = 0xDD290;
    static bool inner = false;
    using kernel::G;
    using kernel::R32;
    uint32_t object = R32(ctx.esp + 4);
    uint32_t instance = R32(ctx.esp + 8);
    const game::Options& o = game::Opt();
    if (!inner && instance) game::PoseTwinGlocks(ctx, object, instance);
    uint32_t parents = 0;
    bool cold = game::Cold();
    const bool fist = !inner && game::HoldsKnife(object);
    const bool mp5k = !inner && game::HoldsMp5k(object);
    const bool hold = !inner && game::HasHold(object);
    if (!inner && object && instance && G<uint32_t>(instance + bones::kMade) & bones::kWorldMade && game::BodyMoves(object))
        G<uint32_t>(instance + bones::kMade) &= ~bones::kWorldMade;
    bool changes = !inner && (o.feet_on_ground || game::CutsceneFloor(object) || o.snow || o.ragdolls || cold || fist || mp5k || hold || game::LanCrouch(object) ||
                              game::LanPoses(object) || game::PosedInMatch(object)) && object && instance &&
                   !(G<uint32_t>(instance + bones::kMade) & bones::kWorldMade) && bones::Human(instance, parents);
    const bool bomb = !inner && instance && game::PosesBombHands(object);
    bool arms = !inner && instance && !bomb && game::PosesHeldArms(object);
    bool knife = !inner && instance && !bomb && !arms && game::PosesKnifeArms(object);
    bool phone = !inner && instance && !bomb && !arms && !knife && game::PosesPhoneHand(object);
    bool mp9 = !inner && instance && !bomb && !arms && !knife && !phone && game::PosesMp9Hand(object);
    bool slides = !inner && instance && !bomb && !arms && !knife && !phone && !mp9 && game::PosesDecryptor(object);
    if (bomb || arms || knife || phone || mp9 || slides) {
        // Paused, the game keeps the bones it made: the arms' pose is on them still, and not put on again. The game
        // may make them earlier in the frame without drawing them (the gun's points), so bones made already that are
        // not as the arms' pose left them are the game's own, and posed.
        static std::unordered_map<uint32_t, bones::M> left;  // by instance: a bone as last posed
        const uint32_t told_by = phone ? 21 : 1;  // the phone's pose leaves the left arm as it is
        X86Context saved = ctx;
        inner = true;
        kernel::CallGuest(ctx, kPose, {object, instance, 0});
        inner = false;
        uint32_t world = R32(instance + bones::kWorld);
        if (world) {
            const uint32_t arm = world + told_by * bones::kMatrixSize;
            auto was = left.find(instance);
            const bones::M now = bones::Load(arm);
            auto same = [](bones::V a, bones::V b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
            const bool posed = was != left.end() && same(was->second.t, now.t) && same(was->second.r[0], now.r[0]) &&
                               same(was->second.r[1], now.r[1]) && same(was->second.r[2], now.r[2]);
            if (!posed && bomb) game::PoseBombHands(instance);
            if (!posed && arms) game::PoseHeldArms(instance);
            if (!posed && knife) game::PoseKnifeArms(instance);
            if (!posed && phone) game::PosePhoneHand(instance);
            if (!posed && mp9) game::PoseMp9Hand(instance);
            if (!posed && slides) game::PoseDecryptor(instance);
            left[instance] = bones::Load(arm);
        }
        ctx = saved;
    }
    if (changes) {
        X86Context saved = ctx;
        inner = true;
        kernel::CallGuest(ctx, kPose, {object, instance, 0});
        inner = false;
        bool made = G<uint32_t>(instance + bones::kMade) & bones::kWorldMade && R32(instance + bones::kWorld);
        if (made && !game::BodyFalls(ctx, object, instance, parents)) {
            game::LanPose(object, instance, parents);
            game::PoseInMatch(ctx, object, instance, parents);
            game::FeetOnGround(ctx, object, instance, parents);
            game::LeaveFootprints(ctx, object, instance);
            if (cold) game::NoteFace(object, instance);
            if (fist) game::CloseFist(object, instance);
            if (mp5k) game::GripMp5k(instance);
            if (hold) game::HoldWeapon(object, instance);
            game::LeanOverBomb(object, instance, parents);
        } else if (hold) {
            game::ForgetHold(object);
        }
        ctx = saved;
    }
    __imp__sub_000DD290(ctx, base);
    if (!inner) SeeHead(object, instance);
}

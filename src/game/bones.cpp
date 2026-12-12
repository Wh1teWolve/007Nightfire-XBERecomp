#include "game/bones.h"

#include "common/options.h"
#include "game/fpsfixes/step.h"
#include "game/lan_match.h"
#include "game/pc_guns.h"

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

Hit Ray(X86Context& ctx, uint32_t object, V a, V b, uint32_t passes) {
    static const uint32_t scratch = mem::AllocSystem(sizeof(V) * 2 + 4);
    constexpr uint32_t kTo = sizeof(V);
    constexpr uint32_t kOut = sizeof(V) * 2;
    G<V>(scratch) = a;
    G<V>(scratch + kTo) = b;
    kernel::W32(scratch + kOut, 0);
    Hit hit;
    uint32_t met = kernel::CallGuest(
        ctx, kRay, {scratch, scratch + kTo, R32(object + kRoom), object, 0, scratch + kOut, 0, passes, kFloorWay});
    uint32_t contact = R32(scratch + kOut);
    if (!contact) return hit;
    if (met & 0xFF) {
        hit.at = G<V>(contact + kContactPosition);
        hit.normal = Unit(G<V>(contact + kContactNormal));
        hit.on = R32(contact + kContactObject);
        hit.met = Finite(hit.at) && Finite(hit.normal) && Length(hit.normal) > 0.5f;
    }
    kernel::CallGuest(ctx, kFreeContacts, {scratch + kOut});
    return hit;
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
    uint32_t parents = 0;
    bool changes = !inner && (o.feet_on_ground || o.snow || o.ragdolls || game::LanCrouch(object)) && object && instance &&
                   !(G<uint32_t>(instance + bones::kMade) & bones::kWorldMade) && bones::Human(instance, parents);
    bool arms = !inner && instance && game::PosesHeldArms(object);
    if (arms) {
        X86Context saved = ctx;
        inner = true;
        kernel::CallGuest(ctx, kPose, {object, instance, 0});
        inner = false;
        game::PoseHeldArms(instance);
        ctx = saved;
    }
    if (changes) {
        X86Context saved = ctx;
        inner = true;
        kernel::CallGuest(ctx, kPose, {object, instance, 0});
        inner = false;
        bool made = G<uint32_t>(instance + bones::kMade) & bones::kWorldMade && R32(instance + bones::kWorld);
        if (made && !game::BodyFalls(ctx, object, instance, parents)) {
            game::FeetOnGround(ctx, object, instance, parents);
            game::LeaveFootprints(ctx, object, instance);
        }
        ctx = saved;
    }
    __imp__sub_000DD290(ctx, base);
}

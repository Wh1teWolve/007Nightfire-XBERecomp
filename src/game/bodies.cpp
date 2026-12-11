// Bodies stay. A character's death (AI event 0x44) plays its fall; a few seconds on, event 0x47 drops its weapon and
// asks for the object's removal (+0xDA bit 0), and the frame's object loop (0x2DD00) frees each object so marked
// with 0x2D080. That call, from the loop, is passed over for a dead character, so the body stays where it fell; past
// kMaxBodies the oldest goes as before, so the object pool and the NPC spawners keep room.
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <deque>
#include <vector>

#include "game/bodies.h"

#include "core/log.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kFromObjectLoop = 0x2DDCC;  // the return address of 0x2D080's call in the frame's object loop
constexpr uint32_t kUnlinkFromLoop = 0x2DDC6;  // and of 0x6FBA0's, just before: it takes the object out of its rooms
constexpr uint32_t kObjectType = 0xDB;
constexpr uint8_t kCharacter = 2;
constexpr uint32_t kObjectData = 0xBC;
constexpr uint32_t kObjectState = 0xDA;
constexpr uint8_t kRemove = 1;
constexpr uint32_t kObjectFlags = 0xCC;
constexpr uint32_t kHiddenFlag = 0x10;
constexpr uint32_t kDataObject = 0x0C;  // the character's data back to its object
constexpr uint32_t kHealth = 0x90;  // float, in the character's data
constexpr size_t kMaxBodies = 16;

std::deque<uint32_t> g_bodies;  // oldest first
std::deque<uint32_t> g_released;  // past the limit, to be freed

bool Dead(uint32_t object) {
    uint32_t data = R32(object + kObjectData);
    return G<uint8_t>(object + kObjectType) == kCharacter && data && G<float>(data + kHealth) <= 0.0f;
}

// the removal's hidden mark (+0xCC 0x10) undone too
void Unhide(uint32_t object) {
    G<uint8_t>(object + kObjectState) &= uint8_t(~kRemove);
    G<uint32_t>(object + kObjectFlags) &= ~kHiddenFlag;
}

// true keeps it: the removal undone, the body noted
bool Keep(uint32_t object) {
    for (uint32_t body : g_bodies) {
        if (body == object) {
            Unhide(object);
            return true;
        }
    }
    if (g_bodies.size() >= kMaxBodies) {
        uint32_t oldest = g_bodies.front();
        g_bodies.pop_front();
        if (oldest != object && Dead(oldest)) {
            G<uint8_t>(oldest + kObjectState) |= kRemove;  // freed next frame
            g_released.push_back(oldest);
        }
    }
    g_bodies.push_back(object);
    Unhide(object);
    static int logged = 0;
    if (logged++ < 8) LOGR("bodies: kept %08X, %zu kept", object, g_bodies.size());
    return true;
}

bool Released(uint32_t object) {
    for (auto it = g_released.begin(); it != g_released.end(); ++it) {
        if (*it == object) {
            g_released.erase(it);
            return true;
        }
    }
    return false;
}

void Forget(uint32_t object) {
    for (auto it = g_bodies.begin(); it != g_bodies.end(); ++it) {
        if (*it == object) {
            g_bodies.erase(it);
            return;
        }
    }
}


}  // namespace

// takes an object out of the rooms it is drawn in, cdecl (object); the loop does it before freeing one, which a body
// kept would otherwise go without: drawn until it leaves the view, then never again
X86_EXTERN_FUNC(__imp__sub_0006FBA0);
X86_FUNC(sub_0006FBA0) {
    uint32_t object = R32(ctx.esp + 4);
    if (object && R32(ctx.esp) == kUnlinkFromLoop && !Released(object) && Dead(object) && Keep(object)) {
        kernel::Return(ctx, 0, 0);
        return;
    }
    __imp__sub_0006FBA0(ctx, base);
}

namespace {

// Shots through bodies: the shot's path, from where it was fired to what it hit, against each body as a capsule
// along the ground in the way it faces, which is how a body lies. Positions are +0x24 (x, y up, z), the facing the
// angle at +0x40 (sin to x, cos to z, as the character update moves along it).

constexpr uint32_t kObjects = 0x1DF34C;
constexpr uint32_t kNext = 0x14;
constexpr uint32_t kPosition = 0x24;
constexpr uint32_t kFacing = 0x40;
constexpr uint32_t kShooter = 0x24;  // in the shot's data
constexpr uint32_t kContactPosition = 0x38;
constexpr float kEyeHeight = 1.55f;
constexpr float kBodyHalfLength = 0.85f;
constexpr float kBodyHeight = 0.22f;
constexpr float kBodyRadius = 0.38f;

struct V {
    float x, y, z;
};
V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V operator*(V a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// the closest points of segments p0-p1 and q0-q1: s and t along them
float SegmentDistance(V p0, V p1, V q0, V q1, float& s, float& t) {
    V d1 = p1 - p0, d2 = q1 - q0, r = p0 - q0;
    float a = Dot(d1, d1), e = Dot(d2, d2), f = Dot(d2, r);
    float c = Dot(d1, r), b = Dot(d1, d2), den = a * e - b * b;
    s = den > 1e-6f ? std::fmin(std::fmax((b * f - c * e) / den, 0.0f), 1.0f) : 0.0f;
    t = e > 1e-6f ? (b * s + f) / e : 0.0f;
    if (t < 0.0f) {
        t = 0.0f;
        s = a > 1e-6f ? std::fmin(std::fmax(-c / a, 0.0f), 1.0f) : 0.0f;
    } else if (t > 1.0f) {
        t = 1.0f;
        s = a > 1e-6f ? std::fmin(std::fmax((b - c) / a, 0.0f), 1.0f) : 0.0f;
    }
    V gap = (p0 + d1 * s) - (q0 + d2 * t);
    return std::sqrt(Dot(gap, gap));
}

}  // namespace

bool game::ShotThroughBody(uint32_t shot, uint32_t contact, float at[3], float dir[3]) {
    uint32_t data = shot ? R32(shot + kObjectData) : 0;
    uint32_t shooter = data ? R32(data + kShooter) : 0;
    if (!shooter) return false;
    V from = G<V>(shooter + kPosition) + V{0.0f, kEyeHeight, 0.0f};
    V to = G<V>(contact + kContactPosition);
    float length = std::sqrt(Dot(to - from, to - from));
    if (length < 0.01f) return false;
    uint32_t best = 0;
    float best_s = 2.0f;
    float best_d = 0.0f;
    V best_axis0{}, best_axis1{};
    float nearest = 1e9f;
    int bodies = 0;
    for (uint32_t object = R32(kObjects); object; object = R32(object + kNext)) {
        if (object == shooter || !Dead(object)) continue;
        V root = G<V>(object + kPosition);
        float facing = G<float>(object + kFacing);
        V along{std::sin(facing) * kBodyHalfLength, 0.0f, std::cos(facing) * kBodyHalfLength};
        V lift{0.0f, kBodyHeight, 0.0f};
        float s, t;
        float d = SegmentDistance(from, to, root + lift - along, root + lift + along, s, t);
        bodies++;
        nearest = std::fmin(nearest, d);
        if (d < kBodyRadius && s < best_s) {
            best_axis0 = root + lift - along;
            best_axis1 = root + lift + along;
            best = object;
            best_s = s;
            best_d = d;
        }
    }
    static int logged = 0;
    if (bodies && logged++ < 60) {
        V p = G<V>(shooter + kPosition);
        LOGR("bodies: shot from %.2f %.2f %.2f to %.2f %.2f %.2f, %d bodies, nearest %.2f away, %s", p.x, p.y, p.z,
             to.x, to.y, to.z, bodies, nearest,
             best ? "through a body" : "no body");
    }
    if (!best) return false;
    V d = (to - from) * (1.0f / length);
    // where the shot enters the body: back from its nearest pass by what the body's round leaves
    V hit = from + (to - from) * best_s - d * std::sqrt(kBodyRadius * kBodyRadius - best_d * best_d);
    at[0] = hit.x, at[1] = hit.y, at[2] = hit.z;
    // the body's own surface there, out from its middle line: the blood leaves along it, not along the floor's.
    // dir is handed back pointing into the body, as a shot's would.
    V axis = best_axis1 - best_axis0;
    float along_t = std::fmin(std::fmax(Dot(hit - best_axis0, axis) / Dot(axis, axis), 0.0f), 1.0f);
    V out = hit - (best_axis0 + axis * along_t);
    float out_length = std::sqrt(Dot(out, out));
    V n = out_length > 1e-4f ? out * (1.0f / out_length) : d * -1.0f;
    dir[0] = -n.x, dir[1] = -n.y, dir[2] = -n.z;
    return true;
}

// shows or hides a character, cdecl (show, its data): the removal (0x31970 and others) hides a body before it asks
// for the free, and the game hides bodies out of view; a body stays shown
X86_EXTERN_FUNC(__imp__sub_000376B0);
X86_FUNC(sub_000376B0) {
    uint8_t show = G<uint8_t>(ctx.esp + 4);
    uint32_t data = R32(ctx.esp + 8);
    uint32_t object = data ? R32(data + kDataObject) : 0;
    if (!show && object && Dead(object)) {
        static int logged = 0;
        if (logged++ < 8) LOGR("bodies: kept %08X from hiding (from %08X)", object, R32(ctx.esp));
        kernel::Return(ctx, ctx.eax, 0);
        return;
    }
    __imp__sub_000376B0(ctx, base);
}

// frees an object, cdecl (object); the level's end and other callers free bodies as before
X86_EXTERN_FUNC(__imp__sub_0002D080);
X86_FUNC(sub_0002D080) {
    uint32_t object = R32(ctx.esp + 4);
    bool loop = R32(ctx.esp) == kFromObjectLoop;
    if (object && loop && !Released(object) && Dead(object) && Keep(object)) {
        kernel::Return(ctx, 0, 0);
        return;
    }
    if (object) Forget(object);
    __imp__sub_0002D080(ctx, base);
}

// makes an object, cdecl (type's extra bytes, ...): 0 when the game's memory for objects is used up, as kept bodies
// and blood may do; counted so the log shows whether shots lose their impacts to it
X86_EXTERN_FUNC(__imp__sub_0002DC10);
X86_FUNC(sub_0002DC10) {
    uint32_t from = R32(ctx.esp);
    __imp__sub_0002DC10(ctx, base);
    if (ctx.eax) return;
    static int failed = 0;
    failed++;
    if (failed <= 10 || failed % 200 == 0) {
        LOGR("bodies: no room for a new object (from %08X), %d so far, %zu bodies kept", from, failed, g_bodies.size());
    }
}

// the frame's objects (0x2DD00): after it, each kept body is made to show again. Something still turns bodies
// invisible while they stay solid (shots still find them); the two marks a hide leaves are undone here each frame,
// and any other change to a body's draw state is logged so it can be found.
namespace {

constexpr uint32_t kModel = 0x42C;         // in the character's data: its drawn model
constexpr uint32_t kModelShown = 0x94;     // float, 1 shown, 0 hidden (0x376B0)

struct Seen {
    uint32_t object, flags, rooms, model;
    float shown;
};
std::vector<Seen> g_seen;

}  // namespace

X86_EXTERN_FUNC(__imp__sub_0002DD00);
X86_FUNC(sub_0002DD00) {
    __imp__sub_0002DD00(ctx, base);
    static int logged = 0;
    for (uint32_t object : g_bodies) {
        if (!Dead(object)) continue;
        uint32_t data = R32(object + kObjectData);
        uint32_t model = R32(data + kModel);
        Seen now{object, R32(object + kObjectFlags), G<uint8_t>(object + 0xD6), model,
                 model ? G<float>(model + kModelShown) : -1.0f};
        auto it = std::find_if(g_seen.begin(), g_seen.end(), [&](const Seen& s) { return s.object == object; });
        if (it == g_seen.end()) {
            g_seen.push_back(now);
        } else if (it->flags != now.flags || it->rooms != now.rooms || it->model != now.model || it->shown != now.shown) {
            if (logged++ < 60) {
                LOGR("bodies: %08X now cc %X d6 %X model %08X shown %.2f (was cc %X d6 %X model %08X shown %.2f)",
                     object, now.flags, now.rooms, now.model, now.shown, it->flags, it->rooms, it->model, it->shown);
            }
            *it = now;
        }
        G<uint32_t>(object + kObjectFlags) &= ~kHiddenFlag;
        if (model && G<float>(model + kModelShown) == 0.0f) G<float>(model + kModelShown) = 1.0f;
    }
}

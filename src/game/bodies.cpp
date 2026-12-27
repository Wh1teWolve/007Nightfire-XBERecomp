// Bodies stay. A character's death (AI event 0x44) plays its fall; a few seconds on, event 0x47 drops its weapon and
// asks for the object's removal (+0xDA bit 0), and the frame's object loop (0x2DD00) frees each object so marked
// with 0x2D080. That call, from the loop, is passed over for a dead character, so the body stays where it fell; past
// kMaxBodies the oldest goes as before, so the object pool and the NPC spawners keep room. In multiplayer a body goes when
// the same one dies again (mp_bodies.cpp).
#include <cstdint>
#include <algorithm>
#include <deque>
#include <vector>

#include "common/save_keep.h"
#include "game/lan_match.h"
#include "game/blood.h"
#include "game/bones.h"
#include "game/cold_breath.h"
#include "game/impacts.h"
#include "game/knife_slash.h"
#include "game/level_start.h"
#include "game/mp_bodies.h"
#include "game/stains.h"
#include "game/xray.h"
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

bool Released(uint32_t object) { return std::find(g_released.begin(), g_released.end(), object) != g_released.end(); }

void Forget(uint32_t object) {
    for (auto it = g_bodies.begin(); it != g_bodies.end(); ++it) {
        if (*it == object) {
            g_bodies.erase(it);
            return;
        }
    }
}

}  // namespace

void game::ReleaseBody(uint32_t object) {
    if (!Dead(object)) return;
    Forget(object);
    G<uint8_t>(object + kObjectState) |= kRemove;
    g_released.push_back(object);
}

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
    if (object) {
        Forget(object);
        std::erase(g_released, object);
        game::ForgetMatchBody(object);
        game::ForgetStains(object);
        game::ForgetRagdoll(object);
        game::ForgetFace(object);
        game::ForgetDrawnAsPc(object);
    }
    __imp__sub_0002D080(ctx, base);
}

// The two red lamps of a guard's night vision goggles (the snow guards', the ninjas'), made anew each frame, cdecl (the
// character). They go out as he falls: the game leaves them on, and on a body that stays they hung there for good. Not
// in a cutscene, whose actors need no health. A PC figure has no goggles, and never has them.
X86_EXTERN_FUNC(__imp__sub_0003B6C0);
X86_FUNC(sub_0003B6C0) {
    constexpr uint32_t kFromCutscene = 0xC3BE4;
    const uint32_t object = R32(ctx.esp + 4);
    const bool dead = object && R32(ctx.esp) != kFromCutscene && Dead(object);
    if (dead || game::DrawnAsPc(object)) return kernel::Return(ctx, ctx.eax, 0);
    __imp__sub_0003B6C0(ctx, base);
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

// a body's fade, cdecl (actor: its object, its data), true once it is gone. Ten seconds or so after a death (AI state
// 0x48, or 0x49 sooner when more than six are dead) the body on screen fades by its alpha (the object's +0xE2) and is
// then removed. A body kept would stay at alpha 0, solid but not seen; it doesn't fade.
X86_EXTERN_FUNC(__imp__sub_00038D30);
X86_FUNC(sub_00038D30) {
    uint32_t actor = R32(ctx.esp + 4);
    uint32_t object = actor ? R32(actor) : 0;
    if (object && Dead(object)) {
        kernel::Return(ctx, 0, 0);
        return;
    }
    __imp__sub_00038D30(ctx, base);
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
uint32_t g_level = 0;  // the level start these belong to
save::Keep g_keep{g_bodies, g_released, g_seen, g_level};

}  // namespace

X86_EXTERN_FUNC(__imp__sub_0002DD00);
X86_FUNC(sub_0002DD00) {
    if (game::LevelStarts() != g_level) {  // a restart too: none of these are there any more
        g_bodies.clear();
        g_released.clear();
        g_seen.clear();
    }
    g_level = game::LevelStarts();
    {
        game::LanMenuHold hold;
        __imp__sub_0002DD00(ctx, base);
    }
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
    game::UpdateMatchBodies(ctx);
    game::UpdateKnifeCuts(ctx);
    game::UpdateBlood(ctx);
    game::BreatheInTheCold(ctx);
    game::PrepareHitSound();
}

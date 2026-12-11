// Bodies stay. A character's death (AI event 0x44) plays its fall; a few seconds on, event 0x47 drops its weapon and
// asks for the object's removal (+0xDA bit 0), and the frame's object loop (0x2DD00) frees each object so marked
// with 0x2D080. That call, from the loop, is passed over for a dead character, so the body stays where it fell; past
// kMaxBodies the oldest goes as before, so the object pool and the NPC spawners keep room.
#include <cstdint>
#include <deque>

#include "core/log.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kFromObjectLoop = 0x2DDCC;  // the return address of 0x2D080's call in the frame's object loop
constexpr uint32_t kObjectType = 0xDB;
constexpr uint8_t kCharacter = 2;
constexpr uint32_t kObjectData = 0xBC;
constexpr uint32_t kObjectState = 0xDA;
constexpr uint8_t kRemove = 1;
constexpr uint32_t kHealth = 0x90;  // float, in the character's data
constexpr size_t kMaxBodies = 24;

std::deque<uint32_t> g_bodies;  // oldest first
std::deque<uint32_t> g_released;  // past the limit, to be freed

bool Dead(uint32_t object) {
    uint32_t data = R32(object + kObjectData);
    return G<uint8_t>(object + kObjectType) == kCharacter && data && G<float>(data + kHealth) <= 0.0f;
}

// true keeps it: the removal undone, the body noted
bool Keep(uint32_t object) {
    for (uint32_t body : g_bodies) {
        if (body == object) {
            G<uint8_t>(object + kObjectState) &= uint8_t(~kRemove);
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
    G<uint8_t>(object + kObjectState) &= uint8_t(~kRemove);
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

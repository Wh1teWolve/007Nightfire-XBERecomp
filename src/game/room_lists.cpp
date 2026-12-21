// Rooms' object lists, guarded. Each room keeps the objects in it in a list: the room's +0x08 the first, each object's
// +0x08 the next, +0x0C the one before (the room for the first) and +0x20 its room; 0x2D200 links one in, 0x2D050
// takes it out. A tester's Chain Reaction (1.6.2) crashed in the ray walk 0x2BA00 (the HUD's sun flare test) on a
// list whose entry was a freed object, its memory used again: garbage for its next. Its cause wasn't found, so the
// lists are checked where the game walks them and cut before the first entry that is not a placed object:
//  - the ray and sweep walk 0x2BA00 (shots, sight, collision, flares) walks the rooms 0x2B910 lists, checked as it
//    returns them;
//  - the draw gathering 0xDA490 (eax the room), checked in mp_bodies.cpp before it adds the match bodies;
//  - a new object's check of those already in its room (0x6DA10), after 0x21110 places it.
// An entry passes when it lies where objects live, is aligned, names this room as its own, links back to the one
// before it, and its own next is 0 or lies where objects live; anything else is cut with its predecessor's next, which
// passed, so nothing freed is written. The objects past a cut leave the list until they move.
#include "game/room_lists.h"

#include <unordered_set>

#include "core/log.h"
#include "game/level_start.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::R32;
using kernel::W32;

constexpr uint32_t kNextInRoom = 0x08;  // in the object, and in the room its first
constexpr uint32_t kPreviousInRoom = 0x0C;
constexpr uint32_t kRoom = 0x20;
constexpr uint32_t kObjectSize = 0x100;  // past the fields any walker reads (flags +0xCC, type +0xDB)
constexpr int kMostInRoom = 4096;        // past this the list is left as it is

// where the game's objects can be: its memory (the contiguous range past the kernel's first megabyte), or memory
// it was given
bool Placed(uint32_t at) {
    if (at & 3) return false;
    constexpr uint32_t low = mem::kContiguousBase + mem::kKernelDataSize, high = mem::kContiguousBase + mem::kPhysicalSize;
    if (at >= low && at <= high - kObjectSize) return true;
    return at >= mem::kUserLow && at < 0xFFFFFF00u && mem::IsCommitted(at) && mem::IsCommitted(at + kObjectSize - 4);
}

std::unordered_set<uint32_t> g_told;  // rooms logged this level
uint32_t g_level = 0;
int g_lines = 0;

void Tell(uint32_t room, uint32_t prev, uint32_t entry, const char* why) {
    if (g_level != game::LevelStarts()) g_told.clear(), g_level = game::LevelStarts();
    if (!g_told.insert(room).second || g_lines >= 32) return;
    g_lines++;
    bool readable = Placed(entry);
    LOGR("rooms: a bad entry in room %08X's list, cut (%s): entry %08X after %08X, its room %08X back %08X next %08X",
         room, why, entry, prev, readable ? R32(entry + kRoom) : 0, readable ? R32(entry + kPreviousInRoom) : 0,
         readable ? R32(entry + kNextInRoom) : 0);
}

}  // namespace

void game::CheckRoomList(uint32_t room) {
    if (!Placed(room)) return;
    uint32_t prev = room, entry = R32(room + kNextInRoom);
    for (int n = 0; entry && n < kMostInRoom; n++) {
        const char* why = nullptr;
        uint32_t next = 0;
        if (!Placed(entry)) why = "not an object";
        else if (R32(entry + kRoom) != room) why = "in another room";
        else if (R32(entry + kPreviousInRoom) != prev) why = "back link wrong";
        else if ((next = R32(entry + kNextInRoom)) && !Placed(next)) why = "its next is not an object";
        if (why) {
            Tell(room, prev, entry, why);
            W32(prev + kNextInRoom, 0);
            return;
        }
        prev = entry;
        entry = next;
    }
}

// the rooms a ray or sweep passes, cdecl (ray, out count as 16 bits): the list at 0x1DEC38 it returns, each checked
X86_EXTERN_FUNC(__imp__sub_0002B910);
X86_FUNC(sub_0002B910) {
    uint32_t count_at = R32(ctx.esp + 8);
    __imp__sub_0002B910(ctx, base);
    uint32_t rooms = ctx.eax, count = kernel::G<uint16_t>(count_at);
    for (uint32_t i = 0; i < count && i < 0x80; i++) game::CheckRoomList(R32(rooms + i * 4));
}

// places an object in the room at its position, cdecl (object, ...): 0x6DA10 walks the room's list right after
X86_EXTERN_FUNC(__imp__sub_00021110);
X86_FUNC(sub_00021110) {
    uint32_t object = R32(ctx.esp + 4);
    __imp__sub_00021110(ctx, base);
    if (object && Placed(object)) game::CheckRoomList(R32(object + kRoom));
}

#include <algorithm>
#include <array>
#include <chrono>

#include "common/options.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "game/fpsfixes/step.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The game's own heap (0x70AE0 allocates, 0x705F0 frees): a summary every half minute, and what filled it when it
// runs out. Out of memory zeroes its search start and the next allocation reads address 0.
// Sprite batches (0xDCAC0) take a heap list every frame, which splits the heap at high fps; their lists come from
// space taken off the heap's end instead (the heap's free skips it), handed out in turn as the slots are.
// The space is contiguous like the heap: the vertex buffer a list backs holds its physical address.

namespace {

// heap globals
constexpr uint32_t kHeapBase = 0x223A80;
constexpr uint32_t kHeapSize = 0x223A88;
constexpr uint32_t kTagNames = 0x17C298;  // a name per tag
constexpr uint32_t kTags = 0x50;
constexpr uint32_t kXboxTag = 18;
// block header, 12 bytes: +0 the block before, +4 size with header, +9 tag, +0xB free
constexpr uint32_t kBlockHeader = 0xC;
constexpr uint32_t kBlockSize = 0x4;
constexpr uint32_t kBlockTag = 0x9;
constexpr uint32_t kBlockFree = 0xB;
// allocator (size, flags, alignment), cdecl; the tag is the flags' second byte
constexpr uint32_t kArgSize = 4;
constexpr uint32_t kArgFlags = 8;
// 0x709C0's stack at entry: return, the allocator's four saved registers, its return, then its arguments
constexpr uint32_t kOutOfMemoryArgs = 0x14;
constexpr std::chrono::seconds kSummaryPeriod{30};
// sprite batch ring: the slot used next, then 12 byte entries whose first field is the drawn batch, 0 when idle
constexpr uint32_t kBatchAllocReturn = 0xDCAF6;
constexpr uint32_t kBatchSlot = 0x2ADF80;
constexpr uint32_t kBatchEntries = 0x2ADF88;
constexpr uint32_t kBatchEntry = 12;
constexpr uint32_t kBatchSlots = 64;
// the lists' space off the heap's end
constexpr uint32_t kListSpace = 4u << 20;

struct HeapUse {
    std::array<uint32_t, kTags> tag_bytes{};
    uint32_t free_total = 0;
    uint32_t free_largest = 0;
    uint32_t free_blocks = 0;
    uint32_t used_blocks = 0;
};

HeapUse ReadHeapUse() {
    HeapUse use;
    uint32_t end = kernel::R32(kHeapBase) + kernel::R32(kHeapSize) - kBlockHeader;
    for (uint32_t b = kernel::R32(kHeapBase); b < end; b += kernel::R32(b + kBlockSize)) {
        uint32_t size = kernel::R32(b + kBlockSize);
        if (size == 0) break;
        if (kernel::G<uint8_t>(b + kBlockFree) == 0) {
            use.tag_bytes[kernel::G<uint8_t>(b + kBlockTag) % kTags] += size;
            use.used_blocks++;
            continue;
        }
        use.free_total += size;
        use.free_largest = std::max(use.free_largest, size);
        use.free_blocks++;
    }
    return use;
}

// Something writes to memory it gave back: a tester's game stopped in Chain Reaction as a free block's size had become
// 11.28, a height. The allocator walks the blocks by their sizes, so it went off the heap. Each block also has the one
// before it (+0), so a header written over can be made again from its neighbours; what was there goes to the log with
// who last gave that memory back, which says what the writer takes it for.
struct Freed {
    uint32_t at = 0;
    uint32_t size = 0;
    uint32_t caller = 0;
    uint8_t tag = 0;
};
std::array<Freed, 2048> g_freed;
size_t g_freed_next = 0;

bool Fits(uint32_t block, uint32_t end) {
    uint32_t size = kernel::R32(block + kBlockSize);
    return size >= kBlockHeader && size % 4 == 0 && size <= end + kBlockHeader - block;
}

// the first header after this one that says it follows it, or the heap's end
uint32_t NextOf(uint32_t block, uint32_t end) {
    for (uint32_t at = block + kBlockHeader; at < end; at += 4)
        if (kernel::R32(at) == block && Fits(at, end)) {
            uint32_t next = at + kernel::R32(at + kBlockSize);
            if (next >= end || kernel::R32(next) == at) return at;
        }
    return 0;
}

void LogWrittenOver(uint32_t block, uint32_t before) {
    LOGE("heap: block %08X written over: %08X %08X %08X %08X, after one of %u bytes tag %u", block, kernel::R32(block),
         kernel::R32(block + 4), kernel::R32(block + 8), kernel::R32(block + 12), kernel::R32(before + kBlockSize),
         kernel::G<uint8_t>(before + kBlockTag));
    int told = 0;
    for (size_t i = 0; i < g_freed.size() && told < 6; i++) {
        const Freed& f = g_freed[(g_freed_next + g_freed.size() - 1 - i) % g_freed.size()];
        if (!f.at || block + kBlockHeader <= f.at || block >= f.at + f.size) continue;
        LOGE("heap:   +%X of a block of %u bytes tag %u given back at %08X, %zu before", block - f.at, f.size, f.tag,
             f.caller, i);
        told++;
    }
}

// false when it is past mending
bool MendHeap() {
    uint32_t base = kernel::R32(kHeapBase), end = base + kernel::R32(kHeapSize) - kBlockHeader;
    if (!base) return true;
    for (uint32_t before = base, b = base; b < end;) {
        bool follows = b == base || kernel::R32(b) == before;
        bool state = kernel::G<uint8_t>(b + kBlockFree) <= 1;
        uint32_t next = Fits(b, end) ? b + kernel::R32(b + kBlockSize) : 0;
        // the next header may be the one written over: then the one after it still knows it
        bool sized = next && (next >= end || kernel::R32(next) == b || NextOf(next, end));
        if (!follows || !state || !sized) {
            LogWrittenOver(b, before);
            if (!sized) {
                next = NextOf(b, end);
                if (!next) return false;
                kernel::W32(b + kBlockSize, next - b);
            }
            if (b != base) kernel::W32(b, before);
            // free or not is lost with the rest: never given out again rather than twice
            if (!state) kernel::G<uint8_t>(b + kBlockFree) = 0;
        }
        before = b;
        b = next;
    }
    return true;
}

// some a frame: a level's load takes thousands
void CheckHeap() {
    constexpr uint32_t kMostAFrame = 8;
    static uint32_t frame = 0, checks = 0;
    static bool lost = false;
    if (lost) return;
    if (uint32_t now = kernel::R32(game::kFrameCount); now != frame) frame = now, checks = 0;
    if (checks++ < kMostAFrame) lost = !MendHeap();
}

struct BatchList {
    uint32_t va = 0;
    uint32_t size = 0;
};
std::array<BatchList, kBatchSlots> g_batch_lists;  // the list each slot was last given
uint32_t g_list_space = 0;
uint32_t g_list_next = 0;  // offset in the space
save::Keep g_keep{g_batch_lists, g_list_space, g_list_next};

// a slot draws its batch, so reads its list, until its frames run out (0xDCC60)
bool SlotDrawn(uint32_t slot) { return kernel::R32(kBatchEntries + slot * kBatchEntry) != 0; }

bool ListDrawn(uint32_t at, uint32_t size) {
    for (uint32_t slot = 0; slot < kBatchSlots; slot++) {
        const BatchList& list = g_batch_lists[slot];
        if (list.va < at + size && at < list.va + list.size && SlotDrawn(slot)) return true;
    }
    return false;
}

// the slot is idle here. Slots free in the order they were used, so a drawn list at the next place means the space
// is full: 0, and the batch is skipped.
uint32_t AllocBatchList(uint32_t size) {
    if (!g_list_space || size > kListSpace) return 0;
    uint32_t pos = g_list_next + size > kListSpace ? 0 : g_list_next;
    if (ListDrawn(g_list_space + pos, size)) {
        static bool logged = false;
        if (!logged) LOGE("heap: no room for a sprite batch list of %u bytes", size);
        logged = true;
        return 0;
    }
    g_batch_lists[kernel::R32(kBatchSlot) % kBatchSlots] = {g_list_space + pos, size};
    g_list_next = pos + size;
    return g_list_space + pos;
}

void LogSummary(uint32_t allocations, double seconds) {
    HeapUse use = ReadHeapUse();
    LOGR("heap: %.0f allocations/s at %.0f fps, %u used blocks, xbox %u, free %u in %u blocks, largest %u",
         allocations / seconds, double(game::g_fps.load()), use.used_blocks, use.tag_bytes[kXboxTag], use.free_total,
         use.free_blocks, use.free_largest);
}

}  // namespace

X86_EXTERN_FUNC(__imp__sub_00070AE0);
X86_FUNC(sub_00070AE0) {
    using clock = std::chrono::steady_clock;
    static clock::time_point last = clock::now();
    static uint32_t allocations = 0;
    allocations++;
    clock::time_point now = clock::now();
    if (now - last >= kSummaryPeriod) {
        LogSummary(allocations, std::chrono::duration<double>(now - last).count());
        allocations = 0;
        last = now;
    }
    if (kernel::R32(ctx.esp) == kBatchAllocReturn) {
        kernel::Return(ctx, AllocBatchList(kernel::R32(ctx.esp + kArgSize)), 0);
        return;
    }
    CheckHeap();
    __imp__sub_00070AE0(ctx, base);
}

// gives a block back, cdecl (where its address is, which becomes 0)
X86_EXTERN_FUNC(__imp__sub_000705F0);
X86_FUNC(sub_000705F0) {
    uint32_t from = kernel::R32(ctx.esp + 4), at = from ? kernel::R32(from) : 0;
    uint32_t first = kernel::R32(kHeapBase) + kBlockHeader;
    if (at >= first && at - first < kernel::R32(kHeapSize)) {
        CheckHeap();
        uint32_t block = at - kBlockHeader;
        g_freed[g_freed_next++ % g_freed.size()] = {block, kernel::R32(block + kBlockSize), kernel::R32(ctx.esp),
                                                    kernel::G<uint8_t>(block + kBlockTag)};
    }
    __imp__sub_000705F0(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_000709C0);
X86_FUNC(sub_000709C0) {
    uint32_t args = ctx.esp + kOutOfMemoryArgs;
    uint32_t caller = kernel::R32(args);
    uint32_t request = kernel::R32(args + kArgSize);
    uint32_t tag = (kernel::R32(args + kArgFlags) >> 8) & 0xFF;
    __imp__sub_000709C0(ctx, base);
    HeapUse use = ReadHeapUse();
    LOGR("heap: out of memory, %u bytes tag %u from %08X; free %u in %u blocks, largest %u", request, tag, caller,
         use.free_total, use.free_blocks, use.free_largest);
    for (uint32_t t = 0; t < kTags; t++) {
        if (use.tag_bytes[t] == 0) continue;
        uint32_t name = kernel::R32(kTagNames + t * 4);
        LOGR("heap:   tag %u %s %u", t, name ? kernel::ReadCString(name, 64).c_str() : "", use.tag_bytes[t]);
    }
}

// The heap's memory (0xDC870 at boot): the game asks for 49 MB of contiguous memory. A level's package is one heap
// block, and the big imported maps' (src/game/pc_maps.cpp, up to about 24 MB) found no room, so the heap is 32 MB
// bigger, out of the 128 MB the guest has (src/kernel/ram.h). (base out, size out), cdecl.
constexpr uint32_t kGameHeap = 0x3100000;
constexpr uint32_t kMoreHeap = 32u << 20;

X86_FUNC(sub_000DC870) {
    uint32_t base_out = kernel::R32(ctx.esp + 4), size_out = kernel::R32(ctx.esp + 8);
    uint32_t size = kGameHeap + kMoreHeap;
    uint32_t at = mem::AllocContiguous(size, 0, 0xFFFFFFFF, mem::kPage);
    if (!at) {  // as the game would have it
        size = kGameHeap;
        at = mem::AllocContiguous(size, 0, 0xFFFFFFFF, mem::kPage);
    }
    LOGI("heap: %u MB at %08X", size >> 20, at);
    kernel::W32(size_out, size);
    kernel::W32(base_out, at);
    kernel::Return(ctx, at, 0);
}

// at 0x70A72, once the heap's memory is made (0xDC870) and before the heap is laid out in it
void ReserveBatchLists(X86Context&, uint8_t*) {
    uint32_t size = kernel::R32(kHeapSize) - kListSpace;
    kernel::W32(kHeapSize, size);
    g_list_space = kernel::R32(kHeapBase) + size;
}

// The SDK's guest memory with a place for the host's own allocations and snapshots (kernel/snapshot.h)
#include "kernel/memory.h"
#include "kernel/ram.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>
#include <vector>

#include "core/log.h"
#include "kernel/snapshot.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace mem {

static uint8_t* g_base = nullptr;
static std::recursive_mutex g_lock;

uint8_t* Base() { return g_base; }

// physical memory shows at 0x80000000 and again at 0xF0000000 (write combined view)
static bool InPhysical(uint32_t va) {
    return (va >= kContiguousBase && va < kContiguousBase + kRam) ||
           (va >= kWriteCombineBase && va < kWriteCombineBase + kRam);
}

bool Init() {
    const uint64_t size = 1ull << 32;
    HANDLE ram = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, kRam, nullptr);
    // a fixed base keeps crash dumps comparable between runs
    for (uint64_t hint : {0x100000000ull, 0x200000000ull, 0x300000000ull, 0ull}) {
        uint8_t* b = static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(hint), size, MEM_RESERVE, PAGE_NOACCESS));
        if (!b) continue;
        VirtualFree(b, 0, MEM_RELEASE);
        // reserve around the two physical windows, then map the same memory into both
        const uint64_t cuts[][2] = {{0, kContiguousBase},
                                    {kContiguousBase + kRam, kWriteCombineBase},
                                    {kWriteCombineBase + kRam, size}};
        bool ok = ram != nullptr;
        for (auto& c : cuts)
            ok = ok && VirtualAlloc(b + c[0], size_t(c[1] - c[0]), MEM_RESERVE, PAGE_NOACCESS) == b + c[0];
        ok = ok && MapViewOfFileEx(ram, FILE_MAP_ALL_ACCESS, 0, 0, kRam, b + kContiguousBase) == b + kContiguousBase;
        ok = ok && MapViewOfFileEx(ram, FILE_MAP_ALL_ACCESS, 0, 0, kRam, b + kWriteCombineBase) == b + kWriteCombineBase;
        if (ok) {
            g_base = b;
            break;
        }
        for (auto& c : cuts) VirtualFree(b + c[0], 0, MEM_RELEASE);
        UnmapViewOfFile(b + kContiguousBase);
        UnmapViewOfFile(b + kWriteCombineBase);
    }
    if (!g_base) {
        LOGE("memory: could not reserve the 4 GB guest space");
        return false;
    }
    LOGI("memory: guest space at %p", static_cast<void*>(g_base));
    return true;
}

// page commit map, one byte per 4 KB page
static std::vector<uint8_t> g_committed(0x100000, 0);

bool Commit(uint32_t va, uint32_t size) {
    if (!size || InPhysical(va)) return true;
    uint32_t first = va & ~(kPage - 1);
    uint64_t end = (uint64_t(va) + size + kPage - 1) & ~uint64_t(kPage - 1);
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    if (!VirtualAlloc(g_base + first, size_t(end - first), MEM_COMMIT, PAGE_READWRITE)) {
        LOGE("memory: commit %08X+%X failed", first, uint32_t(end - first));
        return false;
    }
    for (uint64_t p = first; p < end; p += kPage) g_committed[size_t(p >> 12)] = 1;
    return true;
}

void Decommit(uint32_t va, uint32_t size) {
    if (InPhysical(va)) return;
    uint32_t first = va & ~(kPage - 1);
    uint64_t end = (uint64_t(va) + size + kPage - 1) & ~uint64_t(kPage - 1);
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    VirtualFree(g_base + first, size_t(end - first), MEM_DECOMMIT);
    for (uint64_t p = first; p < end; p += kPage) g_committed[size_t(p >> 12)] = 0;
}

bool IsCommitted(uint32_t va) { return InPhysical(va) || g_committed[va >> 12] != 0; }

// first fit allocator over a guest range
class Ranges {
public:
    void Init(uint32_t start, uint32_t size) { free_[start] = size; }

    void Remove(uint32_t start, uint32_t size) {
        // carve a fixed range out of the free list
        for (auto it = free_.begin(); it != free_.end(); ++it) {
            uint32_t fs = it->first, fz = it->second;
            if (start >= fs && uint64_t(start) + size <= uint64_t(fs) + fz) {
                free_.erase(it);
                if (start > fs) free_[fs] = start - fs;
                if (uint64_t(start) + size < uint64_t(fs) + fz) free_[start + size] = uint32_t(uint64_t(fs) + fz - start - size);
                return;
            }
        }
    }

    uint32_t Alloc(uint32_t size, uint32_t align, uint32_t lo, uint32_t hi, bool top_down) {
        if (!align) align = 1;
        if (top_down) {
            for (auto it = free_.rbegin(); it != free_.rend(); ++it) {
                uint64_t fs = it->first, fe = fs + it->second;
                uint64_t e = std::min<uint64_t>(fe, uint64_t(hi) + 1);
                if (e < size) continue;
                uint64_t a = (e - size) & ~uint64_t(align - 1);
                if (a < fs || a < lo) continue;
                Take(uint32_t(a), size);
                return uint32_t(a);
            }
            return 0;
        }
        for (auto& [fs, fz] : free_) {
            uint64_t a = std::max<uint64_t>(fs, lo);
            a = (a + align - 1) & ~uint64_t(align - 1);
            if (a + size <= uint64_t(fs) + fz && a + size - 1 <= hi) {
                Take(uint32_t(a), size);
                return uint32_t(a);
            }
        }
        return 0;
    }

    bool IsFree(uint32_t start, uint32_t size) const {
        auto it = free_.upper_bound(start);
        if (it == free_.begin()) return false;
        --it;
        return uint64_t(start) + size <= uint64_t(it->first) + it->second;
    }

    bool Free(uint32_t a, uint32_t* size_out = nullptr) {
        auto it = used_.find(a);
        if (it == used_.end()) return false;
        uint32_t size = it->second;
        used_.erase(it);
        if (size_out) *size_out = size;
        Release(a, size);
        return true;
    }

    void Release(uint32_t a, uint32_t size) {
        auto n = free_.emplace(a, size).first;
        auto next = std::next(n);
        if (next != free_.end() && n->first + n->second == next->first) {
            n->second += next->second;
            free_.erase(next);
        }
        if (n != free_.begin()) {
            auto prev = std::prev(n);
            if (prev->first + prev->second == n->first) {
                prev->second += n->second;
                free_.erase(n);
            }
        }
    }

    void Forget(uint32_t a) { used_.erase(a); }

    uint32_t SizeOf(uint32_t a) const {
        auto it = used_.find(a);
        return it == used_.end() ? 0 : it->second;
    }

    const std::map<uint32_t, uint32_t>& Taken() const { return used_; }

    uint64_t Used() const {
        uint64_t n = 0;
        for (auto& u : used_) n += u.second;
        return n;
    }

private:
    void Take(uint32_t a, uint32_t size) {
        Remove(a, size);
        used_[a] = size;
    }
    std::map<uint32_t, uint32_t> free_;
    std::map<uint32_t, uint32_t> used_;
};

// The host's own (AllocHost): the pictures and buffers our code makes, which a snapshot put back leaves allocated. It
// was the upper half of the system range, 128 MB, which the menus' pictures and the scopes' at 1440 lines filled; now
// 512 MB of its own, past the game's heap (0x80000000..0x88000000, src/game/pc_maps.cpp) and below the system range.
constexpr uint32_t kHostBase = 0x88000000;
constexpr uint32_t kHostSize = 0x20000000;
static_assert(kHostBase >= kContiguousBase + kRam && kHostBase + kHostSize <= kSystemBase);
static bool InHost(uint32_t va) { return va >= kHostBase && va - kHostBase < kHostSize; }
static std::map<uint32_t, uint32_t> g_unsaved;  // host blocks left out of snapshots, by address: their sizes

static Ranges g_contig, g_system, g_host, g_stacks;
static std::map<uint32_t, uint32_t> g_stack_tops;
static bool g_ranges_ready = false;

struct Reservation {
    uint32_t size;
    uint32_t protect;
    std::vector<uint8_t> commit;  // per page
};
static std::map<uint32_t, Reservation> g_reserved;
static Ranges g_user;

static void EnsureRanges() {
    if (g_ranges_ready) return;
    g_ranges_ready = true;
    g_contig.Init(kContiguousBase + kKernelDataSize, kRam - kKernelDataSize);
    g_system.Init(kSystemBase, kSystemSize / 2);  // as before the host's range moved
    g_host.Init(kHostBase, kHostSize);
    g_stacks.Init(kStackBase, kStackSize);
    g_user.Init(kUserLow, kUserHigh - kUserLow);
    Commit(kKernelDataBase, kKernelDataSize);
}

void ReserveImage(uint32_t base, uint32_t size) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    EnsureRanges();
    uint32_t b = base & ~0xFFFFu;
    uint32_t e = (base + size + 0xFFFF) & ~0xFFFFu;
    g_user.Remove(b, e - b);
    Reservation r{e - b, 4, std::vector<uint8_t>((e - b) / kPage, 1)};  // 4 is PAGE_READWRITE
    g_reserved[b] = std::move(r);
    Commit(b, e - b);
}

static Reservation* FindReservation(uint32_t addr, uint32_t* start) {
    auto it = g_reserved.upper_bound(addr);
    if (it == g_reserved.begin()) return nullptr;
    --it;
    if (addr >= it->first + it->second.size) return nullptr;
    *start = it->first;
    return &it->second;
}

uint32_t AllocateVirtual(uint32_t& base, uint32_t& size, uint32_t type, uint32_t protect) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    EnsureRanges();
    if (!size) return 0xC000000D;  // STATUS_INVALID_PARAMETER
    bool reserve = type & kMemReserve;
    bool commit = type & kMemCommit;
    if (!base && commit) reserve = true;
    if (reserve) {
        uint32_t sz = (size + 0xFFFF) & ~0xFFFFu;
        uint32_t a;
        if (base) {
            a = base & ~0xFFFFu;
            sz = ((base + size + 0xFFFF) & ~0xFFFFu) - a;
            if (!g_user.IsFree(a, sz)) return 0xC0000018;  // STATUS_CONFLICTING_ADDRESSES
            g_user.Remove(a, sz);
        } else {
            a = g_user.Alloc(sz, 0x10000, kUserLow, kUserHigh - 1, type & kMemTopDown);
            if (!a) return 0xC0000017;  // STATUS_NO_MEMORY
            g_user.Forget(a);
        }
        g_reserved[a] = Reservation{sz, protect, std::vector<uint8_t>(sz / kPage, 0)};
        base = a;
        size = sz;
    }
    if (commit) {
        uint32_t start;
        Reservation* r = FindReservation(base, &start);
        if (!r) return 0xC0000045;  // STATUS_INVALID_PAGE_PROTECTION stands in for not reserved
        uint32_t first = base & ~(kPage - 1);
        uint32_t end = (base + size + kPage - 1) & ~(kPage - 1);
        if (end > start + r->size) return 0xC0000018;  // STATUS_CONFLICTING_ADDRESSES
        Commit(first, end - first);
        for (uint32_t p = first; p < end; p += kPage) r->commit[(p - start) / kPage] = 1;
        base = first;
        size = end - first;
    }
    return 0;
}

uint32_t FreeVirtual(uint32_t& base, uint32_t& size, uint32_t type) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    uint32_t start;
    Reservation* r = FindReservation(base, &start);
    if (!r) return 0xC000009F;  // STATUS_MEMORY_NOT_ALLOCATED
    if (type & kMemRelease) {
        uint32_t sz = r->size;
        Decommit(start, sz);
        g_reserved.erase(start);
        g_user.Release(start, sz);
        base = start;
        size = sz;
        return 0;
    }
    uint32_t first = base & ~(kPage - 1);
    uint32_t end = size ? (base + size + kPage - 1) & ~(kPage - 1) : start + r->size;
    Decommit(first, end - first);
    for (uint32_t p = first; p < end; p += kPage) r->commit[(p - start) / kPage] = 0;
    base = first;
    size = end - first;
    return 0;
}

bool QueryVirtual(uint32_t addr, RegionInfo& out) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    uint32_t start;
    Reservation* r = FindReservation(addr, &start);
    std::memset(&out, 0, sizeof(out));
    if (!r) {
        out.base = addr & ~(kPage - 1);
        auto it = g_reserved.upper_bound(addr);
        uint32_t next = it == g_reserved.end() ? kUserHigh : it->first;
        out.size = next > out.base ? next - out.base : kPage;
        out.state = 0x10000;  // MEM_FREE
        out.protect = 1;      // PAGE_NOACCESS
        return addr < kUserHigh;
    }
    uint32_t page = (addr - start) / kPage;
    uint8_t c = r->commit[page];
    uint32_t n = page;
    while (n < r->commit.size() && r->commit[n] == c) n++;
    out.base = start + page * kPage;
    out.alloc_base = start;
    out.alloc_protect = r->protect;
    out.size = (n - page) * kPage;
    out.state = c ? kMemCommit : kMemReserve;
    out.protect = c ? r->protect : 0;
    out.type = 0x20000;  // MEM_PRIVATE
    return true;
}

uint32_t AllocContiguous(uint32_t size, uint32_t lowest, uint32_t highest, uint32_t align) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    EnsureRanges();
    size = (size + kPage - 1) & ~(kPage - 1);
    if (!size) size = kPage;
    align = std::max<uint32_t>(align, kPage);
    uint32_t lo = kContiguousBase | (lowest & (kRam - 1));
    uint32_t hi = highest >= kRam - 1 ? kContiguousBase + kRam - 1 : kContiguousBase | highest;
    // highest fit first: low memory stays free for requests limited to it (D3D report pages, first 16 MB)
    uint32_t a = g_contig.Alloc(size, align, lo, hi, true);
    if (!a) {
        LOGE("memory: contiguous allocation of %X bytes failed (%X..%X align %X), %llu KB in use", size, lowest, highest, align,
             (unsigned long long)(g_contig.Used() >> 10));
        return 0;
    }
    Commit(a, size);
    std::memset(g_base + a, 0, size);
    return a;
}

void FreeContiguous(uint32_t va) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    uint32_t size;
    if (g_contig.Free(va, &size)) Decommit(va, size);
}

static uint32_t AllocPool(Ranges& pool, uint32_t size, uint32_t align) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    EnsureRanges();
    size = (size + 15) & ~15u;
    if (!size) size = 16;
    uint32_t a = pool.Alloc(size, std::max<uint32_t>(align, 16), 0, 0xFFFFFFFF, false);  // each pool knows its range
    if (!a) {
        static bool logged[2] = {};
        bool host = &pool == &g_host;
        if (!logged[host]) LOGE("memory: the %s pool has no room for %u bytes", host ? "host" : "system", size);
        logged[host] = true;
        return 0;
    }
    Commit(a, size);
    std::memset(g_base + a, 0, size);
    return a;
}

uint32_t AllocSystem(uint32_t size, uint32_t align) { return AllocPool(g_system, size, align); }
uint32_t AllocHost(uint32_t size, uint32_t align) { return AllocPool(g_host, size, align); }

static bool HeldBySnapshot(uint32_t va);
// host blocks freed while a snapshot holds them, so not yet given back: by address, their sizes
static std::map<uint32_t, uint32_t> g_held_free;

void FreeSystem(uint32_t va) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    if (!InHost(va)) {
        g_system.Free(va);
        return;
    }
    g_unsaved.erase(va);
    // A snapshot's owners of it come back with a load, so it stays theirs, texels and all, until no snapshot holds it.
    if (HeldBySnapshot(va)) {
        g_held_free[va] = g_host.SizeOf(va);
    } else {
        g_host.Free(va);
    }
}

uint32_t AllocStack(uint32_t size) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    EnsureRanges();
    size = (size + 0xFFFF) & ~0xFFFFu;
    // one uncommitted guard page below the stack
    uint32_t a = g_stacks.Alloc(size + 0x10000, 0x10000, kStackBase, kStackBase + kStackSize - 1, false);
    if (!a) return 0;
    Commit(a + 0x10000, size);
    g_stack_tops[a + 0x10000 + size] = a;
    return a + 0x10000 + size;
}

void FreeStack(uint32_t top) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    auto it = g_stack_tops.find(top);
    if (it == g_stack_tops.end()) return;
    uint32_t size;
    if (g_stacks.Free(it->second, &size)) Decommit(it->second, size);
    g_stack_tops.erase(it);
}

uint32_t AllocationSize(uint32_t va) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    if (uint32_t s = g_contig.SizeOf(va)) return s;
    if (uint32_t s = g_system.SizeOf(va)) return s;
    if (uint32_t s = g_host.SizeOf(va)) return s;
    uint32_t start;
    if (Reservation* r = FindReservation(va, &start)) return r->size - (va - start);
    return 0;
}

uint32_t PhysicalFromVirtual(uint32_t va) {
    if (InPhysical(va)) return va & (kRam - 1);
    return va;
}

uint32_t VirtualFromPhysical(uint32_t pa) {
    if (pa < kRam) return kContiguousBase | pa;
    return pa;
}

Stats Query() {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Stats s{};
    s.total_pages = kRam / kPage;
    uint64_t vc = 0;
    for (auto& [a, r] : g_reserved)
        for (uint8_t c : r.commit) vc += c;
    s.virtual_committed = uint32_t(vc);
    s.contiguous_used = uint32_t(g_contig.Used() / kPage);
    s.system_used = uint32_t(g_system.Used() / kPage);
    uint64_t used = vc + s.contiguous_used + s.system_used;
    s.available_pages = used >= s.total_pages ? 0 : uint32_t(s.total_pages - used);
    return s;
}

struct Snapshot {
    struct Run {
        uint32_t va, size;
        size_t at;
    };
    std::vector<Run> runs;
    std::vector<uint8_t> bytes;
    std::vector<uint8_t> committed;
    Ranges contig, system, host, stacks, user;
    std::map<uint32_t, uint32_t> stack_tops;
    std::map<uint32_t, Reservation> reserved;
    ~Snapshot();
};

static std::vector<const Snapshot*> g_snapshots;  // those alive
// a save's snapshot may outlive this file's variables when the game closes
static bool g_closed = false;
static struct Closing {
    ~Closing() { g_closed = true; }
} g_closing;

static bool HeldBySnapshot(uint32_t va) {
    uint32_t size = g_host.SizeOf(va);
    for (const Snapshot* s : g_snapshots) {
        auto it = s->host.Taken().find(va);
        if (it != s->host.Taken().end() && it->second == size) return true;
    }
    return false;
}

Snapshot::~Snapshot() {
    if (g_closed) return;
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    std::erase(g_snapshots, this);
    for (auto it = g_held_free.begin(); it != g_held_free.end();) {
        if (HeldBySnapshot(it->first)) {
            ++it;
            continue;
        }
        g_host.Free(it->first);
        it = g_held_free.erase(it);
    }
}

// Physical memory once (its write combined view is the same), less the pages no contiguous block holds: with 128 MB
// (kernel/ram.h) a third of it is free, which a save would copy for nothing.
static bool Kept(uint32_t page) {
    uint32_t va = page << 12;
    if (!InPhysical(va)) return g_committed[page] != 0;
    return va < kWriteCombineBase && (va < kContiguousBase + kKernelDataSize || !g_contig.IsFree(va, kPage));
}

void LeaveOutOfSaves(uint32_t va) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    if (uint32_t size = InHost(va) ? g_host.SizeOf(va) : 0) g_unsaved[va] = size;
}

std::shared_ptr<const Snapshot> Take() {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    auto s = std::make_shared<Snapshot>();
    s->committed = g_committed;
    s->contig = g_contig;
    s->system = g_system;
    s->host = g_host;
    for (const auto& [va, size] : g_held_free) s->host.Free(va);  // freed already: not this snapshot's to hold
    s->stacks = g_stacks;
    s->user = g_user;
    s->stack_tops = g_stack_tops;
    s->reserved = g_reserved;
    size_t total = 0;
    // the pages wholly within blocks left out; one shared with another block is kept
    std::vector<uint8_t> left_out(g_committed.size(), 0);
    for (auto it = g_unsaved.begin(); it != g_unsaved.end();) {
        if (g_host.SizeOf(it->first) != it->second) {  // freed since
            it = g_unsaved.erase(it);
            continue;
        }
        uint64_t first = (uint64_t(it->first) + kPage - 1) / kPage, end = (uint64_t(it->first) + it->second) / kPage;
        for (uint64_t page = first; page < end; page++) left_out[size_t(page)] = 1;
        ++it;
    }
    auto kept = [&](uint32_t page) { return Kept(page) && !left_out[page]; };
    for (uint32_t page = 0; page < g_committed.size();) {
        if (!kept(page)) {
            page++;
            continue;
        }
        uint32_t first = page;
        while (page < g_committed.size() && kept(page)) page++;
        uint32_t size = (page - first) * kPage;
        s->runs.push_back({first * kPage, size, total});
        total += size;
    }
    s->bytes.resize(total);
    for (const Snapshot::Run& r : s->runs) std::memcpy(&s->bytes[r.at], g_base + r.va, r.size);
    g_snapshots.push_back(s.get());
    return s;
}

void Put(const Snapshot& s, std::vector<uint8_t>& changed) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    changed.assign(g_committed.size(), 0);
    for (uint32_t page = 0; page < g_committed.size(); page++) {
        uint32_t va = page * kPage;
        if (g_committed[page] == s.committed[page]) continue;
        changed[page] = 1;
        if (s.committed[page]) Commit(va, kPage);
        else if (!InHost(va)) Decommit(va, kPage);
    }
    auto back = [&](uint32_t va, const uint8_t* from, uint32_t size) {
        if (!std::memcmp(g_base + va, from, size)) return;
        std::memcpy(g_base + va, from, size);
        changed[va / kPage] = 1;
    };
    for (const Snapshot::Run& r : s.runs) {
        for (uint32_t off = 0; off < r.size; off += kPage) {
            uint32_t va = r.va + off;
            const uint8_t* from = &s.bytes[r.at + off];
            if (!InHost(va)) {
                back(va, from, kPage);
                continue;
            }
            // The host's blocks made since share pages with older ones and stay as they are: a texture's header put back
            // to zeros would have no references, and the game would free it into its own heap.
            const auto& then = s.host.Taken();
            auto it = then.upper_bound(va);
            if (it != then.begin()) --it;
            for (; it != then.end() && it->first < va + kPage; ++it) {
                if (g_host.SizeOf(it->first) != it->second) continue;
                uint32_t first = std::max<uint32_t>(it->first, va), end = std::min<uint32_t>(it->first + it->second, va + kPage);
                if (first < end) back(first, from + (first - va), end - first);
            }
        }
    }
    // freed since, but in use again as things stood then
    for (const auto& [va, size] : s.host.Taken()) g_held_free.erase(va);
    g_contig = s.contig;
    g_system = s.system;
    g_stacks = s.stacks;
    g_user = s.user;
    g_stack_tops = s.stack_tops;
    g_reserved = s.reserved;
}

uint64_t SnapshotBytes(const Snapshot& s) { return s.bytes.size(); }

}  // namespace mem

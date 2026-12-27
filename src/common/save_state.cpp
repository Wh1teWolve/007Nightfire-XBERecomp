// Quick save and load, as an emulator's save states. The recompiled code keeps its registers in X86Context and
// everything else in guest memory, so between two frames of the game's main thread a state is:
// - the guest's memory with the allocators' books (kernel/memory.cpp)
// - the thread's registers and pending APCs
// - the kernel's objects: handles, what they stand at, timers, files' positions (kernel/objects.cpp)
// - the host's side of Direct3D and DirectSound and what the hooks remember by guest addresses (common/save_keep.h)
// Textures and buffers the GPU holds are made from guest memory: those whose memory changed are marked to be made again.
//
// The host's stack is not in it. A state is put back only where the same calls lead to the end of a frame as when it
// was taken: the game's main loop, which menus, missions and the pause all run in. Driving.xbe has helper threads too
// (file reads, streaming, sound): each is a loop round one wait, and is held there while a state is taken or put back.
//
// A state is of one image's run. Going from default.xbe to Driving.xbe or back starts another process, without it.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <array>
#include <deque>
#include <optional>
#include <thread>
#include <vector>

#include "common/game_options.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "common/save_state.h"
#include "core/log.h"
#include "d3d/d3d8.h"
#include "d3d/simple_dirty.h"
#include "dsound/dsound.h"
#include "kernel/snapshot.h"

namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kQueryFile = 211;  // NtQueryInformationFile (handle, status block, out, size, class)
constexpr uint32_t kSetFile = 226;    // NtSetInformationFile, the same
constexpr uint32_t kPositionClass = 14;

struct FilePosition {
    uint32_t handle;
    uint64_t at;
};

struct HostStack {
    void* frames[48] = {};
    uint16_t count = 0;
    bool operator==(const HostStack& o) const { return count == o.count && std::equal(frames, frames + count, o.frames); }
};

struct State {
    X86Context ctx;
    std::deque<std::array<uint32_t, 4>> apcs;
    HostStack stack;
    std::shared_ptr<const mem::Snapshot> memory;
    std::shared_ptr<const kernel::ObjectsSnapshot> objects;
    std::shared_ptr<const kernel::ThreadsSnapshot> threads;
    std::vector<FilePosition> files;
    std::vector<save::Copy> kept;
};
std::optional<State> g_quick;
uint32_t g_quick_place = 0;  // StateFrame's as it was taken
std::optional<State> g_checkpoint;
bool g_checkpoint_newest = false;  // of the two

enum class Ask { None, Save, Load, Checkpoint, LastCheckpoint };
constexpr uint64_t kGiveUpMs = 2000;  // the helper threads are between two reads for longer than a moment in a load
constexpr uint32_t kHoldMs = 30;      // a try, one a frame
constexpr uint64_t kNoticeMs = 2000;
std::atomic<Ask> g_ask{Ask::None};
std::atomic<uint64_t> g_asked_at{0};
std::atomic<bool> g_has_checkpoint{false};
std::atomic<uint32_t> g_checkpoints_taken{0};
std::atomic<uint32_t> g_checkpoints_loaded{0};
std::atomic<bool> g_can_save{false};
std::atomic<const char*> g_notice{nullptr};
std::atomic<uint64_t> g_notice_at{0};

double Ms(Clock::time_point since) { return std::chrono::duration<double, std::milli>(Clock::now() - since).count(); }

// the kernel's own call, with its arguments and the position under the guest's stack
uint64_t FileCall(X86Context& ctx, uint32_t ordinal, uint32_t handle, uint64_t at) {
    constexpr uint32_t kRoom = 64;
    uint32_t esp = ctx.esp, eax = ctx.eax;
    ctx.esp -= kRoom;
    uint32_t status = ctx.esp + 32, position = ctx.esp + 40;
    kernel::W64(position, at);
    const uint32_t args[] = {0, handle, status, position, sizeof(uint64_t), kPositionClass};
    for (uint32_t i = 0; i < std::size(args); i++) kernel::W32(ctx.esp + i * 4, args[i]);
    x86_kernel(ctx, kernel::g_base, ordinal);
    at = kernel::R64(position);
    ctx.esp = esp;
    ctx.eax = eax;
    return at;
}

// the calls from the end of a frame up, past this file's own
__declspec(noinline) HostStack CallsHere(uint32_t skip) {
    HostStack s;
    s.count = RtlCaptureStackBackTrace(skip, uint32_t(std::size(s.frames)), s.frames, nullptr);
    return s;
}

// the threads that read or write the guest's memory beside the game's main one, held
class Held {
public:
    Held() {
        if (!kernel::HoldThreads(kHoldMs)) return;
        // a host thread may be running guest code that needs a helper thread to go on: then not now
        auto until = Clock::now() + std::chrono::milliseconds(kHoldMs);
        while (!save::Gate().try_lock()) {
            if (Clock::now() > until) {
                kernel::ReleaseThreads();
                return;
            }
            std::this_thread::yield();
        }
        d3d::Lock().lock();
        dsound::Lock().lock();
        held_ = true;
    }
    ~Held() {
        if (!held_) return;
        dsound::Lock().unlock();
        d3d::Lock().unlock();
        save::Gate().unlock();
        kernel::ReleaseThreads();
    }
    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;
    explicit operator bool() const { return held_; }

private:
    bool held_ = false;
};

// false when the other threads are not where they can be held yet
bool Save(X86Context& ctx, const HostStack& stack, std::optional<State>& to) {
    auto start = Clock::now();
    d3d::Settle();
    Held held;
    if (!held) return false;
    State s;
    for (uint32_t handle : kernel::FileHandles()) s.files.push_back({handle, FileCall(ctx, kQueryFile, handle, 0)});
    s.ctx = ctx;
    s.stack = stack;
    kernel::Thread* t = kernel::Current();
    {
        std::lock_guard<std::mutex> lock(t->apc_lock);
        s.apcs = t->apcs;
    }
    s.memory = mem::Take();
    s.objects = kernel::TakeObjects();
    s.threads = kernel::TakeThreads();
    s.kept = save::TakeKept();
    kernel::ObjectCounts n = kernel::CountObjects();
    LOGR("state: saved in %.1f ms: %llu MB, %zu handles of them %zu files, %zu objects by address, %zu timers, %zu "
         "DPCs, %zu APCs, %zu threads, %zu host variables, esp %08X, %u calls deep",
         Ms(start), (unsigned long long)(mem::SnapshotBytes(*s.memory) >> 20), n.handles, n.files, n.by_address, n.timers,
         n.dpcs, s.apcs.size(), kernel::Threads().size(), s.kept.size(), ctx.esp, stack.count);
    to = std::move(s);
    return true;
}

// the main thread is at the same place it was when the state was taken
bool SamePlace(const State& s, const X86Context& ctx, const HostStack& stack) {
    return s.stack == stack && s.ctx.esp == ctx.esp;
}

// The game's own options are the player's, not the state's: what was changed since it was taken stays.
std::vector<uint32_t> OwnOptions() {
    size_t count;
    const game::GameOption* options = game::GameOptions(&count);
    std::vector<uint32_t> values;
    for (size_t i = 0; i < count; i++)
        values.push_back(options[i].kind == game::OptionKind::Volume ? kernel::R32(options[i].address)
                                                                     : kernel::G<uint8_t>(options[i].address));
    return values;
}

void KeepOptions(const std::vector<uint32_t>& values) {
    const std::vector<uint32_t> old = OwnOptions();
    size_t count;
    const game::GameOption* options = game::GameOptions(&count);
    for (size_t i = 0; i < count; i++) {
        if (values[i] == old[i]) continue;
        if (options[i].kind == game::OptionKind::Volume) kernel::W32(options[i].address, values[i]);
        else kernel::G<uint8_t>(options[i].address) = uint8_t(values[i]);
        game::g_options_changed = true;
    }
}

// false when the other threads are not where they were yet
bool Load(X86Context& ctx, const State& s) {
    auto start = Clock::now();
    d3d::Settle();
    Held held;
    if (!held || !kernel::ThreadsMatch(*s.threads)) return false;
    std::vector<uint8_t> changed;
    const std::vector<uint32_t> options = OwnOptions();
    mem::Put(*s.memory, changed);
    KeepOptions(options);
    kernel::PutObjects(*s.objects);
    kernel::PutThreads(*s.threads);
    ctx = s.ctx;
    for (const FilePosition& f : s.files) FileCall(ctx, kSetFile, f.handle, f.at);
    kernel::Thread* t = kernel::Current();
    {
        std::lock_guard<std::mutex> lock(t->apc_lock);
        t->apcs = s.apcs;
    }
    save::PutKept(s.kept);
    gpu::MarkAllSimple();
    gpu::g_header_copies++;
    gpu::MarkPages(changed);
    LOGR("state: loaded in %.1f ms, %zu pages changed", Ms(start),
         size_t(std::count(changed.begin(), changed.end(), uint8_t(1))));
    return true;
}

void Request(Ask ask) {
    g_asked_at = GetTickCount64();
    g_ask = ask;
}

void Done(const char* notice) {
    g_ask = Ask::None;
    g_notice = notice;
    g_notice_at = GetTickCount64();
}

}  // namespace

void game::RequestSave() { Request(Ask::Save); }
void game::RequestLoad() { Request(Ask::Load); }
void game::RequestCheckpoint() {
    if (g_ask == Ask::None) Request(Ask::Checkpoint);
}
void game::RequestLastCheckpoint() { Request(Ask::LastCheckpoint); }
bool game::HasCheckpoint() { return g_has_checkpoint; }
void game::DropCheckpoint() {
    g_checkpoint.reset();
    g_checkpoint_newest = false;
    g_has_checkpoint = false;
}
uint32_t game::CheckpointsTaken() { return g_checkpoints_taken; }
uint32_t game::CheckpointsLoaded() { return g_checkpoints_loaded; }
bool game::CanSave() { return g_can_save; }
bool game::HasQuickSave(uint32_t place) { return g_quick && g_quick_place == place; }

const char* game::StateNotice() {
    const char* notice = g_notice;
    return notice && GetTickCount64() - g_notice_at < kNoticeMs ? notice : nullptr;
}

void game::StateFrame(X86Context& ctx, bool can_save, bool can_load, uint32_t place) {
    g_can_save = can_save;
    Ask ask = g_ask;
    if (ask == Ask::None) return;
    bool late = GetTickCount64() - g_asked_at > kGiveUpMs;
    HostStack stack = CallsHere(2);
    if (ask == Ask::Save) {
        if (!can_save || late) return Done("CAN'T SAVE NOW");
        if (!Save(ctx, stack, g_quick)) return;
        g_quick_place = place;
        g_checkpoint_newest = false;
        return Done("GAME SAVED");
    }
    if (ask == Ask::Checkpoint) {  // nobody asked for it, so nobody is told it failed
        if (!can_save || late) return Done(nullptr);
        if (!Save(ctx, stack, g_checkpoint)) return;
        g_has_checkpoint = true;
        g_checkpoint_newest = true;
        g_checkpoints_taken++;
        return Done("CHECKPOINT");
    }
    // the quick load goes back to the mission's checkpoint too, when that is the later
    bool last_checkpoint = ask == Ask::LastCheckpoint || g_checkpoint_newest;
    const std::optional<State>& state = last_checkpoint ? g_checkpoint : g_quick;
    if (!state) return Done(last_checkpoint ? "CAN'T LOAD NOW" : "NO QUICK SAVE");
    if (!can_load || late || !SamePlace(*state, ctx, stack)) {
        LOGR("state: not loaded, esp %08X for %08X, %u calls deep for %u%s", ctx.esp, state->ctx.esp, stack.count,
             state->stack.count, late ? ", too late" : "");
        return Done("CAN'T LOAD NOW");
    }
    if (!Load(ctx, *state)) return;
    if (last_checkpoint) g_checkpoints_loaded++;
    StopRumble();
    Done("GAME LOADED");
}

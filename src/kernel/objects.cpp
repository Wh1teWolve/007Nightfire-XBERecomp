// The SDK's kernel objects with snapshots of them (kernel/snapshot.h)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <queue>

#include "common/save_keep.h"
#include "core/log.h"
#include "kernel/kernel.h"
#include "kernel/snapshot.h"

namespace kernel {

struct Waiter {
    std::condition_variable cv;
};

namespace {

std::mutex g_dispatch;
std::vector<Waiter*> g_waiters;  // every blocked Wait, for SignalChanged

std::mutex g_handles_lock;
std::unordered_map<uint32_t, ObjectRef> g_handles;
uint32_t g_next_handle = 0x1000;

std::mutex g_ptr_lock;
struct PtrEntry {
    ObjectRef obj;
    uint32_t serial;
};
std::unordered_map<uint32_t, PtrEntry> g_by_ptr;
uint32_t g_serial = 1;
constexpr uint32_t kStamp = 0x4A424F4Bu;  // written into WaitListHead.Blink of objects the host tracks

std::mutex g_names_lock;
std::unordered_map<std::string, std::weak_ptr<Object>> g_names;

}  // namespace

// Threads held for a saved state, all under the dispatcher lock.

namespace {

// the host's calls a wait was reached by, which are the guest's too
struct Calls {
    std::array<void*, 48> frames{};
    uint16_t count = 0;
    bool operator==(const Calls&) const = default;
};

// what a thread waits for; its own copy, as a state put back changes it
struct Waited {
    std::vector<ObjectRef> objs;
    bool wait_all = false;
    bool alertable = false;
    bool infinite = false;
    int64_t deadline = 0;
};

struct Parked {
    Waited* waited;
    Calls calls;
};

struct Counted {
    Calls calls;
    uint32_t times = 0;
};

bool g_hold = false;
Thread* g_holder = nullptr;
std::unordered_map<Thread*, Parked> g_parked;
std::unordered_map<Thread*, std::vector<Counted>> g_places;  // where each thread waits, and how often it did
std::condition_variable g_parked_cv, g_release_cv;

__declspec(noinline) Calls CallsHere() {
    Calls c;
    c.count = RtlCaptureStackBackTrace(1, uint32_t(c.frames.size()), c.frames.data(), nullptr);
    return c;
}

void CountPlace(Thread* t, const Calls& calls) {
    constexpr size_t kMostPlaces = 64;
    std::vector<Counted>& places = g_places[t];
    auto it = std::find_if(places.begin(), places.end(), [&](const Counted& c) { return c.calls == calls; });
    if (it != places.end()) it->times++;
    else if (places.size() < kMostPlaces) places.push_back({calls, 1});
}

// the wait a thread's loop comes back to: the one it was most often in
bool AtHome(Thread* t, const Calls& calls) {
    auto places = g_places.find(t);
    if (places == g_places.end()) return false;
    auto most = std::max_element(places->second.begin(), places->second.end(),
                                 [](const Counted& a, const Counted& b) { return a.times < b.times; });
    return most != places->second.end() && most->calls == calls;
}

}  // namespace

std::mutex& DispatchLock() { return g_dispatch; }
void SignalChanged() {
    for (Waiter* w : g_waiters) w->cv.notify_one();
}

// only the threads blocked on this object; waking every waiter on each signal kept file reader threads busy
static void Wake(Object& o) {
    for (Waiter* w : o.waiters) w->cv.notify_one();
}

// a Wait's place on its objects' waiter lists while it blocks, under the dispatcher lock
struct Queued {
    const std::vector<ObjectRef>& objs;
    Waiter w;
    bool on = false;
    void Add() {
        for (auto& o : objs) {
            if (o) o->waiters.push_back(&w);
        }
        g_waiters.push_back(&w);
        on = true;
    }
    void Remove() {
        if (!on) return;
        for (auto& o : objs) {
            if (o) std::erase(o->waiters, &w);
        }
        std::erase(g_waiters, &w);
        on = false;
    }
    ~Queued() { Remove(); }
};

uint32_t NewHandle(ObjectRef obj) {
    std::lock_guard<std::mutex> lock(g_handles_lock);
    uint32_t h = g_next_handle;
    g_next_handle += 4;
    g_handles[h] = std::move(obj);
    return h;
}

ObjectRef FromHandle(uint32_t handle) {
    if (handle == 0xFFFFFFFE) return CurrentRef();  // NtCurrentThread pseudo handle
    std::lock_guard<std::mutex> lock(g_handles_lock);
    auto it = g_handles.find(handle);
    return it == g_handles.end() ? nullptr : it->second;
}

bool CloseHandle(uint32_t handle) {
    std::lock_guard<std::mutex> lock(g_handles_lock);
    return g_handles.erase(handle) != 0;
}

uint32_t DuplicateHandle(uint32_t handle) {
    ObjectRef o = FromHandle(handle);
    return o ? NewHandle(o) : 0;
}

// serial in WaitListHead.Flink, stamp in Blink
static void Stamp(uint32_t guest, uint32_t serial) {
    W32(guest + 8, serial);
    W32(guest + 12, kStamp);
}

void Bind(ObjectRef obj, uint32_t guest) {
    obj->guest = guest;
    std::lock_guard<std::mutex> lock(g_ptr_lock);
    uint32_t serial = g_serial++;
    g_by_ptr[guest] = {obj, serial};
    Stamp(guest, serial);
}

ObjectRef FromPointer(uint32_t guest) {
    if (!guest) return nullptr;
    std::lock_guard<std::mutex> lock(g_ptr_lock);
    auto it = g_by_ptr.find(guest);
    if (it != g_by_ptr.end() && R32(guest + 12) == kStamp && R32(guest + 8) == it->second.serial) return it->second.obj;
    // first sight, or the guest reinitialised the structure: build from the header
    uint8_t type = G<uint8_t>(guest);
    int32_t state = int32_t(R32(guest + 4));
    ObjectRef o;
    switch (type) {
        case 0:
        case 1:
            o = std::make_shared<Object>(ObjType::Event);
            o->notification = type == 0;
            o->signal = state;
            break;
        case 2:
            o = std::make_shared<Object>(ObjType::Mutant);
            o->signal = state;
            break;
        case 5:
            o = std::make_shared<Object>(ObjType::Semaphore);
            o->signal = state;
            o->limit = int32_t(R32(guest + 0x10));
            break;
        case 8:
        case 9:
            o = std::make_shared<Object>(ObjType::Timer);
            o->notification = type == 8;
            o->signal = state;
            break;
        case 6:
            if (it != g_by_ptr.end()) return it->second.obj;  // threads keep their object
            o = std::make_shared<Object>(ObjType::Other);
            break;
        default:
            LOGW("objects: unknown dispatcher type %u at %08X", type, guest);
            if (Current()) LogGuestStack(*Current()->ctx, 64);
            o = std::make_shared<Object>(ObjType::Event);
            o->notification = true;
            o->signal = state;
            break;
    }
    o->guest = guest;
    uint32_t serial = g_serial++;
    g_by_ptr[guest] = {o, serial};
    Stamp(guest, serial);
    return o;
}

ObjectRef FindNamed(const std::string& name) {
    std::lock_guard<std::mutex> lock(g_names_lock);
    auto it = g_names.find(name);
    return it == g_names.end() ? nullptr : it->second.lock();
}

void AddNamed(const std::string& name, ObjectRef obj) {
    std::lock_guard<std::mutex> lock(g_names_lock);
    obj->name = name;
    g_names[name] = obj;
}

void SetSignal(Object& o, int32_t v) {
    o.signal = v;
    if (o.guest) W32(o.guest + 4, uint32_t(v));
}

static uint32_t Me() {
    Thread* t = Current();
    return t ? t->ethread : 1;
}

static bool Satisfied(Object& o, uint32_t me) {
    if (o.type == ObjType::Mutant) return o.signal > 0 || o.owner == me;
    return o.signal > 0;
}

static void Consume(Object& o, uint32_t me) {
    switch (o.type) {
        case ObjType::Event:
        case ObjType::Timer:
            if (!o.notification) SetSignal(o, 0);
            break;
        case ObjType::Semaphore:
            SetSignal(o, o.signal - 1);
            break;
        case ObjType::Mutant:
            if (o.owner == me) {
                o.recursion++;
            } else {
                o.owner = me;
                o.recursion = 1;
                SetSignal(o, 0);
            }
            break;
        default:
            break;
    }
}

int64_t Now100ns() {
    using namespace std::chrono;
    // 1601 to 1970 in 100 ns units
    auto t = duration_cast<nanoseconds>(system_clock::now().time_since_epoch()).count();
    return t / 100 + 116444736000000000ll;
}

int64_t ToDeadline(int64_t due) {
    using namespace std::chrono;
    int64_t now = duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
    if (due < 0) return now + (-due) * 100;  // negative due is relative, positive is absolute system time
    int64_t rel = due - Now100ns();
    return now + std::max<int64_t>(rel, 0) * 100;
}

static uint32_t WaitFor(Waited waited, const Calls& calls) {
    using namespace std::chrono;
    Thread* self = Current();
    uint32_t me = Me();
    auto& [objs, wait_all, alertable, infinite, deadline] = waited;
    std::unique_lock<std::mutex> lock(g_dispatch);
    if (self && calls.count) CountPlace(self, calls);
    Queued queued{objs};
    for (;;) {
        if (g_hold && self && calls.count && self != g_holder) {
            queued.Remove();
            g_parked[self] = {&waited, calls};
            g_parked_cv.notify_all();
            g_release_cv.wait(lock, [] { return !g_hold; });
            g_parked.erase(self);
        }
        if (wait_all) {
            bool all = std::all_of(objs.begin(), objs.end(), [&](const ObjectRef& o) { return o && Satisfied(*o, me); });
            if (all) {
                for (auto& o : objs) Consume(*o, me);
                return kWait0;
            }
        } else {
            for (size_t i = 0; i < objs.size(); i++)
                if (objs[i] && Satisfied(*objs[i], me)) {
                    Consume(*objs[i], me);
                    return kWait0 + uint32_t(i);
                }
        }
        if (alertable && self) {
            bool pending;
            {
                std::lock_guard<std::mutex> al(self->apc_lock);
                pending = !self->apcs.empty();
            }
            if (pending) {
                queued.Remove();
                lock.unlock();
                RunApcs(*self);
                return kUserApc;
            }
        }
        if (!infinite) {
            int64_t now = duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
            if (now >= deadline) return kTimeout;
            if (!queued.on) queued.Add();
            // bounded so alertable waits notice new APCs
            queued.w.cv.wait_for(lock, nanoseconds(std::min<int64_t>(deadline - now, 50000000)));
        } else {
            if (!queued.on) queued.Add();
            queued.w.cv.wait_for(lock, milliseconds(50));
        }
    }
}

uint32_t Wait(const std::vector<ObjectRef>& objs, bool wait_all, int64_t timeout, bool alertable) {
    SuspendPoint();
    // the place is only of use with another thread about, which default.xbe never has
    bool others = Threads().size() > 1;
    bool infinite = timeout == INT64_MAX;
    uint32_t r = WaitFor({objs, wait_all, alertable, infinite, infinite ? 0 : ToDeadline(timeout)},
                         others ? CallsHere() : Calls{});
    SuspendPoint();
    return r;
}

int32_t SetEvent(Object& o) {
    std::lock_guard<std::mutex> lock(g_dispatch);
    int32_t old = o.signal;
    SetSignal(o, 1);
    Wake(o);
    return old;
}

int32_t ResetEvent(Object& o) {
    std::lock_guard<std::mutex> lock(g_dispatch);
    int32_t old = o.signal;
    SetSignal(o, 0);
    return old;
}

int32_t PulseEvent(Object& o) {
    // waiters already blocked cannot be told apart here, so a pulse behaves like set for one pass
    std::lock_guard<std::mutex> lock(g_dispatch);
    int32_t old = o.signal;
    SetSignal(o, 1);
    Wake(o);
    return old;
}

int32_t ReleaseSemaphore(Object& o, int32_t count, uint32_t& status) {
    std::lock_guard<std::mutex> lock(g_dispatch);
    int32_t old = o.signal;
    if (o.limit && old + count > o.limit) {
        status = kSemaphoreLimitExceeded;
        return old;
    }
    SetSignal(o, old + count);
    status = kSuccess;
    Wake(o);
    return old;
}

int32_t ReleaseMutant(Object& o, uint32_t& status) {
    std::lock_guard<std::mutex> lock(g_dispatch);
    uint32_t me = Me();
    if (o.owner != me) {
        status = kMutantNotOwned;
        return o.signal;
    }
    int32_t old = o.signal;
    if (--o.recursion == 0) {
        o.owner = 0;
        SetSignal(o, 1);
        Wake(o);
    }
    status = kSuccess;
    return old;
}

// timers and DPCs

namespace {

struct TimerEntry {
    int64_t deadline;
    uint64_t seq;
    ObjectRef timer;
    int32_t period_ms;
    uint32_t dpc;
    std::weak_ptr<Thread> apc_thread;
    uint32_t apc_routine, apc_context;
    bool operator>(const TimerEntry& o) const { return deadline > o.deadline; }
};

std::mutex g_timer_lock;
std::condition_variable g_timer_cv;
std::priority_queue<TimerEntry, std::vector<TimerEntry>, std::greater<TimerEntry>> g_timers;
std::unordered_map<Object*, uint64_t> g_timer_seq;  // latest arm per timer, older entries are stale
uint64_t g_seq = 1;
bool g_timer_thread = false;

std::mutex g_dpc_lock;
std::condition_variable g_dpc_cv;
std::deque<std::array<uint32_t, 3>> g_dpcs;
bool g_dpc_thread = false;

}  // namespace

void RunDpcs(X86Context& ctx) {
    for (;;) {
        std::array<uint32_t, 3> d;
        {
            std::unique_lock<std::mutex> lock(g_dpc_lock);
            g_dpc_cv.wait(lock, [] { return !g_dpcs.empty(); });
        }
        // taken off the queue and run in one go, as a state may be taken or put back in between
        std::lock_guard<std::recursive_mutex> gate(save::Gate());
        {
            std::lock_guard<std::mutex> lock(g_dpc_lock);
            if (g_dpcs.empty()) continue;
            d = g_dpcs.front();
            g_dpcs.pop_front();
        }
        uint32_t dpc = d[0];
        G<uint8_t>(dpc + 2) = 0;  // Inserted
        uint32_t routine = R32(dpc + 0x0C), context = R32(dpc + 0x10);  // KDPC.DeferredRoutine and DeferredContext
        if (routine) CallGuest(ctx, routine, {dpc, context, d[1], d[2]});
    }
}

void QueueDpc(uint32_t dpc, uint32_t arg1, uint32_t arg2) {
    std::lock_guard<std::mutex> lock(g_dpc_lock);
    W32(dpc + 0x14, arg1);  // KDPC.SystemArgument1 and 2
    W32(dpc + 0x18, arg2);
    g_dpcs.push_back({dpc, arg1, arg2});
    g_dpc_cv.notify_one();
    if (!g_dpc_thread) {
        g_dpc_thread = true;
        StartHostThread("dpc", [](X86Context& ctx) { RunDpcs(ctx); });
    }
}

static void TimerLoop() {
    using namespace std::chrono;
    std::unique_lock<std::mutex> lock(g_timer_lock);
    for (;;) {
        if (g_timers.empty()) {
            g_timer_cv.wait(lock);
            continue;
        }
        int64_t now = duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
        TimerEntry e = g_timers.top();
        if (e.deadline > now) {
            g_timer_cv.wait_for(lock, nanoseconds(e.deadline - now));
            continue;
        }
        g_timers.pop();
        auto it = g_timer_seq.find(e.timer.get());
        if (it == g_timer_seq.end() || it->second != e.seq) continue;
        {
            std::lock_guard<std::mutex> dl(g_dispatch);
            SetSignal(*e.timer, 1);
            Wake(*e.timer);
        }
        if (e.dpc) QueueDpc(e.dpc, uint32_t(Now100ns()), uint32_t(Now100ns() >> 32));
        if (auto t = e.apc_thread.lock(); t && e.apc_routine)
            QueueApc(*t, e.apc_routine, e.apc_context, uint32_t(Now100ns()), uint32_t(Now100ns() >> 32));
        if (e.period_ms > 0) {
            e.deadline += int64_t(e.period_ms) * 1000000;
            g_timers.push(e);
        } else {
            g_timer_seq.erase(e.timer.get());
        }
    }
}

void SetTimer(ObjectRef timer, int64_t due, int32_t period_ms, uint32_t dpc, std::shared_ptr<Thread> apc_thread,
              uint32_t apc_routine, uint32_t apc_context) {
    std::lock_guard<std::mutex> lock(g_timer_lock);
    if (!g_timer_thread) {
        g_timer_thread = true;
        std::thread(TimerLoop).detach();
    }
    {
        std::lock_guard<std::mutex> dl(g_dispatch);
        SetSignal(*timer, 0);
    }
    uint64_t seq = g_seq++;
    g_timer_seq[timer.get()] = seq;
    g_timers.push({ToDeadline(due), seq, timer, period_ms, dpc, apc_thread, apc_routine, apc_context});
    g_timer_cv.notify_all();
}

bool CancelTimer(Object& timer) {
    std::lock_guard<std::mutex> lock(g_timer_lock);
    return g_timer_seq.erase(&timer) != 0;
}

// snapshots

static int64_t SteadyNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct ObjectsSnapshot {
    struct State {
        ObjectRef object;  // a handle closed since is open again: its file stays open with the snapshot
        int32_t signal, limit;
        bool notification;
        uint32_t owner, recursion;
    };
    std::vector<State> states;
    std::unordered_map<uint32_t, ObjectRef> handles;
    uint32_t next_handle;
    std::unordered_map<uint32_t, PtrEntry> by_ptr;
    uint32_t serial;
    decltype(g_timers) timers;
    std::unordered_map<Object*, uint64_t> timer_seq;
    int64_t at;
    std::deque<std::array<uint32_t, 3>> dpcs;
};

std::shared_ptr<const ObjectsSnapshot> TakeObjects() {
    std::scoped_lock lock(g_timer_lock, g_dpc_lock, g_dispatch, g_handles_lock, g_ptr_lock);
    auto s = std::make_shared<ObjectsSnapshot>();
    s->handles = g_handles;
    s->next_handle = g_next_handle;
    s->by_ptr = g_by_ptr;
    s->serial = g_serial;
    s->timers = g_timers;
    s->timer_seq = g_timer_seq;
    s->at = SteadyNs();
    s->dpcs = g_dpcs;
    auto add = [&](const ObjectRef& o) {
        if (o) s->states.push_back({o, o->signal, o->limit, o->notification, o->owner, o->recursion});
    };
    for (auto& [h, o] : g_handles) add(o);
    for (auto& [va, e] : g_by_ptr) add(e.obj);
    return s;
}

void PutObjects(const ObjectsSnapshot& s) {
    std::scoped_lock lock(g_timer_lock, g_dpc_lock, g_dispatch, g_handles_lock, g_ptr_lock);
    g_handles = s.handles;
    g_next_handle = s.next_handle;
    g_by_ptr = s.by_ptr;
    g_serial = s.serial;
    for (const ObjectsSnapshot::State& o : s.states) {
        o.object->signal = o.signal;
        o.object->limit = o.limit;
        o.object->notification = o.notification;
        o.object->owner = o.owner;
        o.object->recursion = o.recursion;
    }
    // what was left of each timer is left again
    int64_t gone = SteadyNs() - s.at;
    g_timers = {};
    for (auto left = s.timers; !left.empty(); left.pop()) {
        TimerEntry e = left.top();
        e.deadline += gone;
        g_timers.push(e);
    }
    g_timer_seq = s.timer_seq;
    g_dpcs = s.dpcs;
    g_timer_cv.notify_all();
    g_dpc_cv.notify_all();
    SignalChanged();
}

std::vector<uint32_t> FileHandles() {
    std::lock_guard<std::mutex> lock(g_handles_lock);
    std::vector<uint32_t> files;
    for (auto& [h, o] : g_handles)
        if (o && o->type == ObjType::File) files.push_back(h);
    return files;
}

struct ThreadsSnapshot {
    struct State {
        ThreadRef thread;
        X86Context ctx;
        std::deque<std::array<uint32_t, 4>> apcs;
        Calls calls;
        Waited waited;
    };
    std::vector<State> states;
    int64_t at;
};

static std::vector<ThreadRef> OtherThreads() {
    std::vector<ThreadRef> others = Threads();
    std::erase_if(others, [](const ThreadRef& t) { return t.get() == Current(); });
    return others;
}

bool HoldThreads(uint32_t ms) {
    std::vector<ThreadRef> others = OtherThreads();
    std::unique_lock<std::mutex> lock(g_dispatch);
    g_hold = true;
    g_holder = Current();
    SignalChanged();
    auto home = [&](const ThreadRef& t) {
        auto it = g_parked.find(t.get());
        return it != g_parked.end() && AtHome(t.get(), it->second.calls);
    };
    auto parked = [&](const ThreadRef& t) { return g_parked.contains(t.get()); };
    g_parked_cv.wait_for(lock, std::chrono::milliseconds(ms),
                         [&] { return std::all_of(others.begin(), others.end(), parked); });
    if (std::all_of(others.begin(), others.end(), home)) return true;
    static int logged = 0;
    for (const ThreadRef& t : others) {
        if (!home(t) && logged++ < 24) LOGR("state: thread %X %s", t->id, parked(t) ? "waits elsewhere" : "is at work");
    }
    g_hold = false;
    g_release_cv.notify_all();
    return false;
}

void ReleaseThreads() {
    std::lock_guard<std::mutex> lock(g_dispatch);
    g_hold = false;
    g_release_cv.notify_all();
}

std::shared_ptr<const ThreadsSnapshot> TakeThreads() {
    auto s = std::make_shared<ThreadsSnapshot>();
    std::vector<ThreadRef> others = OtherThreads();
    std::lock_guard<std::mutex> lock(g_dispatch);
    s->at = SteadyNs();
    for (const ThreadRef& t : others) {
        const Parked& p = g_parked.at(t.get());
        std::lock_guard<std::mutex> apcs(t->apc_lock);
        s->states.push_back({t, *t->ctx, t->apcs, p.calls, *p.waited});
    }
    return s;
}

bool ThreadsMatch(const ThreadsSnapshot& s) {
    std::vector<ThreadRef> others = OtherThreads();
    if (others.size() != s.states.size()) return false;
    std::lock_guard<std::mutex> lock(g_dispatch);
    return std::all_of(s.states.begin(), s.states.end(), [](const ThreadsSnapshot::State& t) {
        auto it = g_parked.find(t.thread.get());
        return it != g_parked.end() && it->second.calls == t.calls && t.thread->ctx->esp == t.ctx.esp;
    });
}

bool PutThreads(const ThreadsSnapshot& s) {
    if (!ThreadsMatch(s)) return false;
    std::lock_guard<std::mutex> lock(g_dispatch);
    int64_t gone = SteadyNs() - s.at;
    for (const ThreadsSnapshot::State& t : s.states) {
        Waited& waited = *g_parked.at(t.thread.get()).waited;
        waited = t.waited;
        if (!waited.infinite) waited.deadline += gone;
        *t.thread->ctx = t.ctx;
        std::lock_guard<std::mutex> apcs(t.thread->apc_lock);
        t.thread->apcs = t.apcs;
    }
    return true;
}

ObjectCounts CountObjects() {
    size_t files = FileHandles().size();
    std::scoped_lock lock(g_timer_lock, g_dpc_lock, g_handles_lock, g_ptr_lock);
    return {g_handles.size(), files, g_by_ptr.size(), g_timers.size(), g_dpcs.size()};
}

}  // namespace kernel

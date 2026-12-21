#pragma once
#include "d3d/shader_store.h"

#include <algorithm>
#include <atomic>
#include <functional>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/log.h"

namespace gpu {

// The pipelines of the runs before and of the starter set (shader_store.h), made on threads from the renderer's start.
// A draw that needs one sooner makes it itself, or waits for the thread that is making it. One whose shaders aren't
// there yet, a starter shader whose program the game hasn't made yet, is made once they are: as its level loads.
template <class T>
class Ahead {
public:
    using MakeFn = std::function<T(const PsoKey&, ID3DBlob* vs, ID3DBlob* ps)>;
    using KeyFn = std::function<uint64_t(const PsoKey&)>;
    ~Ahead() { Stop(); }

    // which: whose keys, the first's renewed after an update (renewing); key_of: what Take is asked by
    void Start(std::vector<store::Pipes> which, store::Code code, store::Renewing renewing, KeyFn key_of, MakeFn make,
               const char* name) {
        code_ = code;
        key_of_ = std::move(key_of);
        make_ = std::move(make);
        name_ = name;
        threads_.emplace_back([this, which = std::move(which), renewing] { Prepare(which, renewing); });
    }
    void Stop() {
        stop_ = true;
        for (std::thread& t : threads_) t.join();
        threads_.clear();
    }
    // empty: the caller makes it
    T Take(uint64_t key) {
        if (!ready_.load(std::memory_order_acquire)) return T{};
        auto it = by_key_.find(key);
        if (it == by_key_.end()) return T{};
        Slot& s = *it->second;
        uint32_t state = kWaiting;
        if (s.state.compare_exchange_strong(state, kMade)) return T{};
        if (state == kMaking) s.state.wait(kMaking);
        T out = std::move(s.made);
        s.made = T{};  // a handle's move leaves it
        return out;
    }
    // after Stop: each made and never taken
    template <class Drop>
    void DropLeft(Drop drop) {
        for (Slot& s : slots_)
            if (s.state == kMade && s.made) drop(s.made);
    }

private:
    static constexpr uint32_t kWaiting = 0, kMaking = 1, kMade = 2;
    struct Slot {
        PsoKey key;
        std::atomic<uint32_t> state = kWaiting;
        T made{};
    };

    // on a thread: after an update, the first renderer's keys as this build's shaders hash; then the threads to make them
    void Prepare(const std::vector<store::Pipes>& which, store::Renewing renewing) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        std::vector<PsoKey> keys;
        std::unordered_set<uint64_t> have;
        for (size_t w = 0; w < which.size(); w++) {
            if (w == 0) store::Renew(code_, renewing);
            std::vector<PsoKey> more = store::Pipelines(which[w]);
            for (PsoKey& k : more) {
                uint64_t vs = store::Renewed(code_, k.vs), ps = store::Renewed(code_, k.ps);
                if (vs != k.vs || ps != k.ps) {
                    k.vs = vs, k.ps = ps;
                    if (w == 0) store::KeepPipeline(which[0], k);
                }
                if (have.insert(key_of_(k)).second) keys.push_back(k);
            }
            if (w == 0) store::MarkRenewed(code_, renewing);
        }
        slots_ = std::vector<Slot>(keys.size());
        for (size_t i = 0; i < keys.size(); i++) {
            slots_[i].key = keys[i];
            by_key_.emplace(key_of_(keys[i]), &slots_[i]);
        }
        ready_.store(true, std::memory_order_release);
        if (keys.empty()) return;
        start_ = PerfClock::now();
        size_t count = std::min<size_t>(std::clamp(std::thread::hardware_concurrency() / 4, 1u, 4u), keys.size());
        std::vector<std::thread> pool;
        for (size_t i = 1; i < count; i++) pool.emplace_back([this] { Run(); });
        Run();
        for (std::thread& t : pool) t.join();
        LOGR("%s: %zu pipelines made ahead in %.0f ms, %zu wait for their shaders", name_, made_.load(),
             PerfMs(start_), deferred_.size());
        Later();
    }

    // true when made or taken; false when its shaders aren't there yet
    bool MakeSlot(Slot& s) {
        uint32_t state = kWaiting;
        if (s.state.load() != kWaiting) return true;
        Microsoft::WRL::ComPtr<ID3DBlob> vs = store::Make(code_, s.key.vs);
        Microsoft::WRL::ComPtr<ID3DBlob> ps = vs ? store::Make(code_, s.key.ps) : nullptr;
        if (!vs || !ps) return false;
        if (!s.state.compare_exchange_strong(state, kMaking)) return true;
        s.made = make_(s.key, vs.Get(), ps.Get());
        s.state = kMade;
        s.state.notify_all();
        made_++;
        return true;
    }

    void Run() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        store::AheadBusy(1);
        for (size_t i = next_++; i < slots_.size() && !stop_; i = next_++) {
            if (MakeSlot(slots_[i])) continue;
            std::lock_guard l(deferred_lock_);
            deferred_.push_back(i);
        }
        store::AheadBusy(-1);
    }

    // those waiting for their shaders, each time more starter shaders are made
    void Later() {
        uint64_t seen = store::Made();
        while (!stop_ && !deferred_.empty()) {
            store::WaitMade(seen, 250);
            uint64_t now = store::Made();
            if (now == seen) continue;
            seen = now;
            store::AheadBusy(1);
            size_t before = made_;
            std::erase_if(deferred_, [&](size_t i) { return stop_ || MakeSlot(slots_[i]); });
            store::AheadBusy(-1);
            if (made_ != before) LOGR("%s: %zu more pipelines made as their shaders were", name_, made_ - before);
        }
    }

    store::Code code_ = store::Code::Dxbc;
    KeyFn key_of_;
    MakeFn make_;
    const char* name_ = "";
    std::vector<Slot> slots_;
    std::unordered_map<uint64_t, Slot*> by_key_;
    std::vector<std::thread> threads_;
    std::atomic<bool> ready_ = false;
    std::atomic<size_t> next_ = 0;
    std::atomic<size_t> made_ = 0;
    std::atomic<bool> stop_ = false;
    std::mutex deferred_lock_;
    std::vector<size_t> deferred_;
    PerfClock::time_point start_;
};

}  // namespace gpu

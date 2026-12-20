#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "kernel/kernel.h"

// The guest's memory and kernel objects as they stand, for common/save_state.cpp. Taken and put back on the game's
// thread with every host thread that touches the guest held.
namespace mem {

struct Snapshot;
std::shared_ptr<const Snapshot> Take();
// pages gets a byte per 4 KB page of the guest space, 1 where putting the snapshot back changed it
void Put(const Snapshot& s, std::vector<uint8_t>& changed);
uint64_t SnapshotBytes(const Snapshot& s);
// A block of the host's (AllocSystem in our code) that snapshots leave out: a picture's texels, which only our drawing
// reads and which can be large. Putting a snapshot back leaves them as they are now.
void LeaveOutOfSaves(uint32_t va);

}  // namespace mem

namespace kernel {

struct ObjectsSnapshot;
std::shared_ptr<const ObjectsSnapshot> TakeObjects();
void PutObjects(const ObjectsSnapshot& s);
std::vector<uint32_t> FileHandles();

// The game's other threads (Driving.xbe has some): held, each stands in a wait that neither ends nor takes anything.
// False, with none held, when they did not all reach the wait each mostly stands in within the time.
bool HoldThreads(uint32_t ms);
void ReleaseThreads();
struct ThreadsSnapshot;
std::shared_ptr<const ThreadsSnapshot> TakeThreads();  // of the held ones
// each held one goes on from the wait it stood in then; false when they are others, or stand elsewhere
bool PutThreads(const ThreadsSnapshot& s);
bool ThreadsMatch(const ThreadsSnapshot& s);
struct ObjectCounts {
    size_t handles, files, by_address, timers, dpcs;
};
ObjectCounts CountObjects();

}  // namespace kernel

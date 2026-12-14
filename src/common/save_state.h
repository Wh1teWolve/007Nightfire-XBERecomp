#pragma once
#include "xdk/hle.h"

// Quick save and load: the whole machine as it stands between two frames, kept in memory while the game runs.
// A mission's own checkpoint (src/driving/checkpoints.cpp) is another such state beside the player's.
namespace game {

void RequestSave();  // at the end of the frame, from any thread
void RequestLoad();
void RequestCheckpoint();
void RequestLastCheckpoint();
bool HasCheckpoint();
void DropCheckpoint();  // on the game's main thread, as StateFrame
uint32_t CheckpointsTaken();   // counts up at each
uint32_t CheckpointsLoaded();  // the same
bool CanSave();      // a mission is being played
const char* StateNotice();  // how the last request went, in English, for a moment after it; null otherwise
// the game's main thread, at the end of a frame
void StateFrame(X86Context& ctx, bool can_save, bool can_load);

}  // namespace game

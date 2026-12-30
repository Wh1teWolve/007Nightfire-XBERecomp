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
void RequestCheckpointsPage();  // the pause menu's, by its key, from any thread; the same key closes it (src/game/options_menu.cpp)
bool CanSave();      // a mission is being played
const char* StateNotice();  // how the last request went, in English, for a moment after it; null otherwise
// the game's main thread, at the end of a frame
// place: the mission being played, for a quick save to be told from one of another
void StateFrame(X86Context& ctx, bool can_save, bool can_load, uint32_t place = 0);
bool HasQuickSave(uint32_t place);  // the game's main thread, as StateFrame

}  // namespace game

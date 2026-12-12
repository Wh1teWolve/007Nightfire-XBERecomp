#pragma once
#include "xdk/hle.h"

// Quick save and load: the whole machine as it stands between two frames, kept in memory while the game runs.
namespace game {

void RequestSave();  // at the end of the frame, from any thread
void RequestLoad();
bool CanSave();      // a mission is being played
const char* StateNotice();  // how the last request went, in English, for a moment after it; null otherwise
// the game's main thread, at the end of a frame
void StateFrame(X86Context& ctx, bool can_save, bool can_load);

}  // namespace game

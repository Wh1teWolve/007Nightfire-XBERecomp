#pragma once
#include <filesystem>

// The first start's setup: it asks for the games and what to make from them, and has tools\setup\setup.py of the release
// make it. Only where the release's tools are beside the exe, and only before default.xbe first runs.
namespace setup {

// the player has no game in assets yet: asks where it is and copies it there; false when they leave
bool AskForGame();
// asks what to make, unless that was answered before; --setup on the command line asks again
void Ask();
// makes what was asked for, or what an earlier start left, behind a progress window; false when the player leaves
bool Make();

}  // namespace setup

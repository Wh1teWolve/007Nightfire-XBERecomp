#pragma once
#include <cstdint>
#include <functional>

// The first start's setup: it asks for the games and what to make from them, and has tools\setup\setup.py of the release
// make it. Only where the release's tools are beside the exe, and only before default.xbe first runs.
namespace setup {

// starts to look for a newer release, unless the player turned that off
void LookForUpdate();
// offers the newer one, if there is; false when the player goes to download it
bool OfferUpdate();

// the player has no game in assets yet: asks where it is and copies it there; false when they leave
bool AskForGame();
// asks what to make, unless that was answered before; --setup on the command line asks again
void Ask();
// makes what was asked for, or what an earlier start left, behind a progress window; false when the player leaves. It
// offers to delete the compiler, as it does when the game's code was just compiled and there is nothing to make.
bool Make(bool compiled, uint64_t compiler_bytes, const std::function<void()>& delete_compiler);

}  // namespace setup

#pragma once
#include <filesystem>
#include <string>

// Changes to the game's code too deep for a hook, made in the C++ it was translated to before that is compiled: by
// tools/patch_code in a build, and by app/game_code.cpp on the player's PC.
namespace code_patches {

bool Has(const std::string& xbe);  // whether there are any for it
// Copies what xbe_recomp wrote for the xbe, changed, over the files that differ; from may be to. False, with why, when
// the code is not as the changes expect it.
bool Apply(const std::string& xbe, const std::filesystem::path& from, const std::filesystem::path& to, std::string& why);

}  // namespace code_patches

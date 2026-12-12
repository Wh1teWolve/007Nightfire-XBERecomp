#pragma once
#include <filesystem>

// the files a player adds: the menu font, the icon, textures, the PC version's maps and characters and so on. They go in
// the resources folder beside nightfire.exe or in any folder above it, as the game's own go in assets
namespace game {
// where one of them is, or would be; what older versions kept beside the exe itself is still found there
std::filesystem::path Resource(const std::filesystem::path& name);
}  // namespace game

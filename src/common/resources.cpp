#include "common/resources.h"

#include <system_error>

#include "app/app.h"

namespace game {
namespace {

std::filesystem::path FindFolder() {
    std::filesystem::path dir = app::ExeDir();
    std::error_code ec;
    constexpr int kUp = 6;  // as for assets (app/game_files.cpp)
    for (int i = 0; i < kUp; i++) {
        if (std::filesystem::is_directory(dir / "resources", ec)) return dir / "resources";
        if (!dir.has_parent_path() || dir.parent_path() == dir) break;
        dir = dir.parent_path();
    }
    return {};
}

}  // namespace

std::filesystem::path Resource(const std::filesystem::path& name) {
    static const std::filesystem::path folder = FindFolder();
    std::filesystem::path own = folder / name, old = app::ExeDir() / name;
    std::error_code ec;
    if (folder.empty()) return old;
    return std::filesystem::exists(own, ec) || !std::filesystem::exists(old, ec) ? own : old;
}

}  // namespace game

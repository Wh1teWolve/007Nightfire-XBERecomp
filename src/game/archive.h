#pragma once
#include <cstdint>
#include <functional>
#include <string>

#include "xdk/hle.h"

// The game's files: each is in one of the archives filesys.dNN, most in chunks packed one by one that make 1 MB each.
namespace game {

struct ArchiveFile {
    std::string archive;
    uint32_t offset = 0;
};

bool FindInArchives(const char* name, ArchiveFile& file);

// the file's chunks unpacked in turn with the game's own code, those that wanted is true for: each goes to take, which
// answers whether to stop; false when none did, or the file can't be read
bool UnpackChunks(X86Context& ctx, const ArchiveFile& file, const std::function<bool(uint32_t index)>& wanted,
                  const std::function<bool(uint32_t data, uint32_t size)>& take);

}  // namespace game

#include "game/archive.h"

#include <filesystem>
#include <fstream>
#include <string_view>

#include "kernel/disc.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kUnpack = 0xD4BC0;  // cdecl (to, chunk): 0 when it cannot
constexpr uint32_t kIndex = 0x2C4528;    // of the archives, its count of files at +0x18
constexpr uint32_t kEntries = 0x2C452C;  // sorted by the hash of the name they start with
constexpr uint32_t kEntryCount = 0x18;
constexpr uint32_t kEntrySize = 0x26;
constexpr uint32_t kEntryArchive = 0x1E;
constexpr uint32_t kEntryOffset = 0x22;

// a file's head: magic, count of chunks; a chunk's: magic, size packed with the head, size unpacked
constexpr uint32_t kFileMagic = 0x0443584B;
constexpr uint32_t kChunkMagic = 0x014C4445;
constexpr uint32_t kMaxChunk = 0x400000;

uint32_t Hash(std::string_view name) {  // CRC-32
    uint32_t crc = ~0u;
    for (char c : name) {
        crc ^= uint8_t(c);
        for (int i = 0; i < 8; i++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320 : 0);
    }
    return ~crc;
}

bool Read(const std::string& path, uint64_t at, void* out, uint32_t size) {
    if (const kernel::Disc* disc = kernel::MountedDisc()) {
        const kernel::Disc::Entry* file = disc->Find(path);
        return file && disc->Read(*file, at, out, size) == size;
    }
    std::ifstream in(std::filesystem::path(kernel::ResolvePath("D:\\" + path, 0)), std::ios::binary);
    return in.seekg(std::streamoff(at)) && in.read(static_cast<char*>(out), size);
}

}  // namespace

bool game::FindInArchives(const char* name, ArchiveFile& file) {
    uint32_t index = R32(kIndex), entries = R32(kEntries), hash = Hash(name);
    if (!index || !entries) return false;
    for (uint32_t i = 0; i < R32(index + kEntryCount); i++) {
        uint32_t entry = entries + i * kEntrySize;
        if (R32(entry) != hash) continue;
        uint32_t archive = R32(entry + kEntryArchive);
        file.archive = std::string("eurocom\\filesys.d") + char('0' + archive / 10 % 10) + char('0' + archive % 10);
        file.offset = R32(entry + kEntryOffset);
        return true;
    }
    return false;
}

bool game::UnpackChunks(X86Context& ctx, const ArchiveFile& file, const std::function<bool(uint32_t)>& wanted,
                        const std::function<bool(uint32_t, uint32_t)>& take) {
    constexpr uint32_t kSlack = 64;  // the unpacker reads ahead
    uint32_t head[3];
    if (!Read(file.archive, file.offset, head, 8) || head[0] != kFileMagic) return false;
    uint32_t chunks = head[1];
    uint64_t at = uint64_t(file.offset) + 8;
    for (uint32_t i = 0; i < chunks; i++) {
        if (!Read(file.archive, at, head, sizeof head)) return false;
        uint32_t packed = head[1], size = head[2];
        if (head[0] != kChunkMagic || packed > kMaxChunk || size > kMaxChunk) return false;
        if (wanted(i)) {
            uint32_t from = mem::AllocSystem(packed + kSlack), to = mem::AllocSystem(size + kSlack);
            bool stop = from && to && Read(file.archive, at, &G<uint8_t>(from), packed) &&
                        kernel::CallGuest(ctx, kUnpack, {to, from}) && take(to, size);
            if (from) mem::FreeSystem(from);
            if (to) mem::FreeSystem(to);
            if (stop) return true;
        }
        at += packed;
    }
    return false;
}

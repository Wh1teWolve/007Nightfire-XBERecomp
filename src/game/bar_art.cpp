// The line's three textures are only in the multiplayer levels' files, so single player never has them. Such a file is
// in one of the archives filesys.dNN, in chunks packed one by one that make 1 MB each: the one chunk they are in is
// read and unpacked with the game's own code.
#include "game/bar_art.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "core/log.h"
#include "game/blood_texture.h"
#include "kernel/disc.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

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

// what each multiplayer level's file is named after, those with the textures in the likely chunk first
constexpr const char* kLevels[] = {"07000023.bin", "07000027.bin", "07000028.bin", "0700004b.bin"};
constexpr uint32_t kLikelyChunk = 15;

// a file's head: magic, count of chunks; a chunk's: magic, size packed with the head, size unpacked
constexpr uint32_t kFileMagic = 0x0443584B;
constexpr uint32_t kChunkMagic = 0x014C4445;
constexpr uint32_t kMaxChunk = 0x400000;

// a texture in a level: magic, hash, flags, width, height, count of levels, and its texels from +0x58
constexpr uint32_t kTextureMagic = 0x0654584B;
constexpr uint32_t kHashes[] = {0x03000170, 0x03000171, 0x03000172};  // by BarPart
constexpr uint32_t kTexels = 0x58;
constexpr uint32_t kMipLevels = 4;
constexpr uint32_t kTexelBytes = 2048 + 512 + 128 + 32;  // 4x4 blocks of 16 bytes

uint32_t g_textures[std::size(kHashes)];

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

struct File {
    std::string archive;
    uint32_t offset = 0;
};

bool Find(const char* name, File& file) {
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

// the textures within a chunk unpacked, all of them or none
bool Take(uint32_t data, uint32_t size) {
    const uint8_t* bytes = &G<uint8_t>(data);
    uint32_t found[std::size(kHashes)] = {};
    for (uint32_t at = 0; at + kTexels + kTexelBytes <= size; at += 4) {
        uint32_t head[6];
        std::memcpy(head, bytes + at, sizeof head);
        if (head[0] != kTextureMagic || head[3] != game::kBarArtWidth || head[4] != game::kBarArtHeight) continue;
        for (size_t i = 0; i < std::size(kHashes); i++) {
            if (head[1] == kHashes[i] && head[5] == kMipLevels) found[i] = data + at + kTexels;
        }
    }
    if (std::ranges::find(found, 0u) != std::end(found)) return false;
    uint32_t made[std::size(kHashes)];
    for (size_t i = 0; i < std::size(kHashes); i++) {
        made[i] = game::MakeDxt5Texture(game::kBarArtWidth, game::kBarArtHeight, kMipLevels, &G<uint8_t>(found[i]),
                                        kTexelBytes);
        if (!made[i]) return false;
    }
    std::ranges::copy(made, g_textures);
    return true;
}

// of a level's file, the likely chunk or, with all, every one
bool Search(X86Context& ctx, const File& file, bool all) {
    constexpr uint32_t kSlack = 64;  // the unpacker reads ahead
    uint32_t head[3];
    if (!Read(file.archive, file.offset, head, 8) || head[0] != kFileMagic) return false;
    uint32_t chunks = head[1];
    uint64_t at = uint64_t(file.offset) + 8;
    for (uint32_t i = 0; i < chunks; i++) {
        if (!Read(file.archive, at, head, sizeof head)) return false;
        uint32_t packed = head[1], size = head[2];
        if (head[0] != kChunkMagic || packed > kMaxChunk || size > kMaxChunk) return false;
        if (all || i == kLikelyChunk) {
            uint32_t from = mem::AllocSystem(packed + kSlack), to = mem::AllocSystem(size + kSlack);
            bool found = from && to && Read(file.archive, at, &G<uint8_t>(from), packed) &&
                         kernel::CallGuest(ctx, kUnpack, {to, from}) && Take(to, size);
            if (from) mem::FreeSystem(from);
            if (to) mem::FreeSystem(to);
            if (found) return true;
        }
        at += packed;
    }
    return false;
}

bool Load(X86Context& ctx) {
    for (bool all : {false, true}) {
        for (const char* level : kLevels) {
            File file;
            if (Find(level, file) && Search(ctx, file, all)) return true;
        }
    }
    LOGW("health bar: the multiplayer's art is not in the game's files, so the wheel stays");
    return false;
}

}  // namespace

bool game::LoadBarArt(X86Context& ctx) {
    static const bool loaded = Load(ctx);
    return loaded;
}

uint32_t game::BarTexture(BarPart part) { return g_textures[size_t(part)]; }

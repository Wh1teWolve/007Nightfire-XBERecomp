// The line's three textures are only in the multiplayer levels' files, so single player never has them: the one chunk of
// such a file they are in is read and unpacked.
#include "common/save_keep.h"
#include "game/bar_art.h"

#include <algorithm>
#include <cstring>

#include "core/log.h"
#include "game/archive.h"
#include "game/blood_texture.h"
#include "xdk/hle.h"

namespace {

using kernel::G;

// what each multiplayer level's file is named after, those with the textures in the likely chunk first
constexpr const char* kLevels[] = {"07000023.bin", "07000027.bin", "07000028.bin", "0700004b.bin"};
constexpr uint32_t kLikelyChunk = 15;

// a texture in a level: magic, hash, flags, width, height, count of levels, and its texels from +0x58
constexpr uint32_t kTextureMagic = 0x0654584B;
constexpr uint32_t kHashes[] = {0x03000170, 0x03000171, 0x03000172};  // by BarPart
constexpr uint32_t kTexels = 0x58;
constexpr uint32_t kMipLevels = 4;
constexpr uint32_t kTexelBytes = 2048 + 512 + 128 + 32;  // 4x4 blocks of 16 bytes

uint32_t g_textures[std::size(kHashes)];
save::Keep g_keep{g_textures};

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
bool Search(X86Context& ctx, const game::ArchiveFile& file, bool all) {
    return game::UnpackChunks(ctx, file, [all](uint32_t i) { return all || i == kLikelyChunk; }, Take);
}

bool Load(X86Context& ctx) {
    for (bool all : {false, true}) {
        for (const char* level : kLevels) {
            game::ArchiveFile file;
            if (game::FindInArchives(level, file) && Search(ctx, file, all)) return true;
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

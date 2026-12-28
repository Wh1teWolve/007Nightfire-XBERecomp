#include "game/drawn_texture.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <utility>

#include "game/blood_texture.h"
#include "gpu/texture.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using game::FoundTexture;
using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kRecordMagic = 0x0654584B;  // "KXT" 6
constexpr uint32_t kRecordPictures = 0x24;
constexpr uint32_t kRecordName = 0x34;
constexpr uint32_t kNameSize = 0x20;
constexpr uint32_t kRecordTexture = 0x54;    // the numbers of its pictures' D3D textures
constexpr uint32_t kD3DTextures = 0x2CC400;  // by number, 0x24 apart: a D3DTexture
constexpr uint32_t kD3DTextureSize = 0x24;
constexpr uint32_t kD3DTextureCount = 0x800;
constexpr uint32_t kTextureData = 4, kTextureFormat = 12;  // in a D3DTexture

uint32_t g_frame = 100;
uint32_t g_seen[kD3DTextureCount];  // the frame each was last drawn with

uint32_t Number(const FoundTexture& f, uint32_t picture) { return R32(f.record + kRecordTexture + picture * 4); }
uint32_t Texture(const FoundTexture& f, uint32_t picture) { return R32(kD3DTextures + Number(f, picture) * kD3DTextureSize); }

}  // namespace

bool game::TextureNamed(uint32_t record, const char* name) {
    return record && R32(record) == kRecordMagic && !std::strncmp(&G<char>(record + kRecordName), name, kNameSize);
}

std::string_view game::TextureName(uint32_t record) {
    if (record < mem::kContiguousBase || !mem::IsCommitted(record) || R32(record) != kRecordMagic) return {};
    const char* name = &G<char>(record + kRecordName);
    return {name, strnlen(name, kNameSize)};
}

uint32_t game::TextureOf(const FoundTexture& f, uint32_t picture) { return picture < f.count ? Texture(f, picture) : 0; }

bool game::StillThere(const FoundTexture& f, const char* name) {
    if (!f.record || !mem::IsCommitted(f.record) || !TextureNamed(f.record, name)) return false;
    for (uint32_t i = 0; i < f.count; i++) {
        if (!Texture(f, i)) return false;
    }
    return true;
}

bool game::FindTexture(FoundTexture& f, const char* name) {
    if (StillThere(f, name)) return true;
    f = {};
    for (uint32_t r = 0; r < kTextureRecordCount; r++) {
        uint32_t record = R32(kTextureRecords + r * 4);
        if (record < mem::kContiguousBase || !mem::IsCommitted(record) || !TextureNamed(record, name)) continue;
        f.record = record;
        f.count = std::clamp(R32(record + kRecordPictures), 1u, FoundTexture::kMost);
        if (StillThere(f, name)) return true;
        f = {};
    }
    return false;
}

std::unordered_set<uint32_t> game::TexturesNamed(const char* start) {
    std::unordered_set<uint32_t> found;
    const size_t length = std::strlen(start);
    for (uint32_t r = 0; r < kTextureRecordCount; r++) {
        uint32_t record = R32(kTextureRecords + r * 4);
        if (record < mem::kContiguousBase || !mem::IsCommitted(record) || R32(record) != kRecordMagic) continue;
        if (std::strncmp(&G<char>(record + kRecordName), start, length)) continue;
        FoundTexture f{.record = record, .count = std::clamp(R32(record + kRecordPictures), 1u, FoundTexture::kMost)};
        for (uint32_t i = 0; i < f.count; i++) found.insert(Texture(f, i));
    }
    found.erase(0);
    return found;
}

bool game::MakePixels(OwnPixels& o, uint32_t width, uint32_t height) {
    constexpr uint32_t kA8R8G8B8 = 0x06, kTwoDimensions = 0x29, kPage = 0x1000;
    if (o.data) return true;
    uint32_t bytes = 0, levels = uint32_t(std::bit_width(std::max(width, height)));
    for (uint32_t l = 0; l < levels; l++) bytes += std::max(width >> l, 1u) * std::max(height >> l, 1u) * 4;
    o.data = mem::AllocSystem(bytes, kPage);
    if (!o.data) return false;
    std::memset(&G<uint8_t>(o.data), 0, bytes);
    o.bytes = bytes;
    o.format = kA8R8G8B8 << 8 | kTwoDimensions | levels << 16 | uint32_t(std::countr_zero(width)) << 20 | uint32_t(std::countr_zero(height)) << 24;
    return true;
}

void game::PutPixels(const OwnPixels& o, const FoundTexture& f, const std::vector<uint32_t>& texels) {
    std::memcpy(&G<uint8_t>(o.data), texels.data(), std::min<size_t>(o.bytes, texels.size() * 4));
    for (uint32_t i = 0; i < f.count; i++) gpu::MarkDirty(Texture(f, i));
}

void game::PointTexture(FoundTexture& f, const OwnPixels& o, bool ours) {
    uint32_t data = mem::PhysicalFromVirtual(o.data);
    for (uint32_t i = 0; i < f.count; i++) {
        uint32_t texture = Texture(f, i);
        bool now = R32(texture + kTextureData) == data;
        if (now == ours) continue;
        if (ours) f.own[i] = {R32(texture + kTextureData), R32(texture + kTextureFormat)};
        if (!f.own[i].data) continue;
        W32(texture + kTextureData, ours ? data : f.own[i].data);
        W32(texture + kTextureFormat, ours ? o.format : f.own[i].format);
        gpu::MarkDirty(texture);
    }
}

namespace {

game::paint::Image Half(const game::paint::Image& in) {
    game::paint::Image out{std::max(in.width / 2, 1u), std::max(in.height / 2, 1u), {}};
    out.px.resize(size_t(out.width) * out.height);
    for (uint32_t y = 0; y < out.height; y++) {
        for (uint32_t x = 0; x < out.width; x++) {
            uint32_t sum[4] = {};
            for (uint32_t i = 0; i < 4; i++) {
                uint32_t p = in.px[size_t(std::min(y * 2 + i / 2, in.height - 1)) * in.width + std::min(x * 2 + i % 2, in.width - 1)];
                for (int c = 0; c < 4; c++) sum[c] += p >> (c * 8) & 0xFF;
            }
            uint32_t& p = out.px[size_t(y) * out.width + x];
            for (int c = 0; c < 4; c++) p |= (sum[c] + 2) / 4 << (c * 8);
        }
    }
    return out;
}

}  // namespace

std::vector<uint32_t> game::Texels(paint::Image image) {
    std::vector<uint32_t> out, across;
    for (;;) {
        size_t at = out.size();
        out.resize(at + image.px.size());
        across.resize(image.width);
        for (uint32_t x = 0; x < image.width; x++) across[x] = Swizzled(x, 0, image.width, image.height);
        for (uint32_t y = 0; y < image.height; y++) {
            uint32_t down = Swizzled(0, y, image.width, image.height);
            for (uint32_t x = 0; x < image.width; x++) out[at + (across[x] | down)] = image.px[size_t(y) * image.width + x];
        }
        if (image.width == 1 && image.height == 1) return out;
        image = Half(image);
    }
}

void game::SeeTexture(uint32_t number) {
    if (number < kD3DTextureCount) g_seen[number] = g_frame;
}

bool game::TextureSeen(const FoundTexture& f) {
    constexpr uint32_t kLately = 6;  // frames
    for (uint32_t i = 0; i < f.count; i++) {
        uint32_t number = Number(f, i);
        if (number < kD3DTextureCount && g_frame - g_seen[number] < kLately) return true;
    }
    return false;
}

void game::CountTextureFrame() { g_frame++; }

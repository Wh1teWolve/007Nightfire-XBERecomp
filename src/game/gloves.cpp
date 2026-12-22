// Black gloves on the first-person arms of those who wear them: see gloves.h
#include "game/gloves.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <string_view>
#include <vector>

#include "game/mission_bodies.h"
#include "game/pc_guns.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kMeshes = 0x2A0E68, kTextures = 0x2ABE80, kTableSize = 0x800;
constexpr uint32_t kMeshName = 0x2C, kMeshGroups = 0x54;  // a group's first half word: its picture's place in the table
constexpr uint32_t kWidth = 0x0C, kHeight = 0x10, kName = 0x34, kNumber = 0x54;
constexpr uint32_t kD3DTextures = 0x2CC400, kD3DTextureSize = 0x24;

// the multiplayer characters with black gloves, by number: Kiko, Ninja, Xenia. The commandos' and the Black Ops'
// gloves leave the fingers bare, as their arms are
constexpr int kGloved[] = {0x03, 0x0B, 0x15};

uint16_t Leather(uint16_t colour, float middle) {
    const float r = float(colour >> 11) / 31, g = float(colour >> 5 & 63) / 63, b = float(colour & 31) / 31;
    const float light = (0.3f * r + 0.59f * g + 0.11f * b) / middle;
    const float v = std::min(0.15f * std::pow(light, 2.2f) + 0.014f, 0.5f);
    auto part = [](float x, float most) { return uint16_t(std::clamp(x * most + 0.5f, 0.0f, most)); };
    return uint16_t(part(v * 0.95f, 31) << 11 | part(v, 63) << 5 | part(v * 1.12f, 31));
}

// the picture (DXT1) with its skin made leather: only each block's two colours change
std::vector<uint8_t> Gloved(const uint8_t* from, uint32_t width, uint32_t height) {
    const size_t blocks = size_t(width / 4) * (height / 4);
    std::vector<uint8_t> out(from, from + blocks * 8);
    double sum = 0;
    for (size_t i = 0; i < blocks; i++) {
        uint16_t c[2];
        std::memcpy(c, &out[i * 8], 4);
        for (uint16_t k : c) sum += 0.3 * (k >> 11) / 31 + 0.59 * (k >> 5 & 63) / 63 + 0.11 * (k & 31) / 31;
    }
    const float middle = std::max(float(sum / double(blocks * 2)), 0.02f);
    for (size_t i = 0; i < blocks; i++) {
        uint16_t c[2];
        uint32_t which;
        std::memcpy(c, &out[i * 8], 4);
        std::memcpy(&which, &out[i * 8 + 4], 4);
        const bool four = c[0] > c[1];
        for (uint16_t& k : c) k = Leather(k, middle);
        if (four && c[0] < c[1]) std::swap(c[0], c[1]), which ^= 0x55555555;  // the order says how many colours there are
        if (c[0] == c[1]) which = 0;
        std::memcpy(&out[i * 8], c, 4);
        std::memcpy(&out[i * 8 + 4], &which, 4);
    }
    return out;
}

}  // namespace

game::Gloves::Gloves(X86Context& ctx, uint32_t mesh) {
    if (std::ranges::find(kGloved, FirstPersonCharacter()) == std::end(kGloved)) return;
    const uint32_t record = mesh && mesh < kTableSize ? R32(kMeshes + mesh * 4) : 0;
    if (!record || std::string_view(&G<char>(record + kMeshName), 11) != "Bond_hands_") return;
    const uint32_t groups = R32(record + kMeshGroups), slot = groups ? G<uint16_t>(groups) : 0;
    const uint32_t picture = slot && slot < kTableSize ? R32(kTextures + slot * 4) : 0;
    if (!picture || picture == 0xFFFFFFFF || std::string_view(&G<char>(picture + kName), 8) != "Mp_arms_") return;
    const uint32_t width = R32(picture + kWidth), height = R32(picture + kHeight);
    const uint32_t texture = R32(kD3DTextures + R32(picture + kNumber) * kD3DTextureSize);
    if (!texture || width < 4 || height < 4 || width > 1024 || height > 1024) return;
    std::vector<uint8_t> dxt = Gloved(&G<uint8_t>(mem::VirtualFromPhysical(R32(texture + 4))), width, height);
    // the smaller levels a picture here comes with: every other block of the one before
    size_t last = 0;
    const uint32_t least = std::min(width, height);
    for (uint32_t by = 2; least / by >= 4; by *= 2) {
        const uint32_t w = width / by / 4, h = height / by / 4;
        const size_t level = dxt.size();
        dxt.resize(level + size_t(w) * h * 8);
        for (uint32_t y = 0; y < h; y++)
            for (uint32_t x = 0; x < w; x++) std::memcpy(&dxt[level + (y * w + x) * 8], &dxt[last + (y * 2 * w * 2 + x * 2) * 8], 8);
        last = level;
    }
    const X86Context before = ctx;
    const uint32_t gloves = MakePictureSlot(ctx, width, height, dxt, picture);  // once: the same picture is found again
    ctx = before;
    if (!gloves || !R32(kTextures + gloves * 4)) return;
    at_ = kTextures + slot * 4;
    own_ = picture;
    W32(at_, R32(kTextures + gloves * 4));
}

game::Gloves::~Gloves() {
    if (at_) W32(at_, own_);
}

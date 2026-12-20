// The same grey snow is in several levels' files under three names, four pictures each with a black edge round them:
// ANIM1 on Atlantis's racks of monitors and in Paris (07000001, 07000002), ICE_StaticAnim in 07000014, ice_static
// (whiter) in the Phoenix building and Phoenix Fire (07000009, 0700000A, 07000012, 07000013). The renderer knows them
// by the D3D textures the game draws their pictures with.
#include "game/screen_static.h"

#include <chrono>
#include <cstdint>
#include <iterator>

#include "d3d/tv_static.h"
#include "game/drawn_texture.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kLevel = 0x1F658C;
constexpr const char* kNames[] = {"ANIM1", "ICE_StaticAnim", "ice_static"};
constexpr uint32_t kPictures = 4;  // each of them has; another texture of one of the names is not the snow

game::FoundTexture g_found[std::size(kNames)];

}  // namespace

void game::UpdateScreenStatic() {
    constexpr std::chrono::milliseconds kEach{400};  // the level's textures are looked for again so often
    static Clock::time_point next;
    static uint32_t level = 0;
    Clock::time_point now = Clock::now();
    bool look = now >= next || level != kernel::R32(kLevel);
    if (look) next = now + kEach, level = kernel::R32(kLevel);
    uint32_t textures[std::size(kNames) * kPictures], count = 0;
    for (size_t i = 0; i < std::size(kNames); i++) {
        FoundTexture& f = g_found[i];
        if (!StillThere(f, kNames[i])) f = {};
        if (!f.record && look) FindTexture(f, kNames[i]);
        if (f.count != kPictures) continue;
        for (uint32_t p = 0; p < kPictures; p++) {
            if (uint32_t texture = TextureOf(f, p)) textures[count++] = texture;
        }
    }
    gpu::tv::Show(textures, count);
}

// Draws the pause menu's dancer from the enlarged pictures of her film (common/dancer_film.h).
#include "game/pause_dancer.h"

#include <bit>
#include <vector>

#include "common/dancer_film.h"
#include "common/guest_call.h"
#include "common/options.h"
#include "common/save_keep.h"
#include "game/blood_texture.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kSprite = 0xE6790;  // cdecl (x, y, w, h, u, v, uw, vh, colour)
constexpr uint32_t kFlush = 0xE6030, kBlendNow = 0x2C6F90, kAdd = 1;
constexpr uint32_t kSetTexture = 0x103EB0;  // D3DDevice_SetTexture (stage, texture)
constexpr uint32_t kTextureSet = 0x2C6F84, kNone = 0xFFFFFFFF;  // the number of the texture last set
constexpr uint32_t kTextures = 0x2CC400, kTextureSize = 0x24, kMostTextures = 0x800, kSizes = 4;

uint32_t g_texture = 0;
save::Keep g_keep{g_texture};
std::vector<uint32_t> g_last;  // the film's picture the texture has

// the film's picture that is set, when it is hers
bool Film(std::vector<uint32_t>& out) {
    uint32_t number = R32(kTextureSet);
    if (number >= kMostTextures || R32(kBlendNow) != kAdd) return false;
    uint32_t entry = kTextures + number * kTextureSize, texture = R32(entry);
    if (!texture) return false;
    uint32_t w = G<uint16_t>(entry + kSizes), h = G<uint16_t>(entry + kSizes + 2);
    if (w != game::kFilmSide || h != game::kFilmSide) return false;
    return game::ReadFilm(texture, out);
}

}  // namespace

bool game::DrawDancer(X86Context& ctx) {
    static bool drawing = false;
    static std::vector<uint32_t> film;
    if (drawing || !Opt().sharp_art || !Film(film)) return false;
    if (!g_texture) {
        g_texture = MakeColourTexture(kSmoothSide, kSmoothSide);
        g_last.clear();
    }
    if (!g_texture) return false;
    if (film != g_last) {
        DrawSmooth(film, g_texture, FilmShape::kLight);
        g_last = film;
    }
    uint32_t args[9];
    for (uint32_t i = 0; i < 9; i++) args[i] = R32(ctx.esp + 4 + i * 4);
    // the film's places are in texels, and those of a texture like this one are shares of it
    for (uint32_t i = 4; i < 8; i++) args[i] = Bits(std::bit_cast<float>(args[i]) / kFilmSide);
    X86Context before = ctx;
    drawing = true;
    kernel::CallGuest(ctx, kFlush, {});
    kernel::CallGuest(ctx, kSetTexture, {0, g_texture});
    kernel::CallGuest(ctx, kSprite, args, 9);
    kernel::CallGuest(ctx, kFlush, {});
    kernel::W32(kTextureSet, kNone);
    drawing = false;
    ctx = before;
    kernel::Return(ctx, ctx.eax, 0);
    return true;
}

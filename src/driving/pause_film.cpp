#include <vector>

#include "common/dancer_film.h"
#include "common/options.h"
#include "driving/picture.h"
#include "xdk/hle.h"

// The pause and failure pages' silhouette film decodes into two 128x128 textures (0xD7770 builds each), which the
// console drew with point filtering, so it turned blocky once drawn above 640x480. They are filtered instead, and with
// SHARP TEXT AND HUD she is drawn from her film's enlarged pictures, as in the pause menu on foot.
namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kReference = 0x20;  // a film texture's reference, which has its sampler's settings
constexpr uint32_t kFilter = 0x14;     // D3DTEXF for both magnifying and minifying
constexpr uint32_t kLinear = 2;
constexpr uint32_t kPlaces = 0x90;     // its quad's four corners in the texture, x y and two more each, in texels
constexpr uint32_t kShared = 0x28;     // what a reference refers to: the D3DTexture

constexpr uint32_t kFilms = 0x23F398;  // the two
constexpr uint32_t kNow = 0x23F3A0;    // the one the film has just decoded into

// the picture to draw her by, 0 to leave her as she is
uint32_t Smooth(uint32_t film) {
    static std::vector<uint32_t> now, last;
    static driving::Picture made;
    uint32_t sheet = R32(film + kReference), shared = sheet ? R32(sheet + driving::kReferenceTo) : 0;
    uint32_t texture = shared ? R32(shared + kShared) : 0;
    if (!texture || !game::ReadFilm(texture, now)) return 0;
    if (!made.reference) {
        constexpr float kSide = game::kSmoothSide;
        made = driving::MakePicture(kSide, kSide, [](float, float) { return 0.0f; });
        if (!made.reference) return 0;
        last.clear();
    }
    if (now != last) {
        game::DrawSmooth(now, made.texture, game::FilmShape::kAlpha);
        last = now;
    }
    driving::ReferLike(made, sheet);
    return made.reference;
}

}  // namespace

// a film texture's constructor, thiscall
X86_EXTERN_FUNC(__imp__sub_000D7770);
X86_FUNC(sub_000D7770) {
    uint32_t texture = ctx.ecx;
    __imp__sub_000D7770(ctx, base);
    G<uint32_t>(R32(texture + kReference) + kFilter) = kLinear;
}

// the film's draw, cdecl (x, y), at once
X86_EXTERN_FUNC(__imp__sub_000D7690);
X86_FUNC(sub_000D7690) {
    uint32_t film = R32(kFilms + R32(kNow) * 4);
    uint32_t smooth = game::Opt().sharp_art ? Smooth(film) : 0;
    if (!smooth) return __imp__sub_000D7690(ctx, base);
    uint32_t sheet = R32(film + kReference);
    // the film's places are in texels, and those of a texture like this one are shares of it
    auto scale = [&](float by) {
        for (uint32_t i = 0; i < 4; i++) {
            float* place = &G<float>(film + kPlaces + i * 16);
            place[0] *= by, place[1] *= by;
        }
    };
    scale(1.0f / game::kFilmSide);
    W32(film + kReference, smooth);
    __imp__sub_000D7690(ctx, base);
    W32(film + kReference, sheet);
    scale(game::kFilmSide);
}

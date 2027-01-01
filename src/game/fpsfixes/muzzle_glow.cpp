#include <algorithm>
#include <unordered_map>

#include "common/save_keep.h"
#include "game/fpsfixes/step.h"
#include "game/pc_guns.h"
#include "xdk/hle.h"

// A shot sets its owner's muzzle glow count (+0x8C8, 0xB9FC0) and the player's update steps it down once a frame
// (0xAE552), the glow showing until 0. Past 60 fps it ran out between the gadgets' shots and flickered.
namespace {

using kernel::G;

constexpr uint32_t kGlowCount = 0x8C8;  // in the character's data

struct Glow {
    double due = 0.0;  // 60 fps frames since the count last stepped
    int16_t last = 0;  // the count as it was left
};
std::unordered_map<uint32_t, Glow> g_glows;  // character data -> its glow
save::Keep g_keep{g_glows};

}  // namespace

// at 0xAE552, in place of the count's step up to 0xAE568 (character data in esi)
bool GlowCount(X86Context& ctx, uint8_t*) {
    int16_t& count = G<int16_t>(ctx.esi + kGlowCount);
    Glow& glow = g_glows[ctx.esi];
    if (count > glow.last) {
        glow.due = 1.0;  // a shot: the console steps it in the shot's frame
    } else {
        glow.due += G<float>(game::kStepScale);
    }
    while (glow.due >= 1.0 && count > 0) {
        count--;
        glow.due -= 1.0;
    }
    glow.last = count;
    return true;
}

// The flash a player sees at their own gun, smaller for the guns it is too large on. At 0xB80A5, its scale just set
// (character data in esi, the weapon's record in edi).
void FlashSize(X86Context& ctx, uint8_t*) {
    constexpr uint32_t kFlash = 0x804, kScale = 0xC4, kRecords = 0x18CFA0, kRecordSize = 0x10C;
    constexpr uint32_t kSg552 = 0x16, kAimsGrenade = 0x1B;  // with the modes of both between them
    constexpr int kMinigun = 2, kColt = 11, kFamas = int(game::kFamas);  // of the PC's guns, which may have one of those records
    uint32_t flash = kernel::R32(ctx.esi + kFlash), weapon = (ctx.edi - kRecords) / kRecordSize;
    if (!flash) return;
    // how opaque it is comes by chance from between these two (0xB8167): the fainter ones let the edges of its flat flames show
    constexpr uint32_t kLeast = 0x51, kMost = 0x52;
    uint8_t& least = G<uint8_t>(ctx.edi + kLeast);
    least = std::max(least, uint8_t(G<uint8_t>(ctx.edi + kMost) * 9 / 10));
    int pc_gun = game::PcGunAt(weapon);
    bool rifle = pc_gun == kFamas || (pc_gun < 0 && weapon >= kSg552 && weapon <= kAimsGrenade);
    if (rifle) G<float>(flash + kScale) *= pc_gun != kFamas ? 0.88f : game::HasRetroLook(weapon) ? 0.36f : 0.5f;  // the FAMAS's muzzle is nearer the eyes
    if (pc_gun == kMinigun) G<float>(flash + kScale) *= 0.72f;
    if (pc_gun == 0) G<float>(flash + kScale) *= 0.42f;  // the P90's muzzle is right behind its sight: a whole one hid what was aimed at
    constexpr uint32_t kRecordFlash = 0x48, kCross = 0x2000291;
    if (game::IsRetroGun(pc_gun) && (pc_gun == kColt || kernel::R32(ctx.edi + kRecordFlash) == kCross)) G<float>(flash + kScale) *= game::PcGunFlash(size_t(pc_gun));
}

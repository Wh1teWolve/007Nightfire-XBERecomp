// The boxes the menus draw behind a question or a list are light grey glass, which the text is hard to read on. They are
// drawn as a dark golden brown panel instead.
#include <algorithm>
#include <cstdint>

#include "game/achievements_screen.h"
#include "game/bots_screen.h"
#include "game/cheats_screen.h"
#include "game/code_page.h"
#include "game/driving_start.h"
#include "game/lan_screen.h"
#include "game/match_music.h"
#include "game/panel_art.h"
#include "game/prompts.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R16;
using kernel::R32;

// a widget's style, one of a set's, and the pictures its box is drawn with, one for each of the style's parts
constexpr uint32_t kPictures = 0x08;
constexpr uint32_t kStyle = 0x14;     // u16
constexpr uint32_t kStyleSet = 0x16;  // u16
constexpr uint32_t kPictureCount = 0x6C;

// a picture
constexpr uint32_t kColour = 0x10;  // RGBA, 0x7F as the texture has it
constexpr uint32_t kRect = 0x24;    // int16_t x, y, then w, h at +8
constexpr uint32_t kFrom = 0x30;    // uint16_t left, top, width, height in its texture
constexpr uint32_t kDepth = 0x38;   // u8
constexpr uint8_t kHidden = 0xFF;
constexpr uint32_t kSetTexture = 0x6B670;  // (picture, id)
constexpr uint32_t kPlain = 0x7F7F7FFF;

struct Box {
    uint32_t set;
    uint32_t style;
};
constexpr Box kGreyBoxes[] = {{0x0E, 0}, {0x03, 3}};  // a question's, a list's

bool IsGrey(uint32_t widget) {
    uint32_t set = R16(widget + kStyleSet), style = R16(widget + kStyle);
    return std::ranges::any_of(kGreyBoxes, [&](const Box& box) { return box.set == set && box.style == style; });
}

// the first of the box's pictures shows the panel over all of them, and the rest are hidden
void ShowPanel(X86Context& ctx, uint32_t widget) {
    uint32_t pictures = R32(widget + kPictures), count = R32(widget + kPictureCount), first = 0;
    int left = INT16_MAX, top = INT16_MAX, right = INT16_MIN, bottom = INT16_MIN;
    if (!pictures) return;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t picture = R32(pictures + i * 4);
        if (!picture || G<uint8_t>(picture + kDepth) == kHidden) continue;
        if (!first) first = picture;
        const int16_t* rect = &G<int16_t>(picture + kRect);
        left = std::min<int>(left, rect[0]);
        top = std::min<int>(top, rect[1]);
        right = std::max<int>(right, rect[0] + rect[4]);
        bottom = std::max<int>(bottom, rect[1] + rect[5]);
    }
    if (!first || right <= left || bottom <= top) return;
    const game::KeyPicture* panel = game::BoxPanel(right - left, bottom - top);
    uint32_t id = game::PictureId(panel);
    if (!id) return;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t picture = R32(pictures + i * 4);
        if (picture && picture != first) G<uint8_t>(picture + kDepth) = kHidden;
    }
    kernel::CallGuest(ctx, kSetTexture, {first, id});
    kernel::W32(first + kColour, kPlain);
    int16_t* rect = &G<int16_t>(first + kRect);
    rect[0] = int16_t(left);
    rect[1] = int16_t(top);
    rect[4] = int16_t(right - left);
    rect[5] = int16_t(bottom - top);
    uint16_t* from = &G<uint16_t>(first + kFrom);
    from[0] = from[1] = 0;
    from[2] = uint16_t(panel->width);
    from[3] = uint16_t(panel->height);
}

}  // namespace

// a widget's box in its style, cdecl (widget, pictures, x, y, width, height). The lists of the achievements, the cheats,
// the games to join, the bots and a driving mission's start do without, the last three with their scrollbars', and a lock's
// page too; no pictures hides them
X86_EXTERN_FUNC(__imp__sub_00071E00);
X86_FUNC(sub_00071E00) {
    uint32_t widget = R32(ctx.esp + 4);
    if (game::AchievementsList(widget) || game::CheatsList(widget) || game::MusicList(widget) || game::BotsList(widget) || game::LanList(widget)) return kernel::Return(ctx, 0, 0);
    if (game::DrivingStartBox(widget) || game::CodePageBox(widget) || game::BotsListBar(widget) || game::LanListBar(widget)) kernel::W32(ctx.esp + 8, 0);
    __imp__sub_00071E00(ctx, base);
    if (widget && IsGrey(widget)) ShowPanel(ctx, widget);
}

#include "game/unlock_notice.h"

#include <algorithm>
#include <string>

#include "common/achievements.h"
#include "common/guest_call.h"
#include "common/translations.h"
#include "game/achievements_screen.h"
#include "game/frame_draw.h"
#include "game/menu_images.h"
#include "game/panel_art.h"
#include "kernel/memory.h"

namespace {

// (sound, volume of 100, delay, 0): heard the same wherever the player is
constexpr uint32_t kPlaySound = 0xCB940;
constexpr uint32_t kRewardSound = 0x14B;  // the longest of the pickups' stings, which only the levels load
constexpr uint32_t kMenuSound = 0x1DA;    // the menus' own of a choice made
constexpr uint32_t kLevel = 0x1F658C;
constexpr uint32_t kMenusLevel = 0x07000048;
constexpr float kFullVolume = 100;

constexpr float kSlide = 0.35f;  // seconds it takes to come and to go
constexpr float kTop = 14, kMargin = 14;
constexpr float kPicture = 52;
constexpr float kPictureX = 7, kPictureY = 6;  // in the panel
constexpr float kTextX = 66;
constexpr float kTextWidth = game::kNoticeWide - kTextX - 12;
constexpr uint32_t kHeading = 0x24100600;  // 0xRRGGBB00
constexpr uint32_t kTitle = 0xF0E0C000;
constexpr uint32_t kDetail = 0xC8A88000;

game::Unlock g_unlock;

float Smooth(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

}  // namespace

bool game::UnlockNoticeUp() { return UnlockToShow(g_unlock); }

void game::DrawUnlockNotice(X86Context& ctx) {
    const Unlock& u = g_unlock;
    if (u.fresh) {
        LoadMenuImages(ctx, {u.image, kRing});
        uint32_t sound = kernel::R32(kLevel) == kMenusLevel ? kMenuSound : kRewardSound;
        kernel::CallGuest(ctx, kPlaySound, {sound, Bits(kFullVolume), 0, 0});
    }
    float shown = Smooth(std::min(u.age, u.lasts - u.age) / kSlide);
    uint32_t alpha = uint32_t(shown * 255.0f);
    float x = frame::Width() - (kNoticeWide + kMargin) * shown, y = kTop;
    frame::Picture(ctx, NoticePanel(), x, y, kNoticeWide, kNoticeTall, shown);
    frame::Picture(ctx, AchievementImage(u.image), x + kPictureX, y + kPictureY, kPicture, kPicture, shown);
    std::string points = std::to_string(u.points) + " " + GameText("points");
    frame::Text(ctx, GameText("ACHIEVEMENT UNLOCKED"), x + kTextX, y + 14.5f, 10, kHeading | alpha, frame::kNoShadow,
                kTextWidth);
    frame::Text(ctx, u.title, x + kTextX, y + 35, 13, kTitle | alpha, frame::kNoShadow, kTextWidth);
    frame::Text(ctx, points, x + kTextX, y + 52, 10, kDetail | alpha, frame::kNoShadow, kTextWidth);
}

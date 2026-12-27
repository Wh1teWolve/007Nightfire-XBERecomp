#include "game/unlock_notice.h"

#include <algorithm>
#include <cmath>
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
// Driving.xbe's notice (src/driving/vehicle_hud.cpp), whose units are 1080 high
constexpr float kTop = 14, kMargin = 13.3f, kSide = 10.7f;
constexpr int kTall = 55;
constexpr float kPicture = 41, kPictureX = 9.8f;  // in the panel
constexpr float kTextX = kPictureX + kPicture + 7;
constexpr float kSmall = 9.5f, kLarge = 14;  // its letters
constexpr float kWidest = 300;               // of the title
constexpr uint32_t kCream = 0xF7D8AC00;      // 0xRRGGBB00, the HUD's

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
    const uint32_t bright = kCream | uint32_t(shown * 255.0f), quiet = kCream | uint32_t(shown * 204.0f);
    const std::string heading = GameText("ACHIEVEMENT UNLOCKED");
    const float text = std::max(frame::TextWidth(ctx, heading, kSmall), std::min(frame::TextWidth(ctx, u.title, kLarge), kWidest));
    const int wide = int(std::ceil(kTextX + text + kSide));
    float x = frame::Width() - (float(wide) + kMargin) * shown, y = kTop;
    frame::Picture(ctx, NoticePanel(wide, kTall), x, y, float(wide), kTall, shown);
    frame::Picture(ctx, AchievementImage(u.image), x + kPictureX, y + (kTall - kPicture) / 2, kPicture, kPicture, shown);
    std::string points = std::to_string(u.points) + " " + GameText("points");
    frame::Text(ctx, heading, x + kTextX, y + 13.5f, kSmall, quiet);
    frame::Text(ctx, u.title, x + kTextX, y + 31.5f, kLarge, bright, frame::kNoShadow, kWidest);
    frame::Text(ctx, points, x + kTextX, y + 47.5f, kSmall, quiet);
}

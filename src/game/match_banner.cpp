// The modes' line on the screen, in the letters of what is told as something is picked up (common/captions).
#include "game/match_banner.h"

#include "common/captions.h"
#include "common/guest_call.h"
#include "core/log.h"
#include "kernel/memory.h"

namespace {

float g_left = 0;  // seconds of the game's time, none below 0

}  // namespace

void game::HideMatchBanner() {
    g_left = 0;
    captions::HideBanner();
}

void game::ShowMatchBanner(const std::string& line, float seconds) {
    constexpr float kPauses = 600;  // the game's time hides it; this is for a level left meanwhile
    LOGR("match banner: %s", line.c_str());
    g_left = seconds;
    captions::Banner(line, seconds + kPauses);
}

void game::MatchBannerFrame() {
    constexpr uint32_t kStepTime = 0x17C104;
    if (g_left > 0 && (g_left -= kernel::G<float>(kStepTime)) <= 0) HideMatchBanner();
}

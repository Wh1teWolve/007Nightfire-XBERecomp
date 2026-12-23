// The modes' line on the screen: an item of the game's own message, higher up.
#include "game/match_banner.h"

#include <algorithm>
#include <cstring>

#include "common/guest_call.h"
#include "core/log.h"
#include "game/level_start.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMessage = 0x17E580, kDescriptorSize = 0x2C, kDescriptorY = 0x0E;
constexpr int16_t kBannerY = 140;
constexpr uint32_t kNewItem = 0xCEDF0, kFreeItem = 0xCECF0, kSetText = 0xCEBB0, kItemText = 0x18;
constexpr size_t kTextSize = 0x168;
constexpr uint32_t kStepTime = 0x17C104;

struct Banner {
    uint32_t item = 0, level = 0;
    float left = 0;
} g_banner;

}  // namespace

void game::HideMatchBanner(X86Context& ctx) {
    if (g_banner.item && g_banner.level == LevelStarts()) {
        const X86Context before = ctx;
        kernel::CallGuest(ctx, kFreeItem, {g_banner.item});
        ctx = before;
    }
    g_banner.item = 0;
}

void game::ShowMatchBanner(X86Context& ctx, const std::string& line, float seconds) {
    static const uint32_t descriptor = mem::AllocSystem(kDescriptorSize);
    HideMatchBanner(ctx);
    LOGR("match banner: %s", line.c_str());
    if (!descriptor) return;
    std::memcpy(kernel::HostPtr(descriptor), kernel::HostPtr(kMessage), kDescriptorSize);
    G<int16_t>(descriptor + kDescriptorY) = kBannerY;
    const X86Context before = ctx;
    g_banner = {kernel::CallGuest(ctx, kNewItem, {descriptor}), LevelStarts(), seconds};
    uint32_t text = g_banner.item ? R32(g_banner.item + kItemText) : 0;
    if (text) {
        size_t length = std::min(line.size(), kTextSize - 1);
        std::memcpy(kernel::HostPtr(text), line.data(), length);
        G<char>(text + uint32_t(length)) = 0;
        kernel::CallGuest(ctx, kSetText, {g_banner.item, text, 0});
    }
    ctx = before;
}

void game::MatchBannerFrame(X86Context& ctx) {
    if (g_banner.item && (g_banner.left -= G<float>(kStepTime)) <= 0) HideMatchBanner(ctx);
}

void game::ForgetMatchBanner() { g_banner.item = 0; }

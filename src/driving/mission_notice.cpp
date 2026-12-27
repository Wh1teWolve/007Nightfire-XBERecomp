// The driving missions' messages, drawn by the host (common/mission_notice.h) in place of the HUD's: it still times them
// and plays their sounds, with nothing drawn. A mission completed is left a little later, for the words to be read.
#include "common/mission_notice.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>
#include <string_view>

#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

// the HUD, thiscall in all of these
constexpr uint32_t kPaused = 0x2B0;     // byte
constexpr uint32_t kEndText = 0x310;    // a text's id
constexpr uint32_t kEndStep = 0x314;    // 0 while the mission is played
constexpr uint32_t kCompleted = 0x18576, kFailed = 0x18577;
constexpr uint32_t kLeft = 0x3B0;       // float, seconds of the message
constexpr uint32_t kText = 0x3B4, kKind = 0x3BC;
constexpr uint32_t kNew = 1, kDone = 2, kMissed = 3;

constexpr uint32_t kNewText = 0x1869E, kDoneText = 0x1869F, kMissedText = 0x18598;
constexpr uint32_t kCompleteText = 0x18592;  // the shorter of the game's two
constexpr uint32_t kTextOf = 0xE3AF0;        // cdecl (id)
constexpr size_t kMostText = 200;

constexpr uint32_t kEndLeft = 0x324;  // float, seconds before it goes on
constexpr uint32_t kFrame = 0x368;    // float, the frame's seconds
constexpr float kCompleteSeconds = 3.2f, kLongestFrame = 0.1f;

constexpr uint32_t kMissionName = 0x244084;
constexpr std::string_view kFirstParts[] = {"junglea_mis13a", "jungleb_mis13b"};  // of Island Infiltration's three

bool g_quiet = false;  // what the HUD draws goes nowhere
bool g_completed = false;
uint32_t g_shown_text = 0, g_shown_kind = 0;
uint32_t g_why = 0;  // the text of the objective that failed it, 0 for none

std::string TextOf(X86Context& ctx, uint32_t id) {
    X86Context before = ctx;
    uint32_t text = kernel::CallGuest(ctx, kTextOf, {id});
    ctx = before;
    return text ? std::string(&G<char>(text), strnlen(&G<char>(text), kMostText)) : std::string();
}

bool Whole() {
    std::string_view name(&G<char>(kMissionName), strnlen(&G<char>(kMissionName), 32));
    return std::ranges::find(kFirstParts, name) == std::end(kFirstParts);
}

void ShowObjective(X86Context& ctx, uint32_t hud) {
    uint32_t kind = R32(hud + kKind), text = R32(hud + kText);
    if (!(G<float>(hud + kLeft) > 0) || kind < kNew || kind > kMissed) kind = text = 0;
    if (kind == g_shown_kind && text == g_shown_text) return;
    g_shown_kind = kind, g_shown_text = text;
    if (!kind) return mission_notice::ObjectiveGoes();
    uint32_t header = kind == kNew ? kNewText : kind == kDone ? kDoneText : kMissedText;
    mission_notice::Objective(TextOf(ctx, header), kind == kNew ? TextOf(ctx, text) : std::string());
}

}  // namespace

// the objectives' messages
X86_EXTERN_FUNC(__imp__sub_000DFC30);
X86_FUNC(sub_000DFC30) {
    uint32_t hud = ctx.ecx;
    g_quiet = true;
    __imp__sub_000DFC30(ctx, base);
    g_quiet = false;
    if (!G<uint8_t>(hud + kPaused)) ShowObjective(ctx, hud);
}

// the mission's end
X86_EXTERN_FUNC(__imp__sub_000DF2E0);
X86_FUNC(sub_000DF2E0) {
    g_quiet = true;
    __imp__sub_000DF2E0(ctx, base);
    g_quiet = false;
}

// the mission is completed, (byte): the HUD's update then leaves it at once
X86_EXTERN_FUNC(__imp__sub_000DEE80);
X86_FUNC(sub_000DEE80) {
    uint32_t hud = ctx.ecx;
    if (g_completed) return kernel::Return(ctx, 0, 1);
    __imp__sub_000DEE80(ctx, base);
    if (!Whole()) return;
    g_completed = true;
    G<float>(hud + kEndLeft) = kCompleteSeconds;
}

// failed, (byte): not any more while it is told that it was completed
X86_EXTERN_FUNC(__imp__sub_000DEEE0);
X86_FUNC(sub_000DEEE0) {
    if (g_completed) return kernel::Return(ctx, 0, 1);
    // it drops the objective's own message, on show or waiting, which is what failed
    constexpr uint32_t kNextText = 0x3B8, kNextKind = 0x3C0;
    const uint32_t hud = ctx.ecx;
    g_why = R32(hud + kNextKind) == kMissed ? R32(hud + kNextText) : R32(hud + kKind) == kMissed ? R32(hud + kText) : 0;
    __imp__sub_000DEEE0(ctx, base);
}

// The 007 for a Bond Move, thiscall: it stood where an objective's box ends. Below that, as on foot.
X86_EXTERN_FUNC(__imp__sub_000DA540);
X86_FUNC(sub_000DA540) {
    constexpr uint32_t kMiddle = 0x19FF70;  // float, how far down, of kHigh
    constexpr float kHigh = 480, kLower = 163, kUnderBox = 48;
    const float middle = G<float>(kMiddle);
    G<float>(kMiddle) = std::max(kLower, mission_notice::Reaches() * kHigh + kUnderBox);
    __imp__sub_000DA540(ctx, base);
    G<float>(kMiddle) = middle;
}

// the HUD's update, each frame
X86_EXTERN_FUNC(__imp__sub_000E0140);
X86_FUNC(sub_000E0140) {
    uint32_t hud = ctx.ecx;
    static bool failed = false;
    bool ended = R32(hud + kEndStep) != 0, was_failed = failed, was_completed = g_completed;
    g_completed = g_completed && ended && R32(hud + kEndText) == kCompleted;
    failed = ended && R32(hud + kEndText) == kFailed;
    bool paused = G<uint8_t>(hud + kPaused);
    static bool page = false, left = false;  // the page to try again: there, and gone while the mission is not loaded again yet
    if (!failed) page = left = false;
    if (page && !paused) left = true;
    page = page || (failed && paused);
    if ((was_failed && !failed) || (was_completed && !g_completed) || left) mission_notice::Clear();
    if ((failed && !left) || g_completed) {
        const bool told = failed && g_why;
        mission_notice::End(g_completed, TextOf(ctx, g_completed ? kCompleteText : kFailed), told ? TextOf(ctx, g_why) : std::string());
    }
    if (g_completed) G<float>(hud + kEndLeft) = std::max(0.0f, G<float>(hud + kEndLeft) - std::clamp(G<float>(hud + kFrame), 0.0f, kLongestFrame));
    mission_notice::Raise(paused && failed);
    mission_notice::Cover(paused && !failed);
    __imp__sub_000E0140(ctx, base);
}

// what they draw with: a text in the HUD's colours, a plate, a picture
X86_EXTERN_FUNC(__imp__sub_000D98D0);
X86_FUNC(sub_000D98D0) {
    constexpr uint32_t kArguments = 7;
    if (g_quiet) return kernel::Return(ctx, 0, kArguments);
    __imp__sub_000D98D0(ctx, base);
}
X86_EXTERN_FUNC(__imp__sub_000D68C0);
X86_FUNC(sub_000D68C0) {
    constexpr uint32_t kArguments = 5;
    if (g_quiet) return kernel::Return(ctx, 0, kArguments);
    __imp__sub_000D68C0(ctx, base);
}
X86_EXTERN_FUNC(__imp__sub_000D6750);
X86_FUNC(sub_000D6750) {
    constexpr uint32_t kArguments = 2;
    if (g_quiet) return kernel::Return(ctx, 0, kArguments);
    __imp__sub_000D6750(ctx, base);
}

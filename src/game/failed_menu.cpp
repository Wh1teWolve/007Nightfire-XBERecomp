// The page after Bond dies (0x40000042): a replay and QUIT. Its handler (0x83E50) takes the data of the row pressed: 0 the
// part again with what Bond had at its start, 1 the mission from its first part, which the page has no row for, 2 out. Here
// it has the pause menu's choices by their names, and over them the quick save, when there is one of this mission.
#include <cstring>
#include <string>
#include <vector>

#include "common/save_state.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/checkpoints.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kListId = 0x100001A4;
constexpr uint32_t kSendToId = 0x72820;  // (player, id, message, a, b)
constexpr uint32_t kPressed = 0x4B, kOpened = 0x4C;
constexpr uint32_t kSelectedData = 0x35, kClearRows = 0x17, kAddRow = 0x10, kSelectRow = 0x1D, kRowHeight = 0x75;
constexpr uint32_t kColumnAlign = 0x59, kCentred = 3;
constexpr uint32_t kReplay = 0, kRestart = 1, kQuit = 2, kLoad = 3;  // the last is ours
constexpr uint32_t kMaxText = 128, kMostRows = 4;
constexpr uint32_t kHeights[kMostRows + 1] = {0, 200, 200, 150, 150};  // percent, by the rows

struct Choice {
    const char* text;
    uint32_t data;
};

uint32_t Send(X86Context& ctx, uint32_t player, uint32_t message, uint32_t a = 0, uint32_t b = 0) {
    return kernel::CallGuest(ctx, kSendToId, {player, kListId, message, a, b});
}

// the menus' choices are written with a space after each letter
std::string Spaced(const std::string& text) {
    std::string spaced;
    for (char c : text) spaced += spaced.empty() ? std::string(1, c) : std::string{' ', c};
    return spaced;
}

void Fill(X86Context& ctx, uint32_t player) {
    static const uint32_t texts = mem::AllocSystem(kMaxText * kMostRows);
    std::vector<Choice> choices;
    if (uint32_t mission = game::MissionPlayed(); mission && game::HasQuickSave(mission)) choices.push_back({"LOAD QUICK SAVE", kLoad});
    choices.push_back({"RESTART SECTION", kReplay});
    choices.push_back({"RESTART LEVEL", kRestart});
    choices.push_back({"QUIT", kQuit});
    Send(ctx, player, kClearRows);
    Send(ctx, player, kColumnAlign, 0, kCentred);
    for (size_t i = 0; i < choices.size(); i++) {
        std::string text = Spaced(game::GameText(choices[i].text)).substr(0, kMaxText - 1);
        uint32_t at = texts + uint32_t(i) * kMaxText;
        std::memcpy(kernel::HostPtr(at), text.c_str(), text.size() + 1);
        Send(ctx, player, kAddRow, at, choices[i].data);
    }
    Send(ctx, player, kRowHeight, kHeights[choices.size()]);
    Send(ctx, player, kSelectRow, 0);
}

}  // namespace

// cdecl (player, widget, id, message, a, b)
X86_EXTERN_FUNC(__imp__sub_00083E50);
X86_FUNC(sub_00083E50) {
    uint32_t player = R32(ctx.esp + 4), message = R32(ctx.esp + 16);
    if (message == kPressed && Send(ctx, player, kSelectedData) == kLoad) {
        LOGR("failed: the quick save");
        game::RequestLoad();  // at the frame's end; the page stays up if it can not be
        kernel::Return(ctx, 1, 0);
        return;
    }
    __imp__sub_00083E50(ctx, base);
    if (message != kOpened) return;
    const X86Context after = ctx;
    Fill(ctx, player);
    ctx = after;
}

// The end of a multiplayer match. The match's own steps (0xA2B80, each frame) write who won, then in one frame ask for
// the scoreboard's level, start its fade, turn every player's camera to the third person and pause them. The last step
// is held back here until a player presses A or ENTER: the cameras turn and the pause starts at once, as the game does
// it, with a line that says what to press.
#include "game/match_end.h"
#include "game/gun_game.h"
#include "game/lan_match.h"
#include "game/round_modes.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <string>

#include "common/guest_call.h"
#include "common/match_slots.h"
#include "common/save_keep.h"
#include "common/translations.h"
#include "core/log.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kHumans = 0x260044;  // how many play on the screen
constexpr uint32_t kStep = 0x262920;  // of the match
constexpr uint32_t kLeave = 4;        // the step that asks for the scoreboard
constexpr uint32_t kLevel = 0x1F658C;
constexpr uint32_t kMenuLevel = 0x7000048;  // the steps are not run in it
constexpr uint32_t kGameState = 0x6AA70;
constexpr uint32_t kPlaying = 2;

// the players' objects, as the game's last step goes through them
constexpr uint32_t kPlayers = match_slots::kObjects;
constexpr uint32_t kPlayerSize = match_slots::kSize;
constexpr uint32_t kPlayerCount = 4;
constexpr uint32_t kController = 0xBC;
constexpr uint32_t kSetCamera = 0xABEF0;  // cdecl (controller, camera)
constexpr uint32_t kThirdPerson = 1;
constexpr uint32_t kSetPaused = 0x6B020;  // cdecl (whether paused, player)

constexpr uint32_t kRead = 0x6C9A0;  // cdecl (player or -1 for all, action value, state bits)
constexpr uint32_t kAccept = 31;     // A; ENTER is added to it
constexpr uint32_t kPressed = 4;
constexpr auto kDeaf = std::chrono::milliseconds(1000);  // A may still be pressed from the fight

// the line: a 2D text made from a copy of the descriptor of the match's own message
constexpr uint32_t kMessage = 0x17E580;
constexpr uint32_t kDescriptorSize = 0x2C;
constexpr uint32_t kDescriptorY = 0x0E;
constexpr int16_t kLineY = 400;
constexpr int16_t kLineYOfFour = 370;  // the screen in four: over the ammunition of the third's
constexpr uint32_t kNewItem = 0xCEDF0;   // cdecl (descriptor)
constexpr uint32_t kFreeItem = 0xCECF0;  // cdecl (item)
constexpr uint32_t kSetText = 0xCEBB0;   // cdecl (item, text, 0)
constexpr uint32_t kItemText = 0x18;
constexpr size_t kTextSize = 0x168;  // of the text the game gives an item
constexpr char kLine[] = "Press ~A to continue";

bool g_waits = false;
Clock::time_point g_since;
uint32_t g_line = 0;
save::Keep g_keep{g_waits, g_since, g_line};

void EachPlayer(X86Context& ctx, bool paused) {
    for (uint32_t i = 0; i < kPlayerCount; i++) {
        uint32_t player = R32(kPlayers + i * kPlayerSize);
        if (!player) continue;
        if (paused) kernel::CallGuest(ctx, kSetCamera, {R32(player + kController), kThirdPerson});
        kernel::CallGuest(ctx, kSetPaused, {paused ? 1u : 0u, i});
    }
}

void ShowLine(X86Context& ctx) {
    static const uint32_t descriptor = mem::AllocSystem(kDescriptorSize);
    if (!descriptor) return;
    std::memcpy(kernel::HostPtr(descriptor), kernel::HostPtr(kMessage), kDescriptorSize);
    G<int16_t>(descriptor + kDescriptorY) = R32(kHumans) > 2 ? kLineYOfFour : kLineY;
    g_line = kernel::CallGuest(ctx, kNewItem, {descriptor});
    uint32_t text = g_line ? R32(g_line + kItemText) : 0;
    if (!text) return;
    std::string line = game::GameText(kLine);
    size_t length = std::min(line.size(), kTextSize - 1);
    std::memcpy(kernel::HostPtr(text), line.data(), length);
    G<char>(text + uint32_t(length)) = 0;
    kernel::CallGuest(ctx, kSetText, {g_line, text, 0});
}

// whether the match's last step is still to wait
bool Wait(X86Context& ctx) {
    if (!g_waits) {
        g_waits = true;
        g_since = Clock::now();
        g_line = 0;
        EachPlayer(ctx, true);
        LOGR("match end: waiting for a player");
        return true;
    }
    if (!game::LanHostBack()) {  // else the host takes everyone along
        if (Clock::now() - g_since < kDeaf) return true;
        if (!g_line) ShowLine(ctx);
        if (!(kernel::CallGuest(ctx, kRead, {0xFFFFFFFF, kAccept, kPressed}) & 0xFFFF)) return true;
    }
    if (g_line) kernel::CallGuest(ctx, kFreeItem, {g_line});
    g_line = 0;
    g_waits = false;
    EachPlayer(ctx, false);  // the steps stand still while all are paused; the last one pauses them again
    LOGR("match end: to the scoreboard");
    return false;
}

bool Leaving(X86Context& ctx) {
    return R32(kMultiplayer) && R32(kStep) == kLeave && R32(kLevel) != kMenuLevel &&
           kernel::CallGuest(ctx, kGameState, {}) == kPlaying;
}

}  // namespace

bool game::MatchEndWaits() { return g_waits; }

bool game::MatchEndCamera() { return R32(kMultiplayer) && R32(kStep) >= kLeave && R32(kLevel) != kMenuLevel; }

X86_EXTERN_FUNC(__imp__sub_000A2B80);
X86_FUNC(sub_000A2B80) {
    if (!Leaving(ctx)) {
        g_waits = false;
    } else if (Wait(ctx)) {
        kernel::Return(ctx, 0, 0);
        return;
    }
    {
        game::GunGameLimit points;
        game::RoundModeEnd end;
        __imp__sub_000A2B80(ctx, base);
    }
}

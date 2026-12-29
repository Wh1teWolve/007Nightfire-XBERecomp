// CHECKPOINTS in the pause menu. The game's checkpoints are the starts of a mission's parts: the parts table
// (0x17E180) gives each part's level, its mission's first level and its place in the mission. As a part's Bond is set
// up (0xBC9DF) his health, armour and weapons are kept (0xABDF0), and the death menu's first choice (0x83F4B, page
// 0x40000042) loads the part again keeping them: the level change (0xBDDF0) told to keep the inventory, then the kept
// state put back (0xAE700).
//
// LAST CHECKPOINT does what the death menu's first choice does, a part does what the pause menu's RESTART does
// (0x815BD) for that part's level, with the part's own starting weapons as the debug page's level load gives them.
// Both then close the pause as RESTART does.
#include <algorithm>
#include <string>
#include <vector>

#include "common/guest_call.h"
#include "core/log.h"
#include "game/bones.h"
#include "game/checkpoints.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

// the mission parts, as 0x9C630 reads them
constexpr uint32_t kParts = 0x17E180;
constexpr uint32_t kPartSize = 0x28;
constexpr uint32_t kPartCount = 0x3C0 / kPartSize;
constexpr uint32_t kPartLevel = 0x00;
constexpr uint32_t kPartMission = 0x04;  // the mission's first part's level
constexpr uint32_t kPartIndex = 0x08;

constexpr uint32_t kLevel = 0x1F658C;       // the level being played
constexpr uint32_t kMultiplayer = 0x260018;  // nonzero in a multiplayer game
constexpr uint32_t kGameState = 0x6AA70;
constexpr uint32_t kPlayer1 = 0x1F6654;  // player 1's character, null outside a level
constexpr uint32_t kCharacterData = 0xBC;
constexpr uint32_t kObjectType = 0xDB;  // byte
constexpr uint8_t kLivingPlayer = 3;

// what the pause menu's RESTART and the death menu's choices set and call
constexpr uint32_t kRetrying = 0x1F65D1;  // byte, a level's start sets it, both menus clear it
constexpr uint32_t kAborted = 0x1F65A4;
constexpr uint32_t kCloseThePause = 0x25FB10;  // byte, the menu record handler (0x92C30) takes it
constexpr uint32_t kChangeLevel = 0xBDDF0;  // cdecl (level, keep the inventory, no intro)
constexpr uint32_t kRestoreInventory = 0xAE700;  // cdecl (inventory, 1), when the change keeps it
constexpr uint32_t kStopMusic = 0xC5030;    // cdecl (1)
constexpr uint32_t kQueueState = 0x6ABF0;   // cdecl (state, fade time, alpha)
constexpr uint32_t kFadeOut = 7;
constexpr float kFadeTime = 80.0f;
constexpr uint32_t kOpaque = 0xFF;
constexpr uint32_t kCloseMenus = 0x942B0;  // cdecl (player)

constexpr char kLastCheckpoint[] = "LAST CHECKPOINT";
constexpr char kPart[] = "PART ";
constexpr char kCurrent[] = "CURRENT";

struct Part {
    uint32_t level;
    uint32_t index;
};

// the levels of the mission the level is part of, in order; none when it is in no mission
std::vector<Part> MissionParts(uint32_t level) {
    uint32_t mission = 0;
    for (uint32_t i = 0; i < kPartCount; i++) {
        uint32_t part = kParts + i * kPartSize;
        if (R32(part + kPartLevel) == level) mission = R32(part + kPartMission);
    }
    std::vector<Part> parts;
    if (!mission) return parts;
    for (uint32_t i = 0; i < kPartCount; i++) {
        uint32_t part = kParts + i * kPartSize;
        if (R32(part + kPartMission) != mission) continue;
        Part p{R32(part + kPartLevel), R32(part + kPartIndex)};
        auto at = parts.begin();
        while (at != parts.end() && at->index < p.index) ++at;
        parts.insert(at, p);
    }
    return parts;
}

// single player in a mission's level; the pause has its own game state, so player 1's character says a level is up
bool InMission() {
    if (R32(kMultiplayer)) return false;
    return R32(kPlayer1) && !MissionParts(R32(kLevel)).empty();
}

// the pause menu RESTART's ending: the music stopped, a fade out, the menus closed
void LeaveThePause(X86Context& ctx, uint32_t player) {
    kernel::CallGuest(ctx, kStopMusic, {1});
    kernel::CallGuest(ctx, kQueueState, {kFadeOut, game::Bits(kFadeTime), kOpaque});
    kernel::CallGuest(ctx, kCloseMenus, {player});
    kernel::W32(kAborted, 1);
    G<uint8_t>(kCloseThePause) = 1;
}

}  // namespace

// A level starts (its number, whether what Bond carries is kept), cdecl: its own part's goals are set anew, those of the
// parts before stay as they are. One of theirs may be failed in this part, as Night Shift's alarm, and would stay so on
// the phone and in the pause menu, and never fail again. Only a goal to keep to can fail (0x9BF70): it is kept again.
X86_EXTERN_FUNC(__imp__sub_0009C630);
X86_FUNC(sub_0009C630) {
    constexpr uint32_t kMission = 0x25FE20, kPlayedPart = 0x25FE24, kFlags = 0x1DF138, kPartGoals = 0x0C, kPartGoalCount = 0x10;
    constexpr uint32_t kGoalSize = 0x18, kGoalFlag = 0x0C, kGoalFlagFirst = 0x0D, kGoalState = 0x14, kKept = 2, kGoalFailed = 5;
    __imp__sub_0009C630(ctx, base);
    for (uint32_t i = 0; i < kPartCount; i++) {
        const uint32_t part = kParts + i * kPartSize;
        if (R32(part + kPartMission) != R32(kMission) || R32(part + kPartIndex) >= R32(kPlayedPart)) continue;
        for (uint32_t k = 0; k < R32(part + kPartGoalCount); k++) {
            const uint32_t goal = R32(part + kPartGoals) + k * kGoalSize;
            if (R32(goal + kGoalState) != kGoalFailed) continue;
            LOGR("checkpoints: goal %X of part %u was failed and is kept again", R32(goal), R32(part + kPartIndex));
            kernel::W32(goal + kGoalState, kKept);
            G<uint8_t>(kFlags + G<uint8_t>(goal + kGoalFlag)) = G<uint8_t>(goal + kGoalFlagFirst);
        }
    }
}

uint32_t game::MissionPlayed() {
    if (R32(kMultiplayer)) return 0;
    std::vector<Part> parts = MissionParts(R32(kLevel));
    return parts.empty() ? 0 : parts.front().level;
}

bool game::MissionToSave() {
    if (!InMission()) return false;
    // a level that goes frees the character some frames before its pointer is cleared: the freed one has no type
    uint32_t character = R32(kPlayer1);
    if (G<uint8_t>(character + kObjectType) != kLivingPlayer) return false;
    // he is dying, or the mission has failed: what is saved then can only be lost again
    constexpr uint32_t kObjectFlags = 0xCC, kDeadFlag = 0x20, kEndStep = 0x17E540, kPlays = 1;
    constexpr uint32_t kFailed[] = {0x1DF198, 0x1DF19A, 0x1DF19B};  // bytes: a civilian killed, he died, the rest
    if ((R32(character + kObjectFlags) & kDeadFlag) || R32(kEndStep) > kPlays) return false;
    if (std::ranges::any_of(kFailed, [](uint32_t flag) { return G<uint8_t>(flag) != 0; })) return false;
    uint32_t bond = R32(character + kCharacterData);
    return bond && G<float>(bond + bones::kPlayerHealth) > 0.0f;
}

std::vector<app::RecompPages::Line> game::CheckpointLines(X86Context& ctx) {
    std::vector<app::RecompPages::Line> lines;
    if (!InMission()) {
        static int logged = 0;
        if (logged++ < 8) {
            LOGR("checkpoints: none, multiplayer %u, player %08X, level %08X, state %u", R32(kMultiplayer),
                 R32(kPlayer1), R32(kLevel), kernel::CallGuest(ctx, kGameState, {}));
        }
        return lines;
    }
    lines.push_back({kLastCheckpoint, {}});
    uint32_t level = R32(kLevel);
    std::vector<Part> parts = MissionParts(level);
    if (parts.size() < 2) return lines;
    for (size_t i = 0; i < parts.size(); i++) {
        lines.push_back({kPart + std::to_string(i + 1), parts[i].level == level ? kCurrent : ""});
    }
    return lines;
}

void game::LoadCheckpoint(X86Context& ctx, uint32_t player, int line) {
    if (line < 0 || !InMission()) return;
    uint32_t level = R32(kLevel);
    G<uint8_t>(kRetrying) = 0;
    if (line == 0) {
        LOGR("checkpoints: last checkpoint, level %08X", level);
        kernel::CallGuest(ctx, kChangeLevel, {level, 1, 1});
        uint32_t character = R32(kPlayer1);
        if (character) kernel::CallGuest(ctx, kRestoreInventory, {R32(character + kCharacterData), 1});
    } else {
        std::vector<Part> parts = MissionParts(level);
        if (size_t(line) > parts.size()) return;
        uint32_t part = parts[size_t(line) - 1].level;
        LOGR("checkpoints: part %d, level %08X", line, part);
        kernel::CallGuest(ctx, kChangeLevel, {part, 0, 1});
    }
    LeaveThePause(ctx, player);
}

// A mission's tally, on top of the game's: the 007 Bonus pays for each token found, and player 1's headshots are
// counted and shown on its Mission Stats page.
//
// The bonus: 0xB0900 scores the mission's categories (0x17E8F8, 0xB8 a mission, 9 of 0x14: needed, points, found,
// share, score). Its case for the ninth, the 007 Bonus (0xB0E5E), pays all its points when every token was found and
// nothing otherwise. Here each token is worth the bonus over the tokens, rounded down to 5,000, and the whole bonus
// still only with all of them: just before the categories are scored (its call to 0x9BE00 that returns to 0xB0CD6,
// once found is in place for missions on foot and driving alike) a partial count is made to look whole at its own
// worth, and the bonus's needed and points are put back once 0xB0900 returns.
//
// The headshots: a kill of player 1's whose last round met the character on the head (as match_stats.cpp tells one in
// a match), counted over the mission's parts as the game counts its own: cleared with them at its start (0xB04A0), kept
// with them at a checkpoint (0xABDF0) and put back with them (0xAE700).
#include "game/mission_tally.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

#include "common/achievements.h"
#include "common/save_keep.h"
#include "common/translations.h"
#include "game/bones.h"
#include "game/character_hit.h"
#include "game/fpsfixes/step.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

using kernel::G;
using kernel::R32;
using kernel::W32;

namespace {

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kPlayer = 0x1F6654;  // player 1's object
constexpr uint32_t kObjectData = 0xBC, kShooter = 0x24;  // a round's data, who fired it

// --- the 007 Bonus

constexpr uint32_t kStatsOf = 0x18;  // in the mission's record (esi through 0xB0900)
constexpr uint32_t kBonus = 0xA0;    // the ninth category in the stats
constexpr uint32_t kNeeded = 0, kPoints = 4, kFound = 8, kShare = 0xC;
constexpr uint32_t kScoring = 0xB0CD6;  // where 0x9BE00 returns to just before the categories are scored
constexpr uint32_t kStep = 5000;

struct Bonus {
    uint32_t stats = 0;  // 0 while nothing is to put back
    uint32_t needed = 0, points = 0, found = 0;
};
Bonus g_bonus;
bool g_scoring = false;

// --- the headshots

struct Hit {
    uint32_t character, frame;
    bool head;
};
constexpr uint32_t kDiesWithin = 90;  // frames: a death shows a few after its hit (feats.cpp)
std::vector<Hit> g_hits;              // player 1's last on each character
uint32_t g_headshots = 0, g_kept = 0;
save::Keep g_keep{g_hits, g_headshots, g_kept};

// whether a round's contact is on the head: over the neck's end (bone 5) and no farther from it than a head is wide.
// match_stats.cpp's test, for the matches.
bool OnHead(uint32_t character, uint32_t contact) {
    constexpr uint32_t kInstance = 0x58, kNeck = 5, kContactPosition = 0x38;
    constexpr float kBelow = 0.04f, kAbove = 0.4f, kAside = 0.3f;
    uint32_t holder = character && contact ? R32(character + bones::kHolder) : 0;
    uint32_t world = holder ? R32(holder + kInstance + bones::kWorld) : 0;
    if (!world) return false;
    bones::V neck = bones::Load(world + kNeck * bones::kMatrixSize).t;
    bones::V at = G<bones::V>(contact + kContactPosition);
    if (!bones::Finite(neck) || !bones::Finite(at)) return false;
    float x = at.x - neck.x, z = at.z - neck.z;
    return at.y > neck.y - kBelow && at.y < neck.y + kAbove && x * x + z * z < kAside * kAside;
}

// --- the Mission Stats page (0x40000037): the function after 0x84E28 tells its list (0x10000022) its rows, which
// dossier.cpp draws in its own look from what is kept here. 0x17 empties it; 0x10 adds a row of a label (a); 0x0F adds
// one of four columns, 0x8C each from +8 of the block (a), which 0x73A80 (whole numbers) and 0x73BC0 (shares), cdecl
// (player, label's text id, ...), make; 0x19 puts a text (b) in a row's column (a, row << 16 | column).
constexpr uint32_t kStatsList = 0x10000022;
constexpr uint32_t kEmpty = 0x17, kAddLabel = 0x10, kAddRow = 0x0F, kSetColumn = 0x19;
constexpr uint32_t kColumn = 0x8C, kFirstColumn = 8;
constexpr uint32_t kHealthLabel = 0x15F;
uint32_t g_label = 0;  // the text id of the row being made
std::vector<game::StatsRow> g_rows;

std::string TextAt(uint32_t at, uint32_t most) {
    std::string text;
    for (uint32_t i = 0; at && i < most && G<char>(at + i); i++) text += G<char>(at + i);
    return text;
}

}  // namespace

void game::HeadContact(uint32_t round, uint32_t character, uint32_t contact) {
    if (R32(kMultiplayer) || !round || !character) return;
    uint32_t data = R32(round + kObjectData);
    if (!data || R32(data + kShooter) != R32(kPlayer) || character == R32(kPlayer)) return;
    if (!game::IsCharacter(character) || game::IsDeadCharacter(character)) return;
    uint32_t frame = R32(game::kFrameCount);
    bool head = OnHead(character, contact);
    for (Hit& h : g_hits) {
        if (h.character != character) continue;
        h.head = head || (h.frame == frame && h.head);  // a shotgun's pellets: any of one shot on the head
        h.frame = frame;
        return;
    }
    g_hits.push_back({character, frame, head});
}

void game::HeadshotsFrame() {
    if (g_hits.empty()) return;
    uint32_t frame = R32(game::kFrameCount);
    std::erase_if(g_hits, [&](const Hit& h) {
        if (game::IsDeadCharacter(h.character)) {
            if (h.head) {
                g_headshots++;
                LOGR("tally: headshot %u", g_headshots);
            }
            return true;
        }
        return frame - h.frame > kDiesWithin;
    });
}

uint32_t game::RunHeadshots() { return g_headshots; }

// the rows of Mission Stats, cdecl (player, label's text id, ...): which row comes
X86_EXTERN_FUNC(__imp__sub_00073A80);
X86_FUNC(sub_00073A80) {
    g_label = R32(ctx.esp + 8);
    __imp__sub_00073A80(ctx, base);
    g_label = 0;
}

X86_EXTERN_FUNC(__imp__sub_00073BC0);
X86_FUNC(sub_00073BC0) {
    g_label = R32(ctx.esp + 8);
    __imp__sub_00073BC0(ctx, base);
    g_label = 0;
}

void game::NoteStatsMessage(X86Context& ctx) {
    if (R32(ctx.esp + 8) != kStatsList) return;
    uint32_t message = R32(ctx.esp + 12), a = R32(ctx.esp + 16), b = R32(ctx.esp + 20);
    if (message == kEmpty) {
        LOGR("stats: list emptied, %zu rows were kept", g_rows.size());
        g_rows.clear();
    } else if (message == kAddLabel) {
        g_rows.push_back({0, {TextAt(a, 200)}});
    } else if (message == kAddRow && a) {
        if (g_label == kHealthLabel)  // ours before Health Remaining
            g_rows.push_back({game::kHeadshotsRow, {game::GameText("Headshots"), std::to_string(g_headshots)}});
        game::StatsRow row{g_label};
        for (uint32_t c = 0; c < 4; c++) row.cells[c] = TextAt(a + kFirstColumn + c * kColumn, kColumn);
        g_rows.push_back(std::move(row));
    } else if (message == kSetColumn) {
        uint32_t r = a >> 16, c = a & 0xFFFF;
        // the game counts its rows, which have no Headshots
        size_t at = r;
        for (size_t i = 0; i < g_rows.size() && i <= at; i++)
            if (g_rows[i].label == game::kHeadshotsRow) at++;
        if (at < g_rows.size() && c < 4) g_rows[at].cells[c] = TextAt(b, 200);
    }
}

const std::vector<game::StatsRow>& game::MissionStatsRows() { return g_rows; }

// the mission's scores, cdecl (1 for the Mission Stats page, which keeps no best), the mission's record back
X86_EXTERN_FUNC(__imp__sub_000B0900);
X86_FUNC(sub_000B0900) {
    g_scoring = true;
    g_bonus = {};
    __imp__sub_000B0900(ctx, base);
    g_scoring = false;
    if (!g_bonus.stats) return;
    uint32_t at = g_bonus.stats + kBonus;
    W32(at + kNeeded, g_bonus.needed);
    W32(at + kPoints, g_bonus.points);
    G<float>(at + kShare) = float(g_bonus.found) / float(g_bonus.needed);
    g_bonus = {};
}

// the game's mode, asked by 0xB0900 just before it scores the categories: a part of the 007 Bonus is made whole at its
// own worth for that
X86_EXTERN_FUNC(__imp__sub_0009BE00);
X86_FUNC(sub_0009BE00) {
    if (g_scoring && !g_bonus.stats && R32(ctx.esp) == kScoring) {
        uint32_t stats = R32(ctx.esi + kStatsOf);
        uint32_t at = stats ? stats + kBonus : 0;
        uint32_t needed = at ? R32(at + kNeeded) : 0, points = at ? R32(at + kPoints) : 0, found = at ? R32(at + kFound) : 0;
        if (found && found < needed) {
            uint32_t each = points / needed / kStep * kStep;
            g_bonus = {stats, needed, points, found};
            LOGR("tally: 007 Bonus %u of %u, %u each", found, needed, each);
            W32(at + kNeeded, found);
            W32(at + kPoints, each * found);
        }
    }
    __imp__sub_0009BE00(ctx, base);
}

// a mission starts: the game's counters are cleared
X86_EXTERN_FUNC(__imp__sub_000B04A0);
X86_FUNC(sub_000B04A0) {
    g_headshots = g_kept = 0;
    g_hits.clear();
    __imp__sub_000B04A0(ctx, base);
}

// a checkpoint keeps player 1's state and the counters, cdecl (player's state)
X86_EXTERN_FUNC(__imp__sub_000ABDF0);
X86_FUNC(sub_000ABDF0) {
    g_kept = g_headshots;
    __imp__sub_000ABDF0(ctx, base);
}

// and they are put back where it has some, cdecl (inventory, 1)
X86_EXTERN_FUNC(__imp__sub_000AE700);
X86_FUNC(sub_000AE700) {
    constexpr uint32_t kHasKept = 0x279250;
    bool back = G<uint8_t>(kHasKept) != 0;
    __imp__sub_000AE700(ctx, base);
    if (!back) return;
    g_headshots = g_kept;
    g_hits.clear();
}

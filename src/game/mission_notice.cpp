// The missions' messages, drawn by the host (common/mission_notice.h) in place of the game's boxes. An objective's and a
// prompt's stay with their panel, which times them and beeps for them, unseen; the end's never gets into the game's lists.
#include "game/mission_notice.h"

#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>

#include "common/mission_notice.h"
#include "common/save_keep.h"
#include "common/translations.h"
#include "game/level_start.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMultiplayer = 0x260018, kLevel = 0x1F658C, kCutscene = 0x1F6678;  // the last not 0 while one runs
constexpr size_t kMostText = 200;

// 0x9C280's steps: 1 plays, then the mission is over; the page to try again is up from 5 unless it was completed
constexpr uint32_t kEndStep = 0x17E540, kEndResult = 0x17E544;
constexpr uint32_t kPlays = 1, kPageUp = 5, kCompleted = 6;
constexpr uint32_t kFailReason = 0x17E548, kNoReason = 0xFFFFFFFF;  // a text's id, as the game's own box had it
// The game has no reason for some failures; these are ours. 0x35FB0, cdecl (a character's data, what became of them), fails it.
constexpr uint32_t kCoverLost = 0x4000033;               // the game's text
constexpr uint32_t kNoticed = 0, kStunned = 0xD, kDarted = 0xE;  // what it is told: the last two of an ally only; dead ones have a reason
constexpr uint32_t kDoubleCross1 = 0x7000001, kExchange4 = 0x7000008, kEquinoxEnd = 0x700001B;
std::string_view g_own_why;
uint32_t g_own_why_start = 0;  // the level's start it is of (LevelStarts)
constexpr uint32_t kCompleteText = 0x2000006, kFailText = 0x2000007;
constexpr uint32_t kHeaderText = 0x2000051, kObjectiveDoneText = 0x2000053;
constexpr uint32_t kTextOf = 0x6D460;  // cdecl (id, 0)

// a HUD message panel (0xB3250), cdecl (controller, panel)
constexpr uint32_t kPanelState = 4, kPanelWidgets = 8, kPanelCount = 0x18;
constexpr uint32_t kStateMessage = 0, kStateStage = 4, kSets = 2, kCloses = 4;
constexpr uint32_t kMessageText = 8, kMessageKind = 0x1C;
constexpr uint8_t kPrompt = 1, kObjective = 2;
constexpr uint32_t kColour = 0x10, kShadow = 0x14;  // of a widget, 0xRRGGBBAA
constexpr uint32_t kMostWidgets = 8;

uint32_t g_ended_level = 0;
bool g_complete = false;
std::string g_words, g_why;
uint32_t g_shown = 0, g_panel = 0;  // the message the box is up for, and its panel: there are others, for other kinds
struct Panel {
    uint32_t colours[kMostWidgets] = {}, shadows[kMostWidgets] = {};
    bool hidden = false;
    bool ours = false;  // its box still is while it closes, once the message is gone
};
std::unordered_map<uint32_t, Panel> g_panels;
save::Keep g_keep{g_panel, g_panels, g_own_why, g_own_why_start};  // as the widgets hidden in them; not g_shown, so that a box saved while it is up comes up again

std::string_view Text(uint32_t at) { return at ? std::string_view{&G<char>(at), strnlen(&G<char>(at), kMostText)} : std::string_view{}; }

// a call from inside a hook that still has the game's own to make
std::string_view TextOf(X86Context& ctx, uint32_t id) {
    X86Context before = ctx;
    uint32_t text = kernel::CallGuest(ctx, kTextOf, {id, 0});
    ctx = before;
    return Text(text);
}

template <class Each>
void Widgets(uint32_t panel, Each each) {
    uint32_t widgets = R32(panel + kPanelWidgets);
    for (uint32_t i = 0; widgets && i < kMostWidgets && i < kernel::R16(panel + kPanelCount); i++)
        if (uint32_t widget = R32(widgets + i * 4)) each(widget, i);
}

void Show(uint32_t panel, Panel& p) {
    if (!p.hidden) return;
    Widgets(panel, [&](uint32_t widget, uint32_t i) {
        kernel::W32(widget + kColour, p.colours[i]);
        kernel::W32(widget + kShadow, p.shadows[i]);
    });
    p.hidden = false;
}

void Hide(uint32_t panel, Panel& p) {
    Widgets(panel, [&](uint32_t widget, uint32_t i) {
        p.colours[i] = R32(widget + kColour), p.shadows[i] = R32(widget + kShadow);
        kernel::W32(widget + kColour, p.colours[i] & ~0xFFu);
        kernel::W32(widget + kShadow, p.shadows[i] & ~0xFFu);
    });
    p.hidden = true;
}

void Objective(X86Context& ctx, uint32_t panel, uint32_t message, bool objective, uint32_t stage) {
    if (!g_shown && objective) g_panel = panel;
    if (panel != g_panel) return;
    if (g_shown && (message != g_shown || stage == kCloses)) {
        g_shown = 0;
        mission_notice::ObjectiveGoes();
    }
    if (!objective || g_shown || stage <= kSets || stage >= kCloses) return;
    g_shown = message;
    std::string text(Text(R32(message + kMessageText))), done(TextOf(ctx, kObjectiveDoneText));
    mission_notice::Objective(text == done ? done : std::string(TextOf(ctx, kHeaderText)), text == done ? "" : text);
}

}  // namespace

bool game::TakeMissionEnd(X86Context& ctx, uint32_t kind, uint32_t text) {
    constexpr uint32_t kMissionMessage = 3;
    if (kind != kMissionMessage || !text || R32(kMultiplayer)) return false;
    bool complete = Text(text) == TextOf(ctx, kCompleteText);
    if (!complete && Text(text) != TextOf(ctx, kFailText)) return false;
    g_words = Text(text);
    if (g_words == "Mission Fail") g_words += "ed";
    g_complete = complete;
    g_why.clear();
    const uint32_t why = R32(kFailReason);
    const bool told = why && why != kNoReason;
    if (g_own_why_start != game::LevelStarts()) g_own_why = {};
    if (!complete && !told) {
        // what is left there is the laser, which fires when its time is up
        const std::string_view own = !g_own_why.empty() ? g_own_why : R32(kLevel) == kEquinoxEnd ? "Time Ran Out" : "";
        if (!own.empty()) g_why = GameText(own);
    }
    g_own_why = {};
    if (!complete && told) {
        g_why = TextOf(ctx, why);  // some begin with "Mission Failed - ", which is above them already
        if (size_t dash = g_why.find(" - "); dash != std::string::npos) g_why.erase(0, dash + 3);
    }
    g_ended_level = R32(kLevel);
    return true;
}

void game::MissionNoticeFrame(bool menu, bool photo) {
    uint32_t step = R32(kEndStep);
    bool page = menu && g_ended_level && step == kPageUp && R32(kEndResult) != kCompleted;
    // its page is left for another try or for the menu: the game goes on in this state until the level is loaded
    constexpr int kPageGone = 4;  // frames, more than from one page to the next
    static int since_page = -1;   // none yet
    since_page = page ? 0 : since_page < 0 || !g_ended_level ? -1 : since_page + 1;
    if (g_ended_level && (step <= kPlays || R32(kLevel) != g_ended_level || since_page >= kPageGone)) {
        g_ended_level = 0;
        mission_notice::Clear();
    }
    if (g_ended_level) mission_notice::End(g_complete, g_words, g_why);
    mission_notice::Raise(page);
    // the game's own go with its HUD in a cutscene, and have their time after it
    const bool cutscene = R32(kCutscene) != 0 && !g_ended_level;
    mission_notice::Cover(photo || cutscene || (menu && !page));
}

void game::ForgetMissionNotices() {
    g_shown = g_panel = 0;
    g_own_why = {};
    g_panels.clear();
    g_ended_level = 0;
    mission_notice::Clear();
}

X86_EXTERN_FUNC(__imp__sub_000B3250);
X86_FUNC(sub_000B3250) {
    uint32_t panel = R32(ctx.esp + 8);
    Panel& p = g_panels[panel];
    Show(panel, p);
    __imp__sub_000B3250(ctx, base);
    if (R32(kMultiplayer)) return;
    uint32_t state = R32(panel + kPanelState), message = R32(state + kStateMessage), stage = R32(state + kStateStage);
    uint8_t kind = message ? G<uint8_t>(message + kMessageKind) : 0;
    Objective(ctx, panel, message, kind == kObjective, stage);
    if (kind == kPrompt && stage > kSets && stage < kCloses) mission_notice::Prompt(Text(R32(message + kMessageText)));
    p.ours = kind == kObjective || kind == kPrompt || (p.ours && !message && stage);
    if (p.ours) Hide(panel, p);
}

X86_EXTERN_FUNC(__imp__sub_00035FB0);
X86_FUNC(sub_00035FB0) {
    const uint32_t what = R32(ctx.esp + 8);
    __imp__sub_00035FB0(ctx, base);
    if (R32(kMultiplayer)) return;
    if (const uint32_t why = R32(kFailReason); why && why != kNoReason) return;
    if (what == kNoticed) kernel::W32(kFailReason, kCoverLost);
    if (what != kStunned && what != kDarted) return;
    const uint32_t level = R32(kLevel);
    g_own_why_start = game::LevelStarts();
    g_own_why = level == kDoubleCross1 ? "Mayhew Harmed" : level == kExchange4 ? "Zoe Harmed" : "Ally Harmed";
}

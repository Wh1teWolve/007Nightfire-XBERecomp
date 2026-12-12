// Paris Prelude has two versions: assisted, the game driving, scoping and slowing time at set places, or the player alone.
// The game picks: assisted for the mission a new codename starts with, on the easiest difficulty, and never again for
// that codename. Here a page asks instead, each time the menus start the mission: from the mission list (0x86708) and
// for a new codename (0x7CD50). The start waits for the answer and then goes on as the game has it, at the difficulty
// it has. src/driving/paris_drive.cpp puts the answer to use. Made as cheats_screen.cpp makes its page.
#include "common/save_keep.h"
#include "game/paris_drive.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "app/app.h"
#include "common/options.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/menu_images.h"
#include "game/menu_widgets.h"
#include "game/panel_art.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using namespace game::widgets;

constexpr uint32_t kPageId = 0x40000072;  // past the game's own, the achievements' and the cheats'

// menu records, one a player
constexpr uint32_t kRecords = 0x25F1D0;
constexpr uint32_t kRecordSize = 0x1D8;
constexpr uint32_t kRecordPages = 0x98;  // the first page's link, which is at the page's +0xA4
constexpr uint32_t kRecordPage = 0x1BC;
constexpr uint32_t kPageLink = 0xA4;
constexpr uint32_t kPageFocus = 0xAC;
constexpr uint32_t kPageNav = 0xC0;  // 2 up and down
constexpr uint32_t kPageMovie = 0xC4;
constexpr uint32_t kSubPageMovie = 0x07350048;
constexpr uint32_t kId = 0x18;
// guest functions and messages
constexpr uint32_t kRecordMessage = 0x92C40;  // (record, message, a, b)
constexpr uint32_t kMakePage = 0x43;
constexpr uint32_t kShowPage = 0x44;
constexpr uint32_t kInPlace = 1;     // of the page shown, which is not gone back to
constexpr uint32_t kQuietly = 0x19;  // that, and no page told
constexpr uint32_t kStringText = 0x6D460;  // (string id, 0, 0): its text
constexpr uint32_t kMissionList = 0x86690;  // the page's handler (player, page, page id, message, a, b)
constexpr uint32_t kNewCodename = 0x7CD50;  // (player): starts the first mission, whether it did
constexpr uint32_t kPressed = 0x4B;
constexpr uint32_t kPickedRow = 0x40;
// the list's, as cheats_screen.cpp has them
constexpr uint32_t kClearRows = 0x17;
constexpr uint32_t kAddRow = 0x10;
constexpr uint32_t kSetCell = 0x19;
constexpr uint32_t kAddColumn = 0x0E;
constexpr uint32_t kColumnWidth = 0x28;
constexpr uint32_t kRowHeight = 0x75;
constexpr uint32_t kSelectRow = 0x1D;
constexpr uint32_t kSelectedRow = 0x34;
constexpr uint32_t kListWraps = 0x569;
constexpr uint32_t kListLoops = 0x26C;
constexpr uint32_t kListRowHeight = 0x530;  // float
constexpr uint32_t kListBar = 0x128;        // its scrollbar, a widget within it
constexpr uint32_t kBarThumb = 0x94;        // and the scrollbar's within that
constexpr uint32_t kRect = 0x70;            // int16_t x, y, width, height
constexpr uint32_t kDrawBox = 0x71E00;      // (widget, which of its style's pictures, x, y, width, height)

// the missions: a picture, a name, an id and the level
constexpr uint32_t kMissions = 0x17C580;
constexpr uint32_t kMissionSize = 0x18;
constexpr uint32_t kMissionName = 0x04;
constexpr uint32_t kMissionLevel = 0x0C;
constexpr uint32_t kMissionCount = 12;
constexpr uint32_t kParis = 0x09000001;
// what 0x7CD50 goes by
constexpr uint32_t kCodenameMade = 0x17C558;  // byte
constexpr uint32_t kCodenameState = 0x17D544;
constexpr uint32_t kStartsMission = 2;

constexpr uint32_t kListId = 0x10000A50;
constexpr uint32_t kLogo = 0x0300016D;
constexpr uint32_t kCorner = 0x0300014C;

// layout, 640x480
constexpr int kRows = 2;
constexpr int kRowTall = 44;
constexpr int kListX = 50, kListY = 160, kListW = 380, kListH = kRows * kRowTall + 18;
// the card behind the selected row: the list puts a row's text near the row's foot, and this keeps it in the middle
constexpr int kCardX = kListX - 2, kCardW = kListW + 4, kCardH = 38, kCardAt = 19;
constexpr int kBig = 140;

struct Way {
    const char* label;
    const char* what;
};
constexpr Way kWays[kRows] = {
    {"Assisted", "The guided version: automatic driving, scoping and slow motion."},
    {"Manual", "The full version: you drive and aim yourself."},
};

// the start that waits for the answer
enum class Start { None, MissionList, NewCodename };
struct Waiting {
    Start start = Start::None;
    bool shown = false;
    uint32_t player = 0;
    uint32_t page = 0, page_id = 0, a = 0, b = 0;  // the press on the mission list
};
Waiting g_waiting;
bool g_answered = false;  // the start runs, with nothing more to ask

struct Screen {
    uint32_t page = 0;
    uint32_t list = 0;
    uint32_t card = 0;
    uint32_t what = 0;
    int selected = -1;
};
Screen g_screen;
save::Keep g_keep{g_waiting, g_screen};

constexpr uint32_t kMaxText = 200;
enum Slot { kTitleText, kSubtitleText, kLegendText, kWhatText, kCellText, kSlots };

uint32_t PutText(int slot, const std::string& text) {
    static const uint32_t base = mem::AllocSystem(kMaxText * kSlots);
    uint32_t at = base + uint32_t(slot) * kMaxText;
    size_t length = std::min<size_t>(text.size(), kMaxText - 1);
    std::memcpy(kernel::HostPtr(at), text.data(), length);
    G<char>(at + uint32_t(length)) = 0;
    return at;
}

std::string GuestText(X86Context& ctx, uint32_t id) {
    uint32_t at = kernel::CallGuest(ctx, kStringText, {id, 0, 0});
    if (!at) return {};
    const char* text = static_cast<const char*>(kernel::HostPtr(at));
    return {text, strnlen(text, kMaxText - 1)};
}

// our page in the player's menus, 0 when they have none
uint32_t Find(uint32_t record) {
    uint32_t link = R32(record + kRecordPages);
    if (!link) return 0;
    for (uint32_t page = link - R32(record + kRecordPages + 0xC) * 4; page;) {
        if (R32(page + kId) == kPageId) return page;
        uint32_t next = R32(page + kPageLink);
        page = next ? next - kPageLink : 0;
    }
    return 0;
}

bool Build(X86Context& ctx, uint32_t record) {
    uint32_t from_id = R32(R32(record + kRecordPage) + kId);
    uint32_t page = kernel::CallGuest(ctx, kRecordMessage, {record, kMakePage, kPageId, 0});
    if (!page) return false;
    kernel::W32(page + kPageMovie, kSubPageMovie);
    Finish(ctx, record, Make(ctx, record, kPageId, kRegion, {0, 0, 640, 480, 0}, 0));
    Screen s;
    s.page = page;
    MakeText(ctx, record, kPlainId, {50, 34, 376, 17, 26}, PutText(kTitleText, GuestText(ctx, R32(kMissions + kMissionName))),
             false);
    MakeText(ctx, record, kPlainId, {50, 51, 376, 17, 26},
             PutText(kSubtitleText, game::GameText("Choose how to play this mission")), false);
    std::string legend = "~A " + game::GameText("Select") + "  ~B " + game::GameText("Back");
    MakeText(ctx, record, kPlainId, {50, 419, 540, 21, 26}, PutText(kLegendText, legend), true);
    MakeImage(ctx, record, kPlainId, {434, 34, 156, 43, 26}, game::MenuImage(kLogo));
    MakeImage(ctx, record, kPlainId, {0x181, 0xE2, 255, 255, 45}, game::MenuImage(kCorner));
    MakeImage(ctx, record, kPlainId, {450, kListY, kBig, kBig, 26}, game::MenuImage(R32(kMissions)));
    s.card = MakeImage(ctx, record, kPlainId, {kCardX, kListY + kCardAt, kCardW, kCardH, 40},
                       game::SelectedCard(kCardW, kCardH));
    s.list = Make(ctx, record, kListId, kList, {kListX, kListY, kListW, kListH, 25}, 3, 1);
    Post(ctx, s.list, kColumnWidth, 0, 100);
    Colour(ctx, s.list, kSand);
    Post(ctx, s.list, kSetFlags, kSelectable);
    Finish(ctx, record, s.list);
    s.what = MakeText(ctx, record, kPlainId, {50, 338, 540, 40, 26}, PutText(kWhatText, " "), true);
    kernel::W32(page + kPageNav, 2);
    kernel::W32(page + kPageFocus, s.list);
    g_screen = s;
    // made with the list, before its boxes were kept off
    for (uint32_t box : {s.list, s.list + kListBar, s.list + kListBar + kBarThumb})
        kernel::CallGuest(ctx, kDrawBox, {box, 0, ~0u, ~0u, ~0u, ~0u});
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, from_id, kQuietly});
    return true;
}

void Fill(X86Context& ctx) {
    Screen& s = g_screen;
    s.selected = -1;
    G<uint8_t>(s.list + kListWraps) = 0;
    Post(ctx, s.list, kRowHeight, 100);
    float line = G<float>(s.list + kListRowHeight);
    if (line > 0) Post(ctx, s.list, kRowHeight, uint32_t(float(kRowTall) / line * 100.0f + 0.5f));
    Post(ctx, s.list, kClearRows);
    Post(ctx, s.list, kColumnWidth, 0, 5);
    Post(ctx, s.list, kAddColumn, 90, 0);
    for (const Way& way : kWays) {
        uint32_t row = Post(ctx, s.list, kAddRow);
        Post(ctx, s.list, kSetCell, row << 16 | 1, PutText(kCellText, game::GameText(way.label)));
    }
    Post(ctx, s.list, kSelectRow, game::Opt().paris_manual ? 1 : 0);
    G<uint8_t>(s.list + kListLoops) = 1;
}

// false when the page was not to be had, and the mission is to start unasked
bool Open(X86Context& ctx, uint32_t record) {
    game::LoadMenuImages(ctx, {kLogo, kCorner, R32(kMissions)});
    uint32_t page = Find(record);
    if ((!page || page != g_screen.page) && !Build(ctx, record)) return false;
    Fill(ctx);
    // a codename's page shown again would begin another codename, so ours takes its place
    uint32_t how = g_waiting.start == Start::NewCodename ? kInPlace : 0;
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, kPageId, how});
    g_waiting.shown = true;
    return true;
}

void Go(X86Context& ctx) {
    Waiting w = g_waiting;
    g_waiting = {};
    g_answered = true;
    if (w.start == Start::NewCodename) kernel::CallGuest(ctx, kNewCodename, {w.player});
    if (w.start == Start::MissionList)
        kernel::CallGuest(ctx, kMissionList, {w.player, w.page, w.page_id, kPressed, w.a, w.b});
    g_answered = false;
}

}  // namespace

bool game::ParisDriveBox(uint32_t widget) {
    uint32_t list = g_screen.list;
    if (!list || R32(list + kId) != kListId) return false;
    return widget == list || widget == list + kListBar || widget == list + kListBar + kBarThumb;
}

int game::ParisDriveRowsAt(uint32_t list) {
    return list && list == g_screen.list && R32(list + kId) == kListId ? kCardAt - (kRowTall - kCardH) / 2 : -1;
}

void game::UpdateParisDrive(X86Context& ctx, uint32_t record) {
    if (g_waiting.start == Start::None || record != kRecords + g_waiting.player * kRecordSize) return;
    if (!g_waiting.shown) {
        if (!Open(ctx, record)) Go(ctx);
        return;
    }
    Screen& s = g_screen;
    uint32_t page = R32(record + kRecordPage);
    if (page != s.page || !page || R32(page + kId) != kPageId) {  // gone back from
        g_waiting = {};
        return;
    }
    int selected = int(Post(ctx, s.list, kSelectedRow));
    if (selected == s.selected || selected < 0 || selected >= kRows) return;
    s.selected = selected;
    G<int16_t>(s.card + kRect + 2) = int16_t(kListY + kCardAt + selected * kRowTall);
    Post(ctx, s.what, kSetLabel, PutText(kWhatText, GameText(kWays[selected].what)));
}

void game::PickParisDrive(X86Context& ctx, uint32_t page, uint32_t widget) {
    const Screen& s = g_screen;
    if (!g_waiting.shown || page != s.page || widget != s.list || R32(page + kId) != kPageId) return;
    int selected = int(Post(ctx, s.list, kSelectedRow));
    if (selected < 0 || selected >= kRows) return;
    Opt().paris_manual = selected == 1;
    app::Save();
    LOGR("paris: %s", kWays[selected].label);
    Go(ctx);
}

// the mission list's handler, cdecl (player, page, page id, message, a, b)
X86_EXTERN_FUNC(__imp__sub_00086690);
X86_FUNC(sub_00086690) {
    auto arg = [&](uint32_t i) { return R32(ctx.esp + 4 + i * 4); };
    if (arg(3) == kPressed && !g_answered) {
        uint32_t row = Post(ctx, arg(1), kPickedRow) & 0xFF;
        if (row < kMissionCount && R32(kMissions + row * kMissionSize + kMissionLevel) == kParis) {
            g_waiting = {Start::MissionList, false, arg(0) & 0xFF, arg(1), arg(2), arg(4), arg(5)};
            return kernel::Return(ctx, 1, 0);
        }
    }
    __imp__sub_00086690(ctx, base);
}

// a new codename's first mission, cdecl (player); al whether it starts
X86_EXTERN_FUNC(__imp__sub_0007CD50);
X86_FUNC(sub_0007CD50) {
    bool starts = G<uint8_t>(kCodenameMade) && R32(kCodenameState) == kStartsMission;
    if (starts && !g_answered) {
        g_waiting = {Start::NewCodename, false, R32(ctx.esp + 4) & 0xFF};
        return kernel::Return(ctx, 1, 0);
    }
    __imp__sub_0007CD50(ctx, base);
}

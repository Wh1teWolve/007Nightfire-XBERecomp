// OPTIONS in the pause menu: a tab right of SCORE, a copy of it made as the loader finishes SCORE. Its page is the two
// column list Objectives and Score fill: the categories, then a category's sections, then a section's rows, with the
// F10 panel's rows, values and wording (src/common/menu.cpp). The tab keeps the focus and the list takes the keys of
// its id: up and down move in the list, A opens, binds or steps a row, B goes back, left and right change a value.
// MISSION, the first tab, gets RESTART SECTION among its choices.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/menu.h"
#include "common/photo_mode.h"
#include "common/recomp_pages.h"
#include "common/save_keep.h"
#include "common/save_state.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/achievements_screen.h"
#include "game/checkpoints.h"
#include "game/lan_match.h"
#include "game/main_menu.h"
#include "game/photo_mode.h"
#include "game/custom_layout.h"
#include "game/options_menu.h"
#include "kernel/memory.h"

namespace {

using app::rows::Kind;
using app::rows::Row;
using kernel::G;
using kernel::R32;

// the pause page; its tabs and their contents are one id, told apart by sub
constexpr uint32_t kPauseId = 0x4000004B;
constexpr uint32_t kPauseWidgets = 0x10000028;
constexpr uint32_t kControlsTab = 3;
constexpr uint32_t kScoreTab = 4;
constexpr uint32_t kList = 8;          // the two column list
constexpr uint32_t kRecompTab = 0x11;  // past the stock subs, 0 to 0x10
constexpr uint32_t kLegendId = 0x1000006F;  // the bar under the page, its buttons' legend
// the legends OBJECTIVES and SCORE put in the bar as they take the focus (0x80590)
constexpr uint32_t kStockLegends[] = {0x1000218, 0x100021B};
constexpr int16_t kTabGap = 10;  // as 0x80030 lays out the multiplayer tabs
// the tab row, in the page's 640 by 480: the frame's middle, the space a label is given beyond its own width (the
// mission's five stock tabs have about that), and the most the row may take inside the frame
constexpr float kFrameMiddle = 320.0f, kTabSpace = 30.0f, kTabsWidest = 500.0f;
constexpr uint32_t kTabs[] = {0, 1, kControlsTab, kScoreTab, kRecompTab};  // left to right; sub 2 is no tab

// menu records, one a player
constexpr uint32_t kRecords = 0x25F1D0;
constexpr uint32_t kRecordSize = 0x1D8;
constexpr uint32_t kRecordPage = 0x1BC;
constexpr uint32_t kRecordPort = 0x1CC;  // u16: the controller port its keys are read from

// widgets and pages
constexpr uint32_t kId = 0x18;
constexpr uint32_t kRect = 0x70;  // s16 x, y, w, h from the page's origin
constexpr uint32_t kEventSlots = 0x7C;  // animations played on focus, press and the like
constexpr uint32_t kEventSlotCount = 6;
constexpr uint32_t kPageWidgets = 0x94;
constexpr uint32_t kPageLink = 0xA0;  // dwords from a widget's start to its link
constexpr uint32_t kPageFocus = 0xAC;
constexpr uint32_t kPageNav = 0xC0;  // the directions the dpad moves the menu's cursor in (0x94400)
constexpr uint32_t kNoNav = 0;
constexpr uint32_t kSidewaysNav = 3;  // left and right only; 1 is all four, 2 up and down
constexpr uint32_t kSub = 0x20;
constexpr uint32_t kFlags = 0x7A;  // 1 hidden
constexpr uint32_t kHidden = 1;
// a tab (type 1) and the text widget in it that draws its label left aligned at the tab's x
constexpr uint32_t kTabLabel = 0x94;
constexpr uint32_t kLabelFont = 0xC0;
constexpr uint32_t kLabelStringId = 0xF0;  // -1 when the text is given
constexpr uint32_t kLabelText = 0xF4;
constexpr uint32_t kNoStringId = 0xFFFFFFFF;
constexpr uint32_t kListWraps = 0x569;  // byte: a long text goes on in rows of its own
// its scrollbar's first row (+0x128, 0x97870's 0x26): no step goes below it, and a pick (0x1D) only takes from a row
// at or past it
constexpr uint32_t kListFirstRow = 0x250;
constexpr uint32_t kListLoops = 0x26C;  // byte, its scrollbar's +0x144: a step past either end goes round

// widget definition, as 0x70D40 reads it
constexpr uint32_t kDefSize = 0x24;
constexpr uint32_t kDefId = 0x00;
constexpr uint32_t kDefSub = 0x0C;
constexpr uint32_t kDefX = 0x18;  // s16
constexpr uint32_t kDefW = 0x1C;  // s16

// guest functions
constexpr uint32_t kRecordMessage = 0x92C40;  // (record, message, a, b)
constexpr uint32_t kPostMessage = 0x72630;  // (widget, message, a, b)
constexpr uint32_t kPageMessage = 0x95820;    // (page, message, a, b)
constexpr uint32_t kSendToId = 0x72820;       // (player, id, message, a, b)
constexpr uint32_t kSendToSub = 0x728F0;      // (player, id, sub, message, a, b)
constexpr uint32_t kReadAction = 0x72E20;     // (port, action, state bits): ax nonzero while it has any of them
constexpr uint32_t kPlaySound = 0x730F0;      // (sound)
constexpr uint32_t kStringText = 0x6D460;     // (string id, 0, 0): its text
constexpr uint32_t kMeasureText = 0x6A5D0;    // (text, font, size out, scale or 0 for 1, characters or -1)

// widget messages
constexpr uint32_t kMakeWidget = 0x42;    // record (definition): a widget on the page being built
constexpr uint32_t kFinishWidget = 0x51;  // record and page (widget): the loader is done with it
constexpr uint32_t kSetLabel = 0x18;      // (text, string id)
constexpr uint32_t kSetFlags = 0x2B;      // 0 shown and selectable
constexpr uint32_t kPointer = 0x39;
// list messages, as 0x91B10 takes them
constexpr uint32_t kClearRows = 0x17;     // its columns too, back to one
constexpr uint32_t kAddRow = 0x10;        // (first column's text, data): the row
constexpr uint32_t kSetCell = 0x19;       // (row << 16 | column, text), copied
constexpr uint32_t kAddColumn = 0x0E;     // (width in percent, alignment)
constexpr uint32_t kColumnWidth = 0x28;   // (column, width in percent)
constexpr uint32_t kColumnAlign = 0x59;   // (column, alignment)
constexpr uint32_t kRowHeight = 0x75;     // (percent of the font's line)
constexpr uint32_t kSelectRow = 0x1D;
constexpr uint32_t kSelectedRow = 0x34;
// the pause handlers' messages, (player, widget, id, message, a, b)
constexpr uint32_t kOpened = 0x4C;
constexpr uint32_t kUpdate = 0x50;     // each frame the page takes input
constexpr uint32_t kPressed = 0x4B;    // A
constexpr uint32_t kFocused = 0x4E;
constexpr uint32_t kBackOut = 0x6B;    // B; b points at the answer
constexpr uint32_t kKeepPage = 0xFFFFFFFE;  // the answer that keeps the record from going back a page

// the list: the selection arrow, the label, then the value
constexpr uint32_t kLineHeight = 100;
constexpr uint32_t kArrowWidth = 6;  // the selection arrow's column, as Objectives keeps it
constexpr uint32_t kLabelWidth = 54;
constexpr uint32_t kValueWidth = 40;
constexpr uint32_t kAlignLeft = 0;
constexpr uint32_t kAlignValue = 2;
constexpr uint32_t kArrowColumn = 0;
constexpr uint32_t kLabelColumn = 1;
constexpr uint32_t kValueColumn = 2;

// the menus' actions, 0x72E20 reads them with state bits 1 held, 4 pressed, 8 repeating
constexpr uint32_t kLeft = 28;
constexpr uint32_t kRight = 29;
constexpr uint32_t kPressedOrRepeating = 4 | 8;
constexpr uint32_t kSoundLower = 3;
constexpr uint32_t kSoundHigher = 4;

constexpr char kRecompLabel[] = "OPTIONS";
constexpr char kCheckpointsLabel[] = "CHECKPOINTS";  // the page checkpoints.cpp fills, first of OPTIONS'

// MISSION, the first tab: its choices are a list the handlers know by row (0x8160E), CONTINUE, RESTART, QUIT. RESTART
// CHECKPOINT goes in second, and the handlers are told the stock rows. It asks as RESTART does, which is called RESTART
// LEVEL beside it (in English, the other languages keep the stock text).
constexpr uint32_t kMissionTab = 0;
constexpr uint32_t kChoices = 6;
constexpr uint32_t kQuestion = 0xC;
constexpr uint32_t kAnswers = 0xD;  // yes, no
constexpr uint32_t kYes = 0;
constexpr uint32_t kStockChoices = 3;
constexpr uint32_t kCheckpointChoice = 1;
constexpr uint32_t kStockRestart = 1;
constexpr uint32_t kChoiceHeight = 140;  // four rows in the list's height; the handlers send 175, for three
constexpr char kCheckpointChoiceLabel[] = "RESTART SECTION";
constexpr char kCheckpointQuestion[] = "RESTART SECTION: ARE YOU SURE?";
constexpr char kRestartLabel[] = "RESTART";
constexpr char kLevelChoiceLabel[] = "RESTART LEVEL";
constexpr char kLevelQuestion[] = "RESTART LEVEL: ARE YOU SURE?";
// a list's rows: the first's link, how far a link is into a row (in words), their count
constexpr uint32_t kListRows = 0x270;
constexpr uint32_t kListRowCount = 0x278;
constexpr uint32_t kListLinkAt = 0x27C;
constexpr uint32_t kRowText = 8;  // the first column's

constexpr uint32_t kMaxText = 128;  // a list cell holds 0x84 bytes
// guest memory: OPTIONS' definition, a measured size, its label, the legend, then a text on its way to the list
constexpr uint32_t kDefAt = 0;
constexpr uint32_t kSizeAt = kDefSize;  // two floats
constexpr uint32_t kLabelAt = kSizeAt + 8;
constexpr uint32_t kLegendAt = kLabelAt + sizeof(kRecompLabel);  // the bar keeps the pointer
constexpr uint32_t kTextAt = kLegendAt + kMaxText;
constexpr uint32_t kQuestionAt = kTextAt + kMaxText;  // the question keeps the pointer
constexpr uint32_t kScratchSize = kQuestionAt + kMaxText;

struct Message {
    uint32_t id;
    uint32_t a;
    uint32_t b;
};

// SCORE while the loader works on it, and what it was sent
struct Score {
    uint32_t widget = 0;
    std::vector<Message> sent;
};
Score g_score;

constexpr uint32_t kNoRow = UINT32_MAX;

using Level = app::RecompPages::Level;
using Pressed = app::RecompPages::Pressed;

struct Tab {
    uint32_t page = 0;  // the pause page, as last opened
    bool shown = false;
    bool away = false;  // on the achievements' page, to come back to the categories as they were
    app::RecompPages pages;
    uint32_t frame = 0;  // the page's updates
    uint32_t pressed_frame = UINT32_MAX;  // A comes from the tab and the list both: one press an update
    std::vector<std::string> values;  // the lines' values as the list shows them
    std::string legend;  // as the bar shows it
    std::vector<std::string> stock_parts;  // the stock legends' "~V Scroll" like parts for other buttons
};
Tab g_tab;

struct Choices {
    bool added = false;       // RESTART SECTION is among them
    bool checkpoint = false;  // it is what the question asks about
    bool renamed = false;     // RESTART is called RESTART LEVEL
    bool together = false;    // a network match's: without RESTART, which would only start this copy's again
    uint32_t stock_row = kNoRow;  // what the handlers are told is selected, while one takes a press
};
Choices g_choices;
save::Keep g_keep{g_score, g_tab, g_choices};

// the checkpoints key: the pause opens, OPTIONS takes the focus, then its CHECKPOINTS page shows
struct Shortcut {
    bool wanted = false;
    int waited = 0;
};
Shortcut g_shortcut;
std::atomic<bool> g_shortcut_asked{false};
constexpr int kShortcutFrames = 120;  // it has opened by then, or it will not

uint32_t Scratch() {
    static const uint32_t base = [] {
        uint32_t at = mem::AllocSystem(kScratchSize);
        std::memcpy(kernel::HostPtr(at + kLabelAt), kRecompLabel, sizeof(kRecompLabel));
        return at;
    }();
    return base;
}

// the text in guest memory at that scratch slot, cut to what a list cell holds
uint32_t GuestText(uint32_t slot, const std::string& english) {
    uint32_t at = Scratch() + slot;
    std::string text = game::GameText(english);
    size_t length = std::min<size_t>(text.size(), kMaxText - 1);
    std::memcpy(kernel::HostPtr(at), text.data(), length);
    G<char>(at + uint32_t(length)) = 0;
    return at;
}

struct Rect {
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
};

Rect RectOf(uint32_t widget) {
    return {G<int16_t>(widget + kRect), G<int16_t>(widget + kRect + 2), G<int16_t>(widget + kRect + 4),
            G<int16_t>(widget + kRect + 6)};
}

uint32_t PauseWidget(X86Context& ctx, uint32_t player, uint32_t sub) {
    return kernel::CallGuest(ctx, kSendToSub, {player, kPauseWidgets, sub, kPointer, 0, 0});
}

uint32_t SendToList(X86Context& ctx, uint32_t player, uint32_t message, uint32_t a = 0, uint32_t b = 0) {
    return kernel::CallGuest(ctx, kSendToSub, {player, kPauseWidgets, kList, message, a, b});
}

// The tab, made as the loader makes a widget: made, event slots cleared, SCORE's messages, finished.

uint32_t MakeTab(X86Context& ctx, uint32_t record, const std::vector<Message>& sent) {
    uint32_t tab = kernel::CallGuest(ctx, kRecordMessage, {record, kMakeWidget, Scratch() + kDefAt, 0});
    if (!tab) {
        LOGE("pause: the OPTIONS tab was not made");
        return 0;
    }
    for (uint32_t i = 0; i < kEventSlotCount; i++) kernel::W32(tab + kEventSlots + i * 4, 0);
    for (const Message& m : sent) {
        if (m.id == kSetLabel) {
            kernel::CallGuest(ctx, kPostMessage, {tab, kSetLabel, Scratch() + kLabelAt, 0});
        } else {
            kernel::CallGuest(ctx, kPostMessage, {tab, m.id, m.a, m.b});
        }
    }
    kernel::CallGuest(ctx, kRecordMessage, {record, kFinishWidget, tab, 0});
    kernel::CallGuest(ctx, kPageMessage, {R32(record + kRecordPage), kFinishWidget, tab, 1});
    return tab;
}

struct TabLabel {
    uint32_t tab;
    float width;
};

float LabelWidth(X86Context& ctx, uint32_t tab) {
    uint32_t label = tab + kTabLabel;
    uint32_t text = R32(label + kLabelText);
    uint32_t id = R32(label + kLabelStringId);
    if (id != kNoStringId) text = kernel::CallGuest(ctx, kStringText, {id, 0, 0});
    uint32_t size = Scratch() + kSizeAt;
    G<float>(size) = 0.0f;
    if (text) kernel::CallGuest(ctx, kMeasureText, {text, R32(label + kLabelFont), size, 0, 0xFFFFFFFF});
    return G<float>(size);
}

// the shown tabs left to right, OPTIONS last
std::vector<TabLabel> ShownTabs(X86Context& ctx, uint32_t player) {
    std::vector<TabLabel> tabs;
    for (uint32_t sub : kTabs) {
        uint32_t tab = PauseWidget(ctx, player, sub);
        if (tab && !(G<uint8_t>(tab + kFlags) & kHidden)) tabs.push_back({tab, LabelWidth(ctx, tab)});
    }
    return tabs;
}

// The tabs side by side about the frame's middle, as many as are shown: the mission's five, the multiplayer's four
// (it has no OBJECTIVES, and moves the tabs as it opens). A tab's label is drawn in the middle of its rect, so each
// rect is its label and a gap, reaching to the next.
void LayOutTabs(X86Context& ctx, uint32_t player) {
    std::vector<TabLabel> tabs = ShownTabs(ctx, player);
    bool recomp_last = tabs.size() >= 2 && R32(tabs.back().tab + kSub) == kRecompTab;
    if (!recomp_last) return;
    float labels = 0.0f;
    for (const TabLabel& t : tabs) labels += t.width;
    float count = float(tabs.size());
    float gap = std::clamp((kTabsWidest - labels) / count, 0.0f, kTabSpace);
    float x = kFrameMiddle - (labels + gap * count) / 2;
    for (const TabLabel& t : tabs) {
        int16_t left = int16_t(std::lround(x));
        x += t.width + gap;
        // a pixel short of the next: 0x734D0 moves left only onto a tab ending before the one it leaves
        G<int16_t>(t.tab + kRect) = left;
        G<int16_t>(t.tab + kRect + 4) = int16_t(std::lround(x) - left - 1);
    }
}

// A legend is parts two spaces apart, each "~" and a button then its label; prompts.cpp names the keys.

constexpr char kPartGap[] = "  ";

bool OwnButton(char code) { return code == 'A' || code == 'B' || code == 'S'; }

void AddStockParts(std::vector<std::string>& parts, std::string_view text) {
    for (size_t at = 0; at < text.size();) {
        size_t end = std::min(text.find(kPartGap, at), text.size());
        std::string_view part = text.substr(at, end - at);
        at = end + 2;
        if (part.size() < 2 || part[0] != '~' || OwnButton(part[1])) continue;
        auto same = [&](const std::string& p) { return p[1] == part[1]; };
        if (std::none_of(parts.begin(), parts.end(), same)) parts.emplace_back(part);
    }
}

void LatchStockParts(X86Context& ctx) {
    g_tab.stock_parts.clear();
    for (uint32_t id : kStockLegends) {
        uint32_t text = kernel::CallGuest(ctx, kStringText, {id, 0, 0});
        if (!text) continue;
        const char* host = static_cast<const char*>(kernel::HostPtr(text));
        std::string_view legend(host, strnlen(host, kMaxText));
        AddStockParts(g_tab.stock_parts, legend);
    }
}

// first, the stock parts, then last; on the rows left and right change a value, so no part of theirs
std::string JoinLegend(const char* first, const char* last, bool rows) {
    std::string legend = first;
    for (const std::string& part : g_tab.stock_parts) {
        if (rows && part[1] == 'H') continue;
        legend += kPartGap + part;
    }
    return legend + kPartGap + last;
}

// selected: the row on a section's rows; description: the achievement's on their list
std::string Legend(const Row* selected, const std::string& description) {
    if (g_tab.pages.level() == Level::Categories) return JoinLegend("~A Select", "~S Continue", false);
    Level level = g_tab.pages.level();
    bool lists = level == Level::Sections || level == Level::Confirm || level == Level::Extra;
    if (lists) return JoinLegend("~A Select", "~B Back", false);
    if (level == Level::Achievements) return description + kPartGap + "~B Back";
    if (app::CapturingPad()) return "Press a controller button to bind, Escape cancels";
    if (app::Capturing()) return "Press a key or mouse button to bind, Escape cancels";
    if (selected && selected->kind == Kind::Bind) return JoinLegend("~A Change key", "~B Back", true);
    if (selected && selected->kind == Kind::PadBind) return JoinLegend("~A Change button", "~B Back", true);
    return JoinLegend("~H Change", "~B Back", true);
}

// Showing the page.

// up and down stay with the tab's list, else they moved the cursor off the row; on OPTIONS' rows left and right
// change a value instead of moving to the next tab
void ApplyNav() {
    if (!g_tab.page) return;
    bool rows = g_tab.shown && g_tab.pages.level() == Level::Rows;
    kernel::W32(g_tab.page + kPageNav, rows ? kNoNav : kSidewaysNav);
}

void SetCell(X86Context& ctx, uint32_t player, uint32_t row, uint32_t column, const std::string& text) {
    SendToList(ctx, player, kSetCell, row << 16 | column, GuestText(kTextAt, text));
}

// shown, emptied and laid out in columns
void ResetList(X86Context& ctx, uint32_t player) {
    uint32_t list = PauseWidget(ctx, player, kList);
    if (list) {
        G<uint8_t>(list + kListWraps) = 0;
        kernel::W32(list + kListFirstRow, 0);  // the clear's range reset needs it
    }
    SendToList(ctx, player, kRowHeight, kLineHeight);
    SendToList(ctx, player, kSetFlags, 0);
    SendToList(ctx, player, kClearRows);
    SendToList(ctx, player, kColumnWidth, kArrowColumn, kArrowWidth);
    SendToList(ctx, player, kAddColumn, kLabelWidth, kAlignLeft);
    SendToList(ctx, player, kAddColumn, kValueWidth, kAlignLeft);
    SendToList(ctx, player, kColumnAlign, kValueColumn, kAlignValue);
}

void UpdateLegend(X86Context& ctx, uint32_t player, const Row* selected, const std::string& description) {
    std::string legend = Legend(selected, description);
    if (legend == g_tab.legend) return;
    g_tab.legend = legend;
    kernel::CallGuest(ctx, kSendToId, {player, kLegendId, kSetLabel, GuestText(kLegendAt, legend), 0});
}

// the level's lines, at the line it remembers
void ApplyLevel(X86Context& ctx, uint32_t player) {
    ResetList(ctx, player);
    std::vector<app::RecompPages::Line> lines = g_tab.pages.Lines();
    g_tab.values.clear();
    for (const app::RecompPages::Line& line : lines) {
        uint32_t index = SendToList(ctx, player, kAddRow, 0, 0);
        SetCell(ctx, player, index, kLabelColumn, line.label);
        if (!line.value.empty()) SetCell(ctx, player, index, kValueColumn, line.value);
        g_tab.values.push_back(line.value);
    }
    int first = g_tab.pages.FirstSelectable();
    int last = std::max(int(lines.size()) - 1, first);
    SendToList(ctx, player, kSelectRow, uint32_t(std::clamp(g_tab.pages.line(), first, last)));
    // after the pick, which the first row would refuse while the first line is selected
    uint32_t list = PauseWidget(ctx, player, kList);
    if (list) {
        kernel::W32(list + kListFirstRow, uint32_t(first));
        G<uint8_t>(list + kListLoops) = 1;
    }
    UpdateLegend(ctx, player, nullptr, g_tab.pages.Description(g_tab.pages.line()));
    ApplyNav();
}

// CHECKPOINTS among the categories while a mission's level is up
void SetCheckpoints(X86Context& ctx) {
    std::vector<app::RecompPages::Line> checkpoints = game::CheckpointLines(ctx);
    static int logged = 0;
    if (logged++ < 16) LOGR("checkpoints: %zu lines for the OPTIONS tab", checkpoints.size());
    // the label first: the arguments go right to left here, and the move would leave the lines empty
    std::string label = checkpoints.empty() ? "" : kCheckpointsLabel;
    g_tab.pages.SetExtra(std::move(label), std::move(checkpoints));
}

void ShowTab(X86Context& ctx, uint32_t player, bool shown) {
    g_tab.shown = shown;
    if (shown) {
        g_tab.legend.clear();  // the stock tabs wrote the bar
        if (g_tab.pages.level() == Level::Categories) SetCheckpoints(ctx);  // the tab may have been made since
        g_tab.pages.Top();
        ApplyLevel(ctx, player);
    } else {
        // the stock tabs share the list
        uint32_t list = PauseWidget(ctx, player, kList);
        if (list) G<uint8_t>(list + kListLoops) = 0;
    }
    ApplyNav();
}

// the pause opened: the categories again, the stock directions back
void OpenTab(X86Context& ctx, uint32_t player, uint32_t page) {
    bool fresh = page != g_tab.page;
    g_tab.page = page;
    bool back = std::exchange(g_tab.away, false) && !fresh;  // from the achievements' page, the focus still the list's
    if (!back) g_tab.pages.Open();
    SetCheckpoints(ctx);
    LatchStockParts(ctx);
    LayOutTabs(ctx, player);
    uint32_t focus = R32(page + kPageFocus);
    bool focused = focus && R32(focus + kId) == kPauseWidgets && R32(focus + kSub) == kRecompTab;
    ShowTab(ctx, player, focused || back);
}

// Input.

void PlayStep(X86Context& ctx, int step) { kernel::CallGuest(ctx, kPlaySound, {step < 0 ? kSoundLower : kSoundHigher}); }

void Press(X86Context& ctx, uint32_t player) {
    if (g_tab.pressed_frame == g_tab.frame || app::BindingHeld()) return;
    g_tab.pressed_frame = g_tab.frame;
    int line = int(SendToList(ctx, player, kSelectedRow));
    Pressed pressed = g_tab.pages.Press(line);
    if (pressed == Pressed::Opened || pressed == Pressed::Restored) ApplyLevel(ctx, player);
    if (pressed == Pressed::Stepped) PlayStep(ctx, 1);
    if (pressed == Pressed::Photo) game::RequestPhotoMode();
    if (pressed == Pressed::Achievements) {
        g_tab.away = true;
        game::OpenAchievementsScreen(ctx, player);
    }
    if (pressed == Pressed::Picked) game::LoadCheckpoint(ctx, player, g_tab.pages.picked());
}

// B goes a level up; false on the categories, where it does what it always did
bool BackOut(X86Context& ctx, uint32_t player) {
    if (!g_tab.shown || g_tab.pages.level() == Level::Categories) return false;
    if (!app::BindingHeld() && g_tab.pages.Back()) ApplyLevel(ctx, player);
    return true;
}

bool ActionDown(X86Context& ctx, uint32_t port, uint32_t action) {
    return (kernel::CallGuest(ctx, kReadAction, {port, action, kPressedOrRepeating}) & 0xFFFF) != 0;
}

// the values as they are now, a key capture's end and the F10 panel's changes among them
void UpdateValues(X86Context& ctx, uint32_t player) {
    std::vector<app::RecompPages::Line> lines = g_tab.pages.Lines();
    for (size_t i = 0; i < lines.size() && i < g_tab.values.size(); i++) {
        if (lines[i].value == g_tab.values[i]) continue;
        g_tab.values[i] = lines[i].value;
        SetCell(ctx, player, uint32_t(i), kValueColumn, lines[i].value);
    }
}

void FollowShortcut(X86Context& ctx, uint32_t player) {
    if (!g_tab.shown) {
        game::RestMenuCursor(kRecords + (player & 0xFF) * kRecordSize, PauseWidget(ctx, player, kRecompTab));
        return;
    }
    g_shortcut.wanted = false;
    SetCheckpoints(ctx);
    g_tab.pages.OpenExtra();
    ApplyLevel(ctx, player);
}

void UpdateTab(X86Context& ctx, uint32_t player) {
    g_tab.frame++;
    if (g_shortcut.wanted) FollowShortcut(ctx, player);
    if (g_tab.shown && g_tab.pages.level() == Level::Achievements) {
        int line = int(SendToList(ctx, player, kSelectedRow));
        UpdateLegend(ctx, player, nullptr, g_tab.pages.Description(line));
        return;
    }
    if (!g_tab.shown || g_tab.pages.level() != Level::Rows) return;
    uint32_t port = G<uint16_t>(kRecords + (player & 0xFF) * kRecordSize + kRecordPort);
    int step = int(ActionDown(ctx, port, kRight)) - int(ActionDown(ctx, port, kLeft));
    int line = int(SendToList(ctx, player, kSelectedRow));
    if (step && !app::BindingHeld() && g_tab.pages.Step(line, step)) PlayStep(ctx, step);
    UpdateValues(ctx, player);
    UpdateLegend(ctx, player, g_tab.pages.RowAt(line), {});
}

// MISSION's choices.

uint32_t SendToChoices(X86Context& ctx, uint32_t player, uint32_t message, uint32_t a = 0, uint32_t b = 0) {
    return kernel::CallGuest(ctx, kSendToSub, {player, kPauseWidgets, kChoices, message, a, b});
}

// the handlers set the rows' height as the page opens and as MISSION takes the focus
void FitChoices(X86Context& ctx, uint32_t player) {
    if (g_choices.added) SendToChoices(ctx, player, kRowHeight, kChoiceHeight);
}

// the stock choices are written with a space after each letter
std::string Spaced(const std::string& text) {
    std::string spaced;
    for (char c : text) spaced += spaced.empty() ? std::string(1, c) : std::string{' ', c};
    return spaced;
}

// the stock rows' texts, in order
std::vector<std::string> ChoiceTexts(uint32_t list) {
    std::vector<std::string> texts;
    uint32_t link = R32(list + kListRows);
    uint32_t row = link ? link - R32(list + kListLinkAt) * 4 : 0;
    for (; row && texts.size() < kStockChoices; row = R32(row)) {
        const char* text = static_cast<const char*>(kernel::HostPtr(row + kRowText));
        texts.emplace_back(text, strnlen(text, kMaxText - 1));
    }
    return texts;
}

void SetChoice(X86Context& ctx, uint32_t player, uint32_t row, const std::string& text) {
    uint32_t at = Scratch() + kTextAt;
    std::memcpy(kernel::HostPtr(at), text.c_str(), text.size() + 1);
    SendToChoices(ctx, player, kSetCell, row << 16, at);
}

// the page opened with the stock choices: one more row, the texts after CONTINUE a row down
void AddChoice(X86Context& ctx, uint32_t player) {
    g_choices = {};
    uint32_t list = PauseWidget(ctx, player, kChoices);
    constexpr uint32_t kCentred = 3;
    if (list && game::LanMatchOn() && R32(list + kListRowCount) == kStockChoices) {
        std::vector<std::string> texts = ChoiceTexts(list);
        if (texts.size() != kStockChoices) return;
        SendToChoices(ctx, player, kClearRows);
        SendToChoices(ctx, player, kColumnAlign, 0, kCentred);
        for (uint32_t row = 0; row < 2; row++) {
            SendToChoices(ctx, player, kAddRow, 0, 0);
            SetChoice(ctx, player, row, texts[row * 2]);
        }
        g_choices.together = true;
        return;
    }
    if (list && game::LanMatchOn() && R32(list + kListRowCount) == 2) {  // come back to from a page of ours: still as made above
        g_choices.together = true;
        return;
    }
    if (!list || game::CheckpointLines(ctx).empty()) return;
    if (R32(list + kListRowCount) == kStockChoices) {
        std::vector<std::string> texts = ChoiceTexts(list);
        if (texts.size() != kStockChoices) return;
        if (texts[kStockRestart] == Spaced(kRestartLabel)) texts[kStockRestart] = Spaced(kLevelChoiceLabel);
        G<uint8_t>(list + kListWraps) = 0;
        SendToChoices(ctx, player, kAddRow, 0, 0);
        for (uint32_t i = kCheckpointChoice; i < kStockChoices; i++) SetChoice(ctx, player, i + 1, texts[i]);
        SetChoice(ctx, player, kCheckpointChoice, Spaced(game::GameText(kCheckpointChoiceLabel)));
    }
    g_choices.added = R32(list + kListRowCount) == kStockChoices + 1;
    std::vector<std::string> shown = ChoiceTexts(list);
    g_choices.renamed = g_choices.added && shown[kStockRestart + 1] == Spaced(kLevelChoiceLabel);
    FitChoices(ctx, player);
}

// before the handlers take a press on the choices
void LatchChoice(X86Context& ctx, uint32_t player) {
    uint32_t row = SendToChoices(ctx, player, kSelectedRow) & 0xFF;
    if (g_choices.together) {
        g_choices.stock_row = row * 2;
        return;
    }
    g_choices.checkpoint = row == kCheckpointChoice;
    g_choices.stock_row = row > kCheckpointChoice ? row - 1 : row;
}

// and after: RESTART's question, about the checkpoint or the level
void AskChoice(X86Context& ctx, uint32_t player) {
    bool level = g_choices.renamed && !g_choices.checkpoint && g_choices.stock_row == kStockRestart;
    g_choices.stock_row = kNoRow;
    if (!g_choices.checkpoint && !level) return;
    uint32_t text = GuestText(kQuestionAt, level ? kLevelQuestion : kCheckpointQuestion);
    kernel::CallGuest(ctx, kSendToSub, {player, kPauseWidgets, kQuestion, kSetLabel, text, 0});
}

// yes to the checkpoint's question
bool CheckpointAnswered(X86Context& ctx, uint32_t player) {
    if (!g_choices.added || !g_choices.checkpoint) return false;
    uint32_t answer = kernel::CallGuest(ctx, kSendToSub, {player, kPauseWidgets, kAnswers, kSelectedRow, 0, 0});
    if ((answer & 0xFF) != kYes) return false;
    g_choices.checkpoint = false;
    game::LoadCheckpoint(ctx, player, 0);
    return true;
}

// a widget of the page by its id and sub, without the guest's code
uint32_t FindPauseWidget(uint32_t page, uint32_t sub) {
    uint32_t w = R32(page + kPageWidgets);
    if (w) w -= R32(page + kPageLink) * 4;
    for (; w; w = R32(w)) {
        if (R32(w + kId) == kPauseWidgets && R32(w + kSub) == sub) return w;
    }
    return 0;
}

}  // namespace

void game::RequestCheckpointsPage() { g_shortcut_asked = true; }

void game::CheckpointsKeyFrame(X86Context& ctx, float* values) {
    constexpr int kStart = 30, kAny = 25;
    constexpr uint32_t kCutscene = 0x1F6678;  // the number of the one that plays: START would skip it
    const bool asked = g_shortcut_asked.exchange(false);
    if (g_shortcut.wanted && ++g_shortcut.waited > kShortcutFrames) g_shortcut.wanted = false;
    if (!asked || g_shortcut.wanted || game::PhotoActive() || app::BindingHeld()) return;
    const uint32_t page = R32(kRecords + kRecordPage);
    const bool paused = page && R32(page + kId) == kPauseId;
    if (paused && g_tab.shown && g_tab.pages.level() == Level::Extra) {  // up already: back to the game
        values[kStart] = values[kAny] = 1.0f;
        return;
    }
    if (paused ? !g_tab.shown && game::PauseGoesBack() : page || R32(kCutscene) || !game::CanSave()) return;  // a question is up, or no play
    const X86Context before = ctx;
    const bool none = game::CheckpointLines(ctx).empty();
    ctx = before;
    if (none) return;
    g_shortcut = {true, 0};
    if (!paused) values[kStart] = values[kAny] = 1.0f;
}

bool game::PauseGoesBack() {
    uint32_t page = R32(kRecords + kRecordPage);
    if (!page) return false;
    if (R32(page + kId) != kPauseId) return true;
    if (g_tab.shown) return g_tab.pages.level() != Level::Categories;
    uint32_t answers = FindPauseWidget(page, kAnswers);  // a question is up
    return answers && !(G<uint8_t>(answers + kFlags) & kHidden);
}

// a message to a widget of the page, cdecl (player, id, sub, message, a, b)
X86_EXTERN_FUNC(__imp__sub_000728F0);
X86_FUNC(sub_000728F0) {
    bool asks = g_choices.stock_row != kNoRow && R32(ctx.esp + 8) == kPauseWidgets &&
                R32(ctx.esp + 12) == kChoices && R32(ctx.esp + 16) == kSelectedRow;
    if (asks) {
        kernel::Return(ctx, g_choices.stock_row, 0);
        return;
    }
    __imp__sub_000728F0(ctx, base);
}

void game::LatchScoreTab(uint32_t record, uint32_t def, uint32_t widget) {
    uint32_t page = R32(record + kRecordPage);
    bool pause = page && R32(page + kId) == kPauseId;
    bool score = widget && R32(def + kDefId) == kPauseWidgets && R32(def + kDefSub) == kScoreTab;
    if (!pause || !score) return;
    std::memcpy(kernel::HostPtr(Scratch() + kDefAt), kernel::HostPtr(def), kDefSize);
    g_score = {widget, {}};
}

void game::LatchScoreMessage(uint32_t widget, uint32_t message, uint32_t a, uint32_t b) {
    if (widget && widget == g_score.widget) g_score.sent.push_back({message, a, b});
}

// SCORE's definition at the next sub, a gap to its right; the multiplayer layout moves it again on open
void game::EnsureRecompTab(X86Context& ctx, uint32_t record, uint32_t finished) {
    if (!finished || finished != g_score.widget) return;
    Score score = std::move(g_score);
    g_score = {};
    uint32_t def = Scratch() + kDefAt;
    kernel::W32(def + kDefSub, kRecompTab);
    G<int16_t>(def + kDefX) = int16_t(G<int16_t>(def + kDefX) + G<int16_t>(def + kDefW) + kTabGap);
    g_tab = {};
    MakeTab(ctx, record, score.sent);
}

// the pause page's handler, cdecl (player, page, page id, message, a, b)
X86_EXTERN_FUNC(__imp__sub_00080030);
X86_FUNC(sub_00080030) {
    uint32_t player = R32(ctx.esp + 4);
    uint32_t page = R32(ctx.esp + 8);
    uint32_t message = R32(ctx.esp + 16);
    uint32_t answer = R32(ctx.esp + 24);
    if (message == kBackOut && answer && BackOut(ctx, player)) {
        kernel::W32(answer, kKeepPage);
        kernel::Return(ctx, 1, 0);
        return;
    }
    bool custom = game::CustomLayoutChosen(player);
    __imp__sub_00080030(ctx, base);
    uint32_t result = ctx.eax;
    if (message == kOpened) game::AddCustomLayout(ctx, player, custom);
    if (message == kOpened) AddChoice(ctx, player);
    if (message == kOpened) OpenTab(ctx, player, page);
    if (message == kUpdate) UpdateTab(ctx, player);
    if (message == kUpdate) game::UpdateCustomLayout(ctx, player);
    ctx.eax = result;
}

// the pause widgets' handler, cdecl (player, widget, id, message, a, b)
X86_EXTERN_FUNC(__imp__sub_00080590);
X86_FUNC(sub_00080590) {
    uint32_t player = R32(ctx.esp + 4);
    uint32_t widget = R32(ctx.esp + 8);
    uint32_t message = R32(ctx.esp + 16);
    uint32_t sub = R32(widget + kSub);
    // the list focused would hide with the tabs' contents
    if (message == kFocused && g_tab.shown && sub == kList) {
        kernel::Return(ctx, 1, 0);
        return;
    }
    if (message == kPressed && sub == kAnswers && CheckpointAnswered(ctx, player)) {
        kernel::Return(ctx, 1, 0);
        return;
    }
    bool chooses = message == kPressed && sub == kChoices && (g_choices.added || g_choices.together);
    if (chooses) LatchChoice(ctx, player);
    bool custom = game::CustomLayoutChosen(player);
    __imp__sub_00080590(ctx, base);
    uint32_t result = ctx.eax;
    if (chooses) AskChoice(ctx, player);
    if (message == kFocused && sub == kMissionTab) FitChoices(ctx, player);
    if (message == kFocused) ShowTab(ctx, player, sub == kRecompTab);
    if (message == kFocused && sub == kControlsTab) game::ShowCustomLayout(ctx, player, custom);
    bool ours = sub == kRecompTab || sub == kList;
    if (message == kPressed && g_tab.shown && ours) Press(ctx, player);
    ctx.eax = result;
}

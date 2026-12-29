// Achievements and Quit on the main menu, under CODENAMES. The first opens its page; QUIT asks with the game's
// own popup whether to exit, and closes the game on yes. The stock buttons move up and closer together so the
// five stay clear of the description text below them.
//
// The menu loader (0x93AF9) makes a widget from its definition, clears its event animation slots, sends it the
// file's property messages (style, label string, colours), then finishes it. They are made the same way when
// CODENAMES is finished, with CODENAMES' properties and their own labels.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstring>
#include <iterator>
#include <string>
#include <vector>

#include "app/app.h"
#include "common/menu.h"
#include "common/save_keep.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/achievements_screen.h"
#include "game/bots_screen.h"
#include "game/cheats_screen.h"
#include "game/dossier.h"
#include "game/driving_start.h"
#include "game/lan_lobby.h"
#include "game/lan_screen.h"
#include "game/av_films.h"
#include "game/match_music.h"
#include "game/main_menu.h"
#include "game/options_label.h"
#include "game/options_menu.h"
#include "game/pc_fighters.h"
#include "game/weapon_sets.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMainMenuId = 0x40000002;
constexpr uint32_t kFirstButtonId = 0x10000002;  // NightFire, Multiplayer, Codenames
constexpr uint32_t kLastButtonId = 0x10000004;
constexpr uint32_t kQuitId = 0x10000005;
constexpr uint32_t kAchievementsId = 0x10000007;

// menu records, one a player: +0x1BC the page taking input, and the one widgets are made for
constexpr uint32_t kRecords = 0x25F1D0;
constexpr uint32_t kRecordSize = 0x1D8;
constexpr uint32_t kRecordMessage = 0x92C40;
constexpr uint32_t kRecordPage = 0x1BC;
constexpr uint32_t kShowPage = 0x44;      // (id, how)
constexpr uint32_t kGoBack = 0x5F;
constexpr uint32_t kMakeWidget = 0x42;    // (definition): make a widget on that page
constexpr uint32_t kFinishWidget = 0x51;  // (widget): the loader is done with it
// widget and page messages, (widget, message, a, b); a page is told of a finished widget too
constexpr uint32_t kPostMessage = 0x72630;
constexpr uint32_t kPageMessage = 0x95820;
constexpr uint32_t kSetLabel = 0x18;  // (text, string id): the text when given, else the string
constexpr uint32_t kPressed = 0x4B;   // page message (button, 0), as 0x70FE0 posts it
constexpr uint32_t kOpened = 0x4C;    // page handler messages: the page is made
constexpr uint32_t kUpdate = 0x50;    // and each frame
// widgets and pages
constexpr uint32_t kId = 0x18;
constexpr uint32_t kParent = 0x0C;
constexpr uint32_t kPageFocus = 0xAC;
constexpr uint32_t kEventSlots = 0x7C;  // animations played on focus, press and the like
constexpr uint32_t kEventSlotCount = 6;

// the description box under the buttons, as 0x95990 finds it
constexpr uint32_t kDescriptionBox = 0x25FC18;

// the popup the pause menu asks with (player, text, value, with a choice, alternate choice): A answers 3, B 4
constexpr uint32_t kAsk = 0x75FB0;
constexpr uint32_t kTakeAnswer = 0x761A0;  // (value out or 0): the answer once, 0 while none
constexpr uint32_t kAnswerYes = 3;

// widget definition, as 0x70D40 reads it
constexpr uint32_t kDefSize = 0x24;
constexpr uint32_t kDefId = 0x00;
constexpr uint32_t kDefY = 0x1A;  // s16, from the page's top
constexpr uint32_t kDefH = 0x1E;  // s16
constexpr int16_t kRowPitch = 26;  // the game's is 32, too much for five
// up and down only go to a button clear of the one they leave (0x734D0), so a row ends before the next
constexpr int16_t kRowHeight = kRowPitch - 1;
constexpr int16_t kRowCloser = 32 - kRowPitch;
constexpr int16_t kLift = 32;  // the first button's, just under the logo

// the added buttons, top to bottom
struct Added {
    uint32_t id;
    const char* label;
    const char* description;
};
constexpr Added kAdded[] = {
    {kAchievementsId, "Achievements", "See what you have unlocked."},
    {kQuitId, "Quit", "Exit the game."},
};
constexpr uint32_t kAddedCount = uint32_t(std::size(kAdded));
constexpr char kQuitQuestion[] = "Are you sure you want to exit?";

// guest memory: a lifted definition, the added buttons' definitions, then the texts in the game's language
constexpr uint32_t kTextSize = 128;
constexpr uint32_t kLiftedAt = 0;
constexpr uint32_t kDefsAt = kDefSize;
constexpr uint32_t kLabelsAt = kDefsAt + kDefSize * kAddedCount;
constexpr uint32_t kDescriptionsAt = kLabelsAt + kTextSize * kAddedCount;
constexpr uint32_t kQuestionAt = kDescriptionsAt + kTextSize * kAddedCount;
constexpr uint32_t kScratchSize = kQuestionAt + kTextSize;

struct Message {
    uint32_t id;
    uint32_t a;
    uint32_t b;
};

// CODENAMES while the loader works on it, and what it was sent
struct Codenames {
    uint32_t widget = 0;
    std::vector<Message> sent;
};
Codenames g_codenames;
save::Keep g_keep{g_codenames};
bool g_asking = false;
bool g_quitting = false;

void PutText(uint32_t at, const char* english) {
    std::string text = game::GameText(english).substr(0, kTextSize - 1);
    std::memcpy(kernel::HostPtr(at), text.c_str(), text.size() + 1);
}

uint32_t Scratch() {
    static const uint32_t base = [] {
        uint32_t at = mem::AllocSystem(kScratchSize);
        for (uint32_t i = 0; i < kAddedCount; i++) {
            PutText(at + kLabelsAt + i * kTextSize, kAdded[i].label);
            PutText(at + kDescriptionsAt + i * kTextSize, kAdded[i].description);
        }
        PutText(at + kQuestionAt, kQuitQuestion);
        return at;
    }();
    return base;
}

bool StockButton(uint32_t id) { return id >= kFirstButtonId && id <= kLastButtonId; }

bool BuildingMainMenu(uint32_t record) {
    uint32_t page = R32(record + kRecordPage);
    return page && R32(page + kId) == kMainMenuId;
}

// the definition with its row moved up and closer to the first, in guest memory the widget is made from
uint32_t Lifted(uint32_t def) {
    uint32_t copy = Scratch() + kLiftedAt;
    std::memcpy(kernel::HostPtr(copy), kernel::HostPtr(def), kDefSize);
    uint32_t row = R32(def + kDefId) - kFirstButtonId;
    G<int16_t>(copy + kDefY) = int16_t(G<int16_t>(copy + kDefY) - kLift - kRowCloser * int16_t(row));
    G<int16_t>(copy + kDefH) = kRowHeight;
    return copy;
}

// CODENAMES' definition, each button a row lower; their labels come with the messages
void LatchDefinitions(uint32_t codenames_def) {
    for (uint32_t i = 0; i < kAddedCount; i++) {
        uint32_t def = Scratch() + kDefsAt + i * kDefSize;
        std::memcpy(kernel::HostPtr(def), kernel::HostPtr(codenames_def), kDefSize);
        kernel::W32(def + kDefId, kAdded[i].id);
        G<int16_t>(def + kDefY) = int16_t(G<int16_t>(def + kDefY) + kRowPitch * int16_t(i + 1));
    }
}

// as the loader makes a widget: made, event slots cleared, the file's messages, finished
void MakeButton(X86Context& ctx, uint32_t record, uint32_t index, const std::vector<Message>& sent) {
    uint32_t def = Scratch() + kDefsAt + index * kDefSize;
    uint32_t button = kernel::CallGuest(ctx, kRecordMessage, {record, kMakeWidget, def, 0});
    if (!button) {
        LOGE("main menu: the %s button was not made", kAdded[index].label);
        return;
    }
    for (uint32_t i = 0; i < kEventSlotCount; i++) kernel::W32(button + kEventSlots + i * 4, 0);
    for (const Message& m : sent) {
        if (m.id == kSetLabel) {
            kernel::CallGuest(ctx, kPostMessage, {button, kSetLabel, Scratch() + kLabelsAt + index * kTextSize, 0});
        } else {
            kernel::CallGuest(ctx, kPostMessage, {button, m.id, m.a, m.b});
        }
    }
    kernel::CallGuest(ctx, kRecordMessage, {record, kFinishWidget, button, 0});
    kernel::CallGuest(ctx, kPageMessage, {R32(record + kRecordPage), kFinishWidget, button, 1});
}

void AskToQuit(X86Context& ctx, uint32_t page) {
    uint32_t player = (R32(page + kParent) - kRecords) / kRecordSize;
    g_asking = true;
    kernel::CallGuest(ctx, kAsk, {player, Scratch() + kQuestionAt, 0, 1, 0});
}

void Quit() {
    if (g_quitting) return;
    g_quitting = true;
    LOGR("quit: closing the window");
    PostMessageW(static_cast<HWND>(app::Window()), WM_CLOSE, 0, 0);
}

}  // namespace

bool game::QuestionAsked() { return g_asking || LanLobbyAsks() || CheatWarningUp(); }

// a menu record's message handler, cdecl (record, message, a, b)
X86_EXTERN_FUNC(__imp__sub_00092C40);
X86_FUNC(sub_00092C40) {
    uint32_t record = R32(ctx.esp + 4);
    uint32_t message = R32(ctx.esp + 8);
    uint32_t a = R32(ctx.esp + 12);
    // whatever takes the menus off the weapons' page takes its overlay along, not a moment after
    struct Leaving {
        uint32_t record;
        bool shown = game::ShowsWeaponSets(record);
        ~Leaving() {
            if (shown && !game::ShowsWeaponSets(record)) game::LeaveWeaponSetPage();
        }
    } leaving{record};
    // SECRET UNLOCKS shows the list of the codes while the keyboard and mouse play, not as the loader makes the pages
    bool opens = message == kShowPage && !R32(ctx.esp + 16);
    // never as the loader makes a page and shows it for its widgets to go in: a guest's scenario page, made again after a
    // match, came out empty, with its widgets on the character page, and crashed the game once it was opened
    constexpr uint32_t kLoading = 0x08;
    if (message == kShowPage && !(R32(ctx.esp + 16) & kLoading)) kernel::W32(ctx.esp + 12, game::LanPage(a));
    if (opens && game::ShowCheatsInstead(ctx, record, a)) return kernel::Return(ctx, 0, 0);
    if (message == kShowPage && game::ShowBotsInstead(ctx, record, a, R32(ctx.esp + 16))) return kernel::Return(ctx, 0, 0);
    if (message == kGoBack && game::LeaveBot(ctx, record)) return kernel::Return(ctx, 0, 0);
    if (message == kGoBack && game::HostKeepsGame(ctx, record)) return kernel::Return(ctx, 0, 0);
    if (message == kGoBack && game::AchievementsBackToMenu(ctx, record)) return kernel::Return(ctx, 0, 0);
    if (message == kGoBack) game::RulesPageMessage(ctx, record, message, a, R32(ctx.esp));
    bool finished = message == kFinishWidget && a && a == g_codenames.widget;
    if (finished) {
        __imp__sub_00092C40(ctx, base);
        Codenames codenames = std::move(g_codenames);
        g_codenames = {};
        for (uint32_t i = 0; i < kAddedCount; i++) MakeButton(ctx, record, i, codenames.sent);
        game::MakeOptionsLabel(ctx, record);
        game::LoadAchievementImages(ctx);
        return;
    }
    bool stock = message == kMakeWidget && a && StockButton(R32(a + kDefId)) && BuildingMainMenu(record);
    if (!stock) {
        if (message == kMakeWidget && a) kernel::W32(ctx.esp + 12, game::ModsRowDefinition(record, a));
        __imp__sub_00092C40(ctx, base);
        // the pause menu's OPTIONS tab is made the same way, from SCORE (options_menu.cpp)
        if (message == kMakeWidget && a) game::LatchScoreTab(record, a, ctx.eax);
        if (message == kFinishWidget && a) game::EnsureRecompTab(ctx, record, a);
        if (message == kFinishWidget && a) game::AddSixthRow(ctx, record, a);
        if (message == kOpened) game::RulesPageMessage(ctx, record, message, a, 0);
        return;
    }
    uint32_t id = R32(a + kDefId);
    uint32_t lifted = Lifted(a);
    kernel::W32(ctx.esp + 12, lifted);
    __imp__sub_00092C40(ctx, base);
    if (id != kLastButtonId || !ctx.eax) return;
    LatchDefinitions(lifted);
    g_codenames = {ctx.eax, {}};
}

// a widget's message, cdecl (widget, message, a, b): CODENAMES' are kept for the added buttons, and one of
// those pressed on the main menu does its thing
X86_EXTERN_FUNC(__imp__sub_00072630);
X86_FUNC(sub_00072630) {
    uint32_t widget = R32(ctx.esp + 4);
    uint32_t message = R32(ctx.esp + 8);
    uint32_t a = R32(ctx.esp + 12);
    uint32_t b = R32(ctx.esp + 16);
    if (widget && widget == g_codenames.widget) g_codenames.sent.push_back({message, a, b});
    game::LatchScoreMessage(widget, message, a, b);
    game::ListPcFighters(ctx, widget, message);
    bool pressed = message == kPressed && b == 0 && widget && a && R32(a + kParent) == widget &&
                   R32(widget + kId) == kMainMenuId;
    uint32_t id = pressed ? R32(a + kId) : 0;
    __imp__sub_00072630(ctx, base);
    game::ShiftCodenameRow(widget, message, ctx.eax);
    if (message == kPressed && b == 0 && widget && a) {
        game::PickCheat(ctx, widget, a);
        game::PickLanGame(ctx, widget, a);
        game::PickBotRow(ctx, widget, a);
        game::PickDrivingStart(ctx, widget, a);
        game::PickMatchSong(ctx, widget, a);
    }
    if (id == kQuitId && !g_asking) AskToQuit(ctx, widget);
    if (id == kAchievementsId && !g_asking && !app::MenuOpen()) game::OpenAchievementsScreen(ctx, 0);
}

// the description box follows the focus; the game's table has no line for the added buttons
X86_EXTERN_FUNC(__imp__sub_000959E0);
X86_FUNC(sub_000959E0) {
    uint32_t page = R32(ctx.esp + 4);
    __imp__sub_000959E0(ctx, base);
    if (game::ExplainWeaponSet(ctx, page) || game::ExplainMatchMusic(ctx, page) || game::ExplainFilms(ctx, page)) return;
    uint32_t focus = R32(page + kPageFocus);
    uint32_t box = R32(kDescriptionBox);
    if (!box || !focus) return;
    for (uint32_t i = 0; i < kAddedCount; i++) {
        if (R32(focus + kId) != kAdded[i].id) continue;
        kernel::CallGuest(ctx, kPostMessage, {box, kSetLabel, Scratch() + kDescriptionsAt + i * kTextSize, 0});
    }
}

// the main menu's handler, cdecl (player, page, page id, message, a, b): the popup's answer. The idle film closes every
// page: after it B on the popup gives no answer and makes the menu anew, so a menu just made has no question up.
X86_EXTERN_FUNC(__imp__sub_00085780);
X86_FUNC(sub_00085780) {
    uint32_t message = R32(ctx.esp + 16);
    __imp__sub_00085780(ctx, base);
    if (!g_asking || (message != kUpdate && message != kOpened)) return;
    uint32_t answer = kernel::CallGuest(ctx, kTakeAnswer, {0});
    if (answer == kAnswerYes) Quit();
    if (answer || message == kOpened) g_asking = false;
}

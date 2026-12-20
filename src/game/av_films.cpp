// The game's films, played again from the main menu's AV Options page (0x40000031, its handler 0x8D7A0): a row of
// ours below the page's own, VIDEOS, whose choice is the intro with the title song, the trailer the title screen
// shows between the two, the making-of that follows the ending, or the Die Another Day trailer, whose own button the
// page then loses. Pressing it opens the page the title screen plays
// its films on when left alone (0x40000035, its handler 0x85370), which plays ours instead and goes back to AV
// Options as the film ends or a button is pressed, the menus' music starting again.
#include "game/av_films.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>

#include "common/translations.h"
#include "core/log.h"
#include "game/menu_widgets.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;
using namespace game::widgets;

constexpr uint32_t kAvPage = 0x40000031;
constexpr uint32_t kFilmPage = 0x40000035;
constexpr uint32_t kFilmsWidget = 0x10000A80;  // ours

constexpr uint32_t kLevel = 0x1F658C;  // not in a level's pause menu
constexpr uint32_t kMenusLevel = 0x07000048;

struct Film {
    uint32_t id;
    const char* name;
    const char* about;
};
constexpr Film kFilms[] = {
    {0x073B0048, "Intro Song", "The opening titles, with the game's title song."},
    {0x073A0048, "Trailer", "The game's trailer, which the title screen shows."},
    {0x073F0048, "Making Of", "How the game was made, as shown after the ending."},
    {0x07390048, "Die Another Day", "The trailer for the film Die Another Day."},
};
// rows of the page's own it loses: its button for the last film, which ours replaces, and WIDESCREEN with its
// picture, the screen's shape being followed every frame (widescreen.cpp) whatever it says; the rows below them
// move up into the gap
constexpr uint32_t kDropped[] = {0x10000222, 0x10000223, 0x10000224};
constexpr uint32_t kWideRow = 0x10000223;
constexpr uint32_t kMovedUp[] = {0x100001A3, 0x10000138};  // RESTORE DEFAULTS, CREDITS
constexpr uint32_t kFilmCount = uint32_t(std::size(kFilms));

// menu records and pages
constexpr uint32_t kRecords = 0x25F1D0, kRecordSize = 0x1D8;
constexpr uint32_t kRecordPage = 0x1BC;
constexpr uint32_t kPageFocus = 0xAC;
constexpr uint32_t kId = 0x18;
constexpr uint32_t kClass = 0x7B;  // byte
constexpr uint8_t kLabelClass = 5, kSelectorClass = 9;
constexpr uint32_t kFirstChild = 0x94, kChildLink = 0xA0;
constexpr uint32_t kRect = 0x70;  // s16: x, y, width, height
constexpr uint32_t kRecordMessage = 0x92C40;  // (record, message, a, b)
constexpr uint32_t kTellWidget = 0x72820;     // (player, id, message, a, b)
constexpr uint32_t kWidgetMessage = 0x72630;  // (widget, message, a, b)
constexpr uint32_t kShowPage = 0x44;
constexpr uint32_t kOpened = 0x4C, kConfirmed = 0x4B;
constexpr uint32_t kAddRow = 0x10, kClearRows = 0x17, kSelect = 0x1E, kSelected = 0x35;
constexpr uint32_t kDescriptionLine = 0x25FC18;
constexpr uint32_t kChosenColour = 0x73330FC0;

// what the film page does when it is opened from elsewhere than the main menu, with our film (0x8545F on)
constexpr uint32_t kSkippable = 0x25D7BD, kStopsMusic = 0x25D7BE, kWaits = 0x25D7C0, kFilmFlag = 0x25D7BC;
constexpr uint32_t kFadeSound = 0xC9B10;     // (0, sound)
constexpr uint32_t kSoundVolume = 0xC5090;   // the player's
constexpr uint32_t kStartFilm = 0xDCCD0;     // (film, 0, volume)
constexpr uint32_t kFilmStarted = 0x68;      // to the record

uint32_t g_pending = 0;  // the film the next opening of the film page plays

constexpr uint32_t kMaxText = 200;
enum Slot { kLabelText, kNames, kHelp = kNames + int(kFilmCount), kSlots };

uint32_t PutText(int slot, const std::string& text) {
    static const uint32_t base = mem::AllocSystem(kMaxText * kSlots);
    uint32_t at = base + uint32_t(slot) * kMaxText;
    size_t length = std::min<size_t>(text.size(), kMaxText - 1);
    std::memcpy(kernel::HostPtr(at), text.data(), length);
    G<char>(at + uint32_t(length)) = 0;
    return at;
}

template <class F>
void EachChild(uint32_t page, F each) {
    uint32_t first = R32(page + kFirstChild);
    for (uint32_t w = first ? first - R32(page + kChildLink) * 4 : 0; w; w = R32(w))
        if (!each(w)) return;
}

uint32_t Child(uint32_t page, uint32_t id, uint8_t kind) {
    uint32_t found = 0;
    EachChild(page, [&](uint32_t w) {
        if (R32(w + kId) == id && G<uint8_t>(w + kClass) == kind) found = w;
        return !found;
    });
    return found;
}

struct Box {
    int x, y, w, h;
};
Box BoxOf(uint32_t widget) {
    return {G<int16_t>(widget + kRect), G<int16_t>(widget + kRect + 2), G<int16_t>(widget + kRect + 4),
            G<int16_t>(widget + kRect + 6)};
}

bool InMenus() { return R32(kLevel) == kMenusLevel; }

// takes those rows off the page: out of its widgets, so they are never chosen, and off the screen, as the menu draws
// them from a list of its own; the rows below WIDESCREEN go up by as much as it was below the row above it
void DropRows(uint32_t page) {
    if (R32(page + kChildLink)) return;  // links not at the start of a widget: leave it
    int wide_y = -1, above_y = -1;
    EachChild(page, [&](uint32_t w) {
        if (R32(w + kId) == kWideRow && G<uint8_t>(w + kClass) == kSelectorClass) wide_y = BoxOf(w).y;
        return true;
    });
    if (wide_y >= 0)
        EachChild(page, [&](uint32_t w) {
            int y = BoxOf(w).y;
            if (G<uint8_t>(w + kClass) == kSelectorClass && y < wide_y && y > above_y) above_y = y;
            return true;
        });
    for (uint32_t at = page + kFirstChild, w; (w = R32(at)) != 0;) {
        if (std::find(std::begin(kDropped), std::end(kDropped), R32(w + kId)) == std::end(kDropped)) {
            if (above_y >= 0 && std::find(std::begin(kMovedUp), std::end(kMovedUp), R32(w + kId)) != std::end(kMovedUp))
                G<int16_t>(w + kRect + 2) = int16_t(BoxOf(w).y - (wide_y - above_y));
            at = w;
            continue;
        }
        W32(at, R32(w));
        G<int16_t>(w + kRect) = -4000;
        G<int16_t>(w + kRect + 4) = 0;
    }
}

// the row below the page's lowest, as far below it as the rows are apart
void MakeRow(X86Context& ctx, uint32_t record, uint32_t page) {
    if (Child(page, kFilmsWidget, kSelectorClass)) return;
    uint32_t lowest = 0, above = 0;
    EachChild(page, [&](uint32_t w) {
        if (G<uint8_t>(w + kClass) != kSelectorClass) return true;
        if (!lowest || BoxOf(w).y > BoxOf(lowest).y) above = lowest, lowest = w;
        else if (!above || BoxOf(w).y > BoxOf(above).y) above = w;
        return true;
    });
    if (!lowest) return;
    Box choice = BoxOf(lowest);
    int pitch = above ? choice.y - BoxOf(above).y : 32;
    if (pitch < 16 || pitch > 64) pitch = 32;
    uint32_t own_label = Child(page, R32(lowest + kId), kLabelClass);
    Box label = own_label ? BoxOf(own_label) : Box{54, choice.y, choice.x - 54 - 40, choice.h};
    static constexpr char kRowStyle[] = "\xFF\x03", kChoiceStyle[] = "\xFF\x03\xFE\x03";
    static const uint32_t styles = [] {
        uint32_t at = mem::AllocSystem(sizeof kRowStyle + sizeof kChoiceStyle);
        std::memcpy(&G<char>(at), kRowStyle, sizeof kRowStyle);
        std::memcpy(&G<char>(at + sizeof kRowStyle), kChoiceStyle, sizeof kChoiceStyle);
        return at;
    }();
    constexpr uint32_t kMoves = 3;  // left and right change it
    for (bool is_choice : {false, true}) {
        Box at = is_choice ? choice : label;
        Place place{at.x, at.y + pitch, at.w, at.h, is_choice ? 25 : 26};
        uint32_t w = Make(ctx, record, kFilmsWidget, is_choice ? Type::kSelector : Type::kText, place, is_choice ? kMoves : 0);
        Post(ctx, w, kSetStyle, is_choice ? styles + uint32_t(sizeof kRowStyle) : styles);
        Post(ctx, w, kTextColour, kSand);
        Post(ctx, w, kSelectedColour, kChosenColour);
        if (!is_choice) Post(ctx, w, kSetLabel, PutText(kLabelText, game::GameText("Videos")));
        Finish(ctx, record, w);
    }
    uint32_t player = (record - kRecords) / kRecordSize;
    kernel::CallGuest(ctx, kTellWidget, {player, kFilmsWidget, kClearRows, 0, 0});
    for (uint32_t i = 0; i < kFilmCount; i++)
        kernel::CallGuest(ctx, kTellWidget, {player, kFilmsWidget, kAddRow, PutText(kNames + int(i), game::GameText(kFilms[i].name)), i});
    kernel::CallGuest(ctx, kTellWidget, {player, kFilmsWidget, kSelect, 0, 0});
    LOGR("av films: row made at %d", choice.y + pitch);
}

}  // namespace

// the AV Options page's handler, cdecl (player, page, page id, message, a, b)
X86_EXTERN_FUNC(__imp__sub_0008D7A0);
X86_FUNC(sub_0008D7A0) {
    uint32_t player = R32(ctx.esp + 4), page = R32(ctx.esp + 8), message = R32(ctx.esp + 16);
    uint32_t record = kRecords + (player & 0xFF) * kRecordSize;
    if (!InMenus() || (message != kOpened && message != kConfirmed)) return __imp__sub_0008D7A0(ctx, base);
    const X86Context before = ctx;
    if (message == kOpened) {
        __imp__sub_0008D7A0(ctx, base);
        const X86Context after = ctx;
        if (R32(record + kRecordPage) == page) {
            if (!Child(page, kFilmsWidget, kSelectorClass)) DropRows(page);
            MakeRow(ctx, record, page);
        }
        ctx = after;
        return;
    }
    uint32_t focus = R32(page + kPageFocus);
    if (focus && R32(focus + kId) == kFilmsWidget) {
        uint32_t chosen = kernel::CallGuest(ctx, kTellWidget, {player, kFilmsWidget, kSelected, 0, 0});
        g_pending = kFilms[chosen < kFilmCount ? chosen : 0].id;
        LOGR("av films: playing %08X", g_pending);
        kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, kFilmPage, 0});
        ctx = before;
        return kernel::Return(ctx, 1, 0);
    }
    ctx = before;
    __imp__sub_0008D7A0(ctx, base);
}

// the film page's handler: as it opens, our film, as the page plays one when it is opened from elsewhere than the
// main menu; the page's own going on then stops it and goes back
X86_EXTERN_FUNC(__imp__sub_00085370);
X86_FUNC(sub_00085370) {
    uint32_t message = R32(ctx.esp + 16);
    if (message != kOpened || !g_pending) return __imp__sub_00085370(ctx, base);
    uint32_t film = g_pending;
    g_pending = 0;
    const X86Context before = ctx;
    G<uint8_t>(kSkippable) = 1;
    G<uint8_t>(kStopsMusic) = 1;
    W32(kWaits, 0);
    kernel::CallGuest(ctx, kFadeSound, {0, 0x1D7});
    kernel::CallGuest(ctx, kFadeSound, {0, 0x470});
    G<uint8_t>(kFilmFlag) = 0;
    uint32_t volume = kernel::CallGuest(ctx, kSoundVolume, {});
    kernel::CallGuest(ctx, kStartFilm, {film, 0, volume});
    kernel::CallGuest(ctx, kRecordMessage, {kRecords, kFilmStarted, 1, 0});
    ctx = before;
    kernel::Return(ctx, 1, 0);
}

bool game::ExplainFilms(X86Context& ctx, uint32_t page) {
    uint32_t line = R32(kDescriptionLine), focus = line && page ? R32(page + kPageFocus) : 0;
    if (!focus || R32(page + kId) != kAvPage || R32(focus + kId) != kFilmsWidget) return false;
    uint32_t choice = Child(page, kFilmsWidget, kSelectorClass);  // the focus may be the row's name
    uint32_t chosen = choice ? kernel::CallGuest(ctx, kWidgetMessage, {choice, kSelected, 0, 0}) : 0;
    std::string text = std::string(kFilms[chosen < kFilmCount ? chosen : 0].about) + " Press to play.";
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kWidgetMessage, {line, kSetLabel, PutText(kHelp, game::GameText(text)), 0});
    ctx = before;
    return true;
}

#include <algorithm>
#include <climits>
#include <cmath>
#include <iterator>

#include "app/app.h"
#include "common/aspect.h"
#include "common/menu.h"
#include "common/mouse_keyboard.h"
#include "core/log.h"
#include "game/achievements_screen.h"
#include "game/bots_screen.h"
#include "game/cheats_screen.h"
#include "game/code_page.h"
#include "game/dossier.h"
#include "game/driving_start.h"
#include "game/intros.h"
#include "game/lan_screen.h"
#include "game/match_music.h"
#include "game/main_menu.h"
#include "game/name_entry.h"
#include "game/options_label.h"
#include "game/prompts.h"
#include "game/weapon_sets.h"
#include "xdk/hle.h"

// The game's menus run on a pointer of their own: each page update (0x95A80) first focuses the widget under the
// menu's cursor (0x73370), which the dpad moves from widget to widget and the update puts back on the focus after.
// The mouse moves that cursor, so the game changes the focus with its own sounds and messages.
namespace {

using kernel::G;
using kernel::R32;

// menu record
constexpr uint32_t kRecordCursor = 0x94;  // its 2D item, centered at +0x24/+0x26 (s16, frame pixels)
constexpr uint32_t kCursorX = 0x24;
constexpr uint32_t kCursorY = 0x26;
constexpr uint32_t kRecordPage = 0x1BC;  // the page taking input
// a page, and the widgets in its list: +0 the next, rect x, y, w, h (s16; a widget's from its page's origin)
constexpr uint32_t kPageWidgets = 0x94;
constexpr uint32_t kPageLink = 0xA0;  // dwords from a widget's start to its link
constexpr uint32_t kPageFocus = 0xAC;
constexpr uint32_t kParent = 0x0C;
constexpr uint32_t kId = 0x18;
constexpr uint32_t kSub = 0x20;
constexpr uint32_t kRect = 0x70;
constexpr uint32_t kZ = 0x78;
constexpr uint32_t kFlags = 0x7A;  // 1 hidden, 2 not selectable
constexpr uint32_t kType = 0x7B;
enum Type : uint8_t {
    kButton = 1,
    kCheckbox = 2,
    kDropdown = 3,
    kText = 5,
    kList = 6,
    kChoiceRow = 9,
    kValue = 10,
    kRegion = 13,
    kTextBox = 200,
};
// a list (type 6), its rows one row height apart from the top of its box
constexpr uint32_t kListRows = 0x278;
constexpr uint32_t kListVisible = 0x500;
constexpr uint32_t kListRowHeight = 0x530;  // float
constexpr uint32_t kListTop = 0x534;        // the first row shown
// its rows, linked by their first field; the first is the head less 4 times the link's index
constexpr uint32_t kListHead = 0x270;
constexpr uint32_t kListLink = 0x27C;
constexpr uint32_t kRowGoesOn = 0x2C8;  // byte: a long text's next row (0x19), which 0x1D and 0x34 count as one
constexpr uint32_t kListFirstRow = 0x250;  // its scrollbar's, below which a pick goes nowhere (options_menu.cpp)
constexpr uint32_t kSelectRow = 0x1D;  // message: select the nth row, as its scrollbar does
constexpr uint32_t kSelectedRow = 0x34;  // message: the row selected
constexpr uint32_t kPostMessage = 0x72630;  // (widget, message, a, b)
constexpr uint32_t kStyleOf = 0x71DB0;      // (widget): its style, +8 the top padding
constexpr uint32_t kStylePadTop = 8;
// a value (type 10): a step is the value, a sound and 0x49 to its parent, as 0x97BE0 steps it
constexpr uint32_t kValueMin = 0x128;
constexpr uint32_t kValueMax = 0x12C;
constexpr uint32_t kValueNow = 0x130;
constexpr uint32_t kValueWraps = 0x144;  // byte
constexpr uint32_t kPlaySound = 0x730F0;  // (sound)
constexpr uint32_t kSoundLower = 3;
constexpr uint32_t kSoundHigher = 4;
constexpr uint32_t kValueChanged = 0x49;
constexpr int kTrackInset = 16;  // its arrows' room at each end of a bar with no text along it
// A carousel shows its value as five texts of one id, subs 0 to 4 the index -2 to +2, sub 2 in the band (0x7F680).
constexpr uint32_t kCarouselTexts = 5;
constexpr uint32_t kBand = 2;
constexpr int kChoiceArrow = 26, kChoiceReach = 5;  // a choice row's arrows at its ends, and the room around it
constexpr int kRowSlack = 7;  // the rows are 17 high and 29 apart: the gaps go to the nearer row
// player 1's action values and their state bits, as the menus read them (0x72D70); 0x6CF50 makes both anew each frame
constexpr uint32_t kPlayer1Actions = 0x1FE6E4;
constexpr uint32_t kPlayer1States = 0x1FE7D4;
constexpr uint32_t kPlayerBlock = 0x158;  // the other players' follow
constexpr uint32_t kAccept = 31;
constexpr uint32_t kMenuLeft = 28, kMenuRight = 29;
constexpr uint8_t kHeldPressed = 1 | 4;
// view 7 draws the menus; on a widescreen output hud.cpp draws its sprites at 4:3 around its middle
constexpr uint32_t kMenuView = 0x1F661C + 7 * 4;
constexpr uint32_t kViewLeft = 0xDC;
constexpr uint32_t kViewRight = 0xE0;
constexpr uint32_t kViewTop = 0xE4;
constexpr float kFrameWidth = 640.0f;
constexpr float kFrameHeight = 480.0f;
constexpr int kMaxWidgets = 256;
// the pause page's tabs by sub, OPTIONS' last (options_menu.cpp)
constexpr uint32_t kPauseId = 0x4000004B;
constexpr uint32_t kPauseWidgets = 0x10000028;
constexpr uint32_t kPauseTabs[] = {0, 1, 3, 4, 0x11};
// menu records, one a player
constexpr uint32_t kRecords = 0x25F1D0;
constexpr uint32_t kRecordSize = 0x1D8;
constexpr uint32_t kRecordCount = 5;

struct Rect {
    int x;
    int y;
    int w;
    int h;
    bool Around(int px, int py) const { return px > x && px < x + w && py > y && py < y + h; }
};

Rect RectOf(uint32_t o) {
    return {G<int16_t>(o + kRect), G<int16_t>(o + kRect + 2), G<int16_t>(o + kRect + 4), G<int16_t>(o + kRect + 6)};
}

uint32_t FirstWidget(uint32_t page) {
    uint32_t w = R32(page + kPageWidgets);
    return w ? w - R32(page + kPageLink) * 4 : 0;
}

uint8_t TypeOf(uint32_t w) { return G<uint8_t>(w + kType); }

bool CarouselRow(uint32_t page, uint32_t text) {
    if (TypeOf(text) != kText || R32(text + kSub) >= kCarouselTexts) return false;
    // five texts of one id are not enough: the AV page's title, legend, logo and its two bars' fills share theirs
    uint32_t count = 0;
    uint32_t subs = 0;
    int n = 0;
    for (uint32_t w = FirstWidget(page); w && n < kMaxWidgets; w = R32(w), n++) {
        if (TypeOf(w) != kText || R32(w + kId) != R32(text + kId)) continue;
        count++;
        if (R32(w + kSub) < kCarouselTexts) subs |= 1u << R32(w + kSub);
    }
    return count == kCarouselTexts && subs == (1u << kCarouselTexts) - 1;
}

// the value a carousel shows: the focus, else the page's first selectable value
uint32_t CarouselValue(uint32_t page) {
    uint32_t focus = R32(page + kPageFocus);
    if (focus && TypeOf(focus) == kValue) return focus;
    int n = 0;
    for (uint32_t w = FirstWidget(page); w && n < kMaxWidgets; w = R32(w), n++)
        if (TypeOf(w) == kValue && !G<uint8_t>(w + kFlags)) return w;
    return 0;
}

// false when the value is already at its end that way
bool Step(X86Context& ctx, uint32_t value, int delta) {
    int now = int(R32(value + kValueNow));
    int lo = int(R32(value + kValueMin));
    int hi = int(R32(value + kValueMax));
    int to = now + delta;
    if (G<uint8_t>(value + kValueWraps) && hi >= lo)
        to = lo + ((to - lo) % (hi - lo + 1) + (hi - lo + 1)) % (hi - lo + 1);
    to = std::clamp(to, lo, hi);
    if (to == now) return false;
    kernel::W32(value + kValueNow, uint32_t(to));
    kernel::CallGuest(ctx, kPlaySound, {to < now ? kSoundLower : kSoundHigher});
    kernel::CallGuest(ctx, kPostMessage, {R32(value + kParent), kValueChanged, value, 0});
    return true;
}

// 0x73370's pick: the smallest selectable widget strictly around the point (page pixels), the lower z on a tie
uint32_t WidgetAt(uint32_t page, int px, int py) {
    uint32_t best = 0;
    int best_score = INT_MIN;
    uint16_t best_z = 0;
    int n = 0;
    for (uint32_t w = FirstWidget(page); w && n < kMaxWidgets; w = R32(w), n++) {
        if (G<uint8_t>(w + kFlags) || TypeOf(w) == kRegion) continue;
        Rect r = RectOf(w);
        if (!r.Around(px, py)) continue;
        int score = (int(kFrameHeight) - r.h) + (int(kFrameWidth) - r.w);
        uint16_t z = G<uint16_t>(w + kZ);
        if (score < best_score || (score == best_score && z >= best_z)) continue;
        best = w;
        best_score = score;
        best_z = z;
    }
    return best;
}

// the carousel text whose middle is nearest the point down, across it; they are not selectable
uint32_t CarouselRowAt(uint32_t page, int px, int py) {
    uint32_t best = 0;
    int best_off = INT_MAX;
    int n = 0;
    for (uint32_t w = FirstWidget(page); w && n < kMaxWidgets; w = R32(w), n++) {
        Rect r = RectOf(w);
        if ((G<uint8_t>(w + kFlags) & 1) || px <= r.x || px >= r.x + r.w) continue;
        int off = std::abs(2 * py - (2 * r.y + r.h));  // twice the distance from its middle
        if (off > r.h + 2 * kRowSlack || off >= best_off || !CarouselRow(page, w)) continue;
        best = w;
        best_off = off;
    }
    return best;
}

// the shown value whose bar is around the point (page pixels)
uint32_t ValueAt(uint32_t page, int px, int py) {
    int n = 0;
    for (uint32_t w = FirstWidget(page); w && n < kMaxWidgets; w = R32(w), n++)
        if (TypeOf(w) == kValue && !G<uint8_t>(w + kFlags) && RectOf(w).Around(px, py)) return w;
    return 0;
}

// the part of a value's bar between its arrows (page pixels): the text drawn along it, else the bar less its ends
Rect TrackOf(uint32_t page, uint32_t value) {
    Rect v = RectOf(value);
    int n = 0;
    for (uint32_t w = FirstWidget(page); w && n < kMaxWidgets; w = R32(w), n++) {
        Rect r = RectOf(w);
        if (TypeOf(w) == kText && r.w > 0 && r.y == v.y && r.x > v.x && r.x + r.w < v.x + v.w) return r;
    }
    return {v.x + kTrackInset, v.y, v.w - 2 * kTrackInset, v.h};
}

// a value set from a point along its track, the nearest step
void SetFrom(X86Context& ctx, uint32_t page, uint32_t value, int px) {
    Rect t = TrackOf(page, value);
    int lo = int(R32(value + kValueMin));
    int hi = int(R32(value + kValueMax));
    if (hi <= lo || t.w <= 1) return;
    float share = std::clamp(float(px - t.x) / float(t.w - 1), 0.0f, 1.0f);
    int to = lo + int(std::lround(share * float(hi - lo)));
    Step(ctx, value, to - int(R32(value + kValueNow)));
}

// the name of a value's row (a text of its id) when the widget is the value or that name; 0 for any other widget
uint32_t SliderName(uint32_t page, uint32_t w) {
    if (TypeOf(w) != kValue && TypeOf(w) != kText) return 0;
    uint32_t name = 0;
    bool value = false;
    int n = 0;
    for (uint32_t o = FirstWidget(page); o && n < kMaxWidgets; o = R32(o), n++) {
        if (R32(o + kId) != R32(w + kId) || (G<uint8_t>(o + kFlags) & 1)) continue;  // names are not selectable
        if (TypeOf(o) == kValue) value = true;
        else if (TypeOf(o) == kText && !name) name = o;
    }
    return value ? name : 0;
}

// one frame of an action, as if the keyboard's player pressed it; the page's widgets read it next
void Tap(uint32_t value, int player = input::KeyboardPlayer()) {
    if (player < 0) return;
    uint32_t block = uint32_t(player) * kPlayerBlock;
    G<float>(kPlayer1Actions + block + value * 4) = 1.0f;
    G<uint8_t>(kPlayer1States + block + value) |= kHeldPressed;
}

bool Accepts(uint8_t type) {
    return type == kButton || type == kCheckbox || type == kDropdown || type == kText || type == kList ||
           type == kTextBox;
}

// the row's index as 0x1D and 0x34 count it, a long text's rows as one
int CountedRow(uint32_t list, int row) {
    uint32_t head = R32(list + kListHead);
    uint32_t node = head ? head - R32(list + kListLink) * 4 : 0;
    int counted = -1;
    for (int i = 0; node && i <= row; i++) {
        if (!G<uint8_t>(node + kRowGoesOn)) counted++;
        node = R32(node);
    }
    return counted;
}

// the list's row under the point, selected the way its scrollbar does when it differs from the last one picked here
void SelectRow(X86Context& ctx, uint32_t list, int py, bool click) {
    static uint32_t last_list = 0;
    static int last_row = -1;
    Rect r = RectOf(list);
    float height = G<float>(list + kListRowHeight);
    if (height <= 0.0f) return;
    uint32_t style = kernel::CallGuest(ctx, kStyleOf, {list});
    int pad = style ? G<int16_t>(style + kStylePadTop) : 0;
    int shown = int(std::floor(float(py - r.y - pad) / height));
    int row = int(R32(list + kListTop)) + shown;
    if (int at = game::DrivingRowAt(list, py); at >= 0) row = shown = at;
    if (int at = game::BotRowAt(list, py); at >= 0) row = shown = at;
    if (shown < 0 || shown >= int(R32(list + kListVisible)) || row >= int(R32(list + kListRows))) return;
    if (row < int(R32(list + kListFirstRow))) return;
    if (!click && list == last_list && row == last_row) return;
    last_list = list;
    last_row = row;
    // a pick past the counted rows selects none, and 0x34 then walks off the end of the rows
    int pick = CountedRow(list, row);
    if (game::CheatHeading(list, pick) || game::BotRowShut(list, pick) || game::LanPassed(list, pick)) return;
    int was = int(kernel::CallGuest(ctx, kPostMessage, {list, kSelectedRow, 0, 0}));
    kernel::CallGuest(ctx, kPostMessage, {list, kSelectRow, uint32_t(pick), 0});
    // the sound the scrollbar plays for a dpad step up or down (0x97BE0)
    if (pick != was) kernel::CallGuest(ctx, kPlaySound, {pick < was ? kSoundLower : kSoundHigher});
}

bool PauseTab(uint32_t page, uint32_t w) {
    if (R32(page + kId) != kPauseId || R32(w + kId) != kPauseWidgets) return false;
    const uint32_t* end = std::end(kPauseTabs);
    return std::find(std::begin(kPauseTabs), end, R32(w + kSub)) != end;
}

void MoveCursor(uint32_t record, int x, int y) {
    uint32_t cursor = R32(record + kRecordCursor);
    G<int16_t>(cursor + kCursorX) = int16_t(x);
    G<int16_t>(cursor + kCursorY) = int16_t(y);
}

// the menu's cursor onto the middle of a widget (page pixels from the page's rect)
void RestOn(uint32_t record, Rect page, uint32_t w) {
    if (!w) return;
    Rect r = RectOf(w);
    MoveCursor(record, page.x + r.x + r.w / 2, page.y + r.y + r.h / 2);
}

float ViewTop() {
    uint32_t view = R32(kMenuView);
    return view ? G<float>(view + kViewTop) : 0.0f;
}

// the mouse in frame pixels as the menus' cursor counts them
bool MousePoint(int& x, int& y) {
    float fx;
    float fy;
    if (!input::Cursor(fx, fy)) return false;
    uint32_t view = R32(kMenuView);
    float left = view ? G<float>(view + kViewLeft) : 0.0f;
    float right = view ? G<float>(view + kViewRight) : kFrameWidth;
    float shown = fx * kFrameWidth;
    // where a sprite drawn here was laid out: the inverse of hud.cpp's centered placement
    float share = game::NarrowShare();
    if (game::Wide()) shown = left + (shown - left - (right - left) * (1 - share) / 2) / share;
    x = int(std::floor(shown - left));
    y = int(std::floor(fy * kFrameHeight - ViewTop()));
    return true;
}

bool NearChoice(Rect r, int px, int py) {
    return px >= r.x - kChoiceReach && px <= r.x + r.w + kChoiceReach && py >= r.y - kChoiceReach && py <= r.y + r.h + kChoiceReach;
}

// The Join Game pages' agent boxes, one a player by the widgets' sub: a choice row (type 9) between arrows under a
// picture, as Choose Codename has them on the first and Choose Character and Health Handicap on the one after the map. Neither takes the pointer, so a click on an arrow is that player's left or right,
// and one on the row or the picture its Enter.
bool PointAtAgentBox(uint32_t page, int px, int py, bool click) {
    constexpr uint32_t kJoinGame = 0x40000019, kAfterMap = 0x40000051, kPicture = 0x100001A0;
    if (!click || (R32(page + kId) != kJoinGame && R32(page + kId) != kAfterMap)) return false;
    int n = 0;
    for (uint32_t w = FirstWidget(page); w && n < kMaxWidgets; w = R32(w), n++) {
        if (G<uint8_t>(w + kFlags) & 1) continue;  // hidden: a box whose player has not joined
        Rect r = RectOf(w);
        int player = int(R32(w + kSub));
        if (player >= int(kRecordCount) - 1) continue;
        if (TypeOf(w) == kText && R32(w + kId) == kPicture && r.Around(px, py)) {
            Tap(kAccept, player);
            return true;
        }
        if (TypeOf(w) != kChoiceRow) continue;
        if (!NearChoice(r, px, py)) continue;
        Tap(px < r.x + kChoiceArrow ? kMenuLeft : px > r.x + r.w - kChoiceArrow ? kMenuRight : kAccept, player);
        return true;
    }
    return false;
}

// The other pages' choice rows, one value between arrows (Game Rules, Weapons and Loadout): the pointer over one
// focuses it, and a click on an arrow is its Left or Right. Those that stand for a button of ours take an Enter.
bool PointAtChoice(uint32_t record, uint32_t page, int px, int py, bool click) {
    if (!click) return false;
    int n = 0;
    for (uint32_t w = FirstWidget(page); w && n < kMaxWidgets; w = R32(w), n++) {
        if (TypeOf(w) != kChoiceRow || G<uint8_t>(w + kFlags)) continue;
        Rect r = RectOf(w);
        bool button = game::WeaponSetButton(R32(w + kId));
        if (button ? !r.Around(px, py) : !NearChoice(r, px, py)) continue;
        bool left = px < r.x + kChoiceArrow, right = px > r.x + r.w - kChoiceArrow;
        if (!button && !left && !right) return false;
        RestOn(record, RectOf(page), w);
        Tap(button ? kAccept : left ? kMenuLeft : kMenuRight);
        return true;
    }
    return false;
}

// A click on a legend's part is a press of its button, as its key gives it (prompts.cpp has the parts); the arrows'
// parts only tell how to move.
bool PointAtLegend(X86Context& ctx, uint32_t page, int px, int py, bool click) {
    constexpr uint32_t kStart = 30, kMenuY = 32, kMenuX = 33, kBack = 34;
    if (!click) return false;
    int n = 0;
    for (uint32_t w = FirstWidget(page); w && n < kMaxWidgets; w = R32(w), n++) {
        if (TypeOf(w) != kText || (G<uint8_t>(w + kFlags) & 1) || !RectOf(w).Around(px, py)) continue;
        uint32_t action = 0;
        switch (game::LegendButtonAt(ctx, w, px)) {
            case 'A': action = kAccept; break;
            case 'B': action = kBack; break;
            case 'X': action = kMenuX; break;
            case 'Y': action = kMenuY; break;
            case 'S': action = kStart; break;
            default: continue;
        }
        input::PressMenuAction(action);
        return true;
    }
    return false;
}

void Point(X86Context& ctx, uint32_t record, uint32_t page) {
    static int last_x = INT_MIN;
    static int last_y = INT_MIN;
    static bool was_down = false;
    static int last_sub = -1;  // the carousel row the pointer came onto, -1 off the carousel
    static uint32_t last_page = 0;
    static uint32_t drag = 0;  // the value whose bar the button was pressed on, while it is held
    if (page != last_page) {
        last_sub = -1;
        drag = 0;
    }
    last_page = page;
    int x;
    int y;
    bool shown = MousePoint(x, y);
    bool down = shown && input::LeftButton();
    // the button that binds in a key capture clicks nothing, held past it too
    bool click = down && !was_down && !app::Capturing();
    was_down = down;
    if (!shown) {
        last_x = INT_MIN;
        last_sub = -1;
        game::DossierPointerGone();
        return;
    }
    bool moved = x != last_x || y != last_y;
    last_x = x;
    last_y = y;
    Rect p = RectOf(page);
    int px = x - p.x;
    int py = y - p.y;
    if (int step = game::PointAtDossier(page, px, py)) {
        if (click) Tap(step < 0 ? kMenuLeft : kMenuRight);
        return;
    }
    if (game::PointAtAchievements(ctx, page, px, py, down, click)) return;
    if (PointAtLegend(ctx, page, px, py, click)) return;
    if (game::PointAtCheatsBar(ctx, page, px, py, down, click)) return;
    if (game::PointAtMusicBar(ctx, page, px, py, down, click)) return;
    if (game::PointAtLanOption(ctx, page, px, py, down, click)) return;
    if (game::PointAtBotArrows(ctx, page, px, py, click)) return;
    if (game::PointAtDrivingArrows(ctx, page, px, py, click)) return;
    if (game::PointAtLoadouts(ctx, page, px, py, click)) return;
    if (PointAtAgentBox(page, px, py, click)) return;
    if (PointAtChoice(record, page, px, py, click)) return;
    // A value's bar changes only under the button: a click on an arrow steps it, a click or a drag on its track sets
    // it from the point, held from where the drag began wherever the pointer goes. Passing over the row only focuses
    // it (below), as Left and Right step it then.
    if (click) {
        uint32_t bar = ValueAt(page, px, py);
        drag = bar && SliderName(page, bar) ? bar : 0;
        if (drag) {
            RestOn(record, p, SliderName(page, drag));
            Rect t = TrackOf(page, drag);
            if (px < t.x || px >= t.x + t.w) {
                Step(ctx, drag, px < t.x ? -1 : 1);
                drag = 0;
                return;
            }
        }
    }
    if (drag && !down) drag = 0;
    if (drag) {
        if (moved || click) SetFrom(ctx, page, drag, px);
        return;
    }
    if (!moved && !click) return;
    // Coming onto a carousel row brings the item it shows then into the band; the pointer stays. A click accepts the
    // band's.
    uint32_t row = CarouselRowAt(page, px, py);
    if (row) {
        int sub = int(R32(row + kSub));
        uint32_t value = CarouselValue(page);
        if (sub != last_sub && value) Step(ctx, value, sub - int(kBand));
        last_sub = sub;
        if (click) Tap(kAccept);
        return;
    }
    last_sub = -1;
    if (game::PointAtOptionsLabel(ctx, page, px, py, click)) return;
    // a value's bar is drawn with texts over it, smaller than it, that the pick would take instead
    uint32_t bar = ValueAt(page, px, py);
    uint32_t w = bar ? bar : WidgetAt(page, px, py);
    if (!w) return;
    uint32_t focus = R32(page + kPageFocus);
    // a pause tab shows its page on a click, not as the pointer passes over it
    if (w != focus && PauseTab(page, w)) {
        if (click) MoveCursor(record, x, y);
        return;
    }
    uint8_t type = TypeOf(w);
    if (uint32_t name = SliderName(page, w)) {
        RestOn(record, p, name);
        return;
    }
    // widgets of one id all take input while any of them is focused; focusing a list of the focus's id would tell the
    // page to show that list alone (the pause hides its tabs' content then)
    bool shared = focus && R32(w + kId) == R32(focus + kId);
    if (type == kList && shared) {
        SelectRow(ctx, w, py, click);
    } else if (w != focus && !(shared && type != kButton && type != kText)) {
        MoveCursor(record, x, y);
    }
    // a bots' row with a value is only selected by a click: Enter on it goes back from the page, its arrows change it
    if (type == kList && game::BotRowValued(w, game::BotRowAt(w, py))) return;
    if (click && Accepts(type)) Tap(kAccept);
}

}  // namespace

// a menu page's update (record, page, input): the current page with input first, its focus from the cursor
X86_EXTERN_FUNC(__imp__sub_00095A80);
X86_FUNC(sub_00095A80) {
    uint32_t record = R32(ctx.esp + 4);
    uint32_t page = R32(ctx.esp + 8);
    bool input = G<uint8_t>(ctx.esp + 12) != 0;
    bool current = page == R32(record + kRecordPage);
    if (current) game::UpdateOptionsLabel(ctx, page);
    if (input && current) {
        Point(ctx, record, page);
        if (game::TitlePressed(page)) Tap(kAccept, std::max(input::KeyboardPlayer(), 0));
        game::UpdateNameEntry(ctx, page);
        game::UpdateAchievementsScreen(ctx, page);
    }
    __imp__sub_00095A80(ctx, base);
    if (current) game::UpdateCheatsScreen(ctx, record, input);
    if (current && R32(record + kRecordPage) == page) game::UpdateMatchMusic(ctx, record, input);
    if (current) game::UpdateBotsScreen(ctx, record, input);
    if (current) game::UpdateCodePage(ctx, record);
    if (current && R32(record + kRecordPage) == page) game::UpdateWeaponSetKeys(ctx, record, page, input);
    if (current) game::UpdateDrivingStart(ctx, record, input);
    if (current && R32(record + kRecordPage) == page) game::UpdateDossierPages(ctx, record, page);
    if (!input || !current) return;
    game::UpdateLanScreen(ctx, record);
}

void game::RestMenuCursor(uint32_t record, uint32_t widget) {
    if (uint32_t page = R32(record + kRecordPage)) RestOn(record, RectOf(page), widget);
}

// as the records hold it: a menu run on the right button's back missed the pause page for a frame
bool game::PauseMenuUp() {
    for (uint32_t k = 0; k < kRecordCount; k++) {
        uint32_t page = R32(kRecords + k * kRecordSize + kRecordPage);
        if (page && R32(page + kId) == kPauseId) return true;
    }
    return false;
}

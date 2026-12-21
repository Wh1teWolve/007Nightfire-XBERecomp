// The driving missions can be played in more ways than one. Paris Prelude has two versions: assisted, the game driving,
// scoping and slowing time at set places, or the player alone. The game picks: assisted for the mission a new codename
// starts with, on the easiest difficulty, and never again for that codename. Enemies Vanquished can be driven in an SUV
// or be a race, and all five take the armour, shots and speed that the game has as button cheats in their pause menu.
// Here a page asks, each time the menus start one: from the mission list (0x86708) and for a new codename (0x7CD50).
// The start waits for the answer and then goes on as the game has it, at the difficulty it has.
// src/driving/paris_drive.cpp and cheats.cpp put the answer to use. Once Q's upgrade for four missiles at a time is won,
// the missions with missiles have a modifier more: two or four, which holds for all of them.
// The page has a row for each version, and one that opens the modifiers below it. It is made as cheats_screen.cpp makes
// its: its list holds no text, only which row is selected, and each row's texts are widgets of their own over it.
#include "common/save_keep.h"
#include "game/driving_start.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "app/app.h"
#include "common/driving_cheats.h"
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

constexpr uint32_t kPageId = 0x40000074;  // past the game's own, the achievements', the cheats', the LAN's and the bots'

// menu records, one a player
constexpr uint32_t kRecords = 0x25F1D0;
constexpr uint32_t kRecordSize = 0x1D8;
constexpr uint32_t kRecordPages = 0x98;  // the first page's link, which is at the page's +0xA4
constexpr uint32_t kRecordPage = 0x1BC;
constexpr uint32_t kRecordPort = 0x1CC;  // u16
constexpr uint32_t kPageLink = 0xA4;
constexpr uint32_t kPageFocus = 0xAC;
constexpr uint32_t kPageNav = 0xC0;  // 2 up and down
constexpr uint32_t kPageMovie = 0xC4;
constexpr uint32_t kSubPageMovie = 0x07350048;
constexpr uint32_t kId = 0x18;
constexpr uint32_t kRect = 0x70;  // a widget's, s16: x, y, width, height
// guest functions and messages
constexpr uint32_t kRecordMessage = 0x92C40;  // (record, message, a, b)
constexpr uint32_t kMakePage = 0x43;
constexpr uint32_t kShowPage = 0x44;
constexpr uint32_t kInPlace = 1;           // of the page shown, which is not gone back to
constexpr uint32_t kQuietly = 0x19;        // that, and no page told
constexpr uint32_t kStringText = 0x6D460;  // (string id, 0, 0): its text
constexpr uint32_t kReadAction = 0x72E20;  // (port, action, state bits)
constexpr uint32_t kMenuLeft = 28, kMenuRight = 29;
constexpr uint32_t kPressedNow = 4;
constexpr uint32_t kPlaySound = 0x730F0;
constexpr uint32_t kSoundLower = 3, kSoundHigher = 4;
constexpr uint32_t kMissionList = 0x86690;  // the page's handler (player, wheel, its id, message, a, b)
// The mission select page's own handler (0x864F0), cdecl (player, page, its id, message, a, the page come from): as it
// opens (0x4C) it sets its wheel (0x1000000E) with 0x2E to the last open mission. In the game nothing comes between a
// pick and the mission, so the page only opens anew from the codename's pages and after a mission; going back from ours
// it would leave the mission picked for the last one, so the wheel is set back to it.
constexpr uint32_t kOpened = 0x4C;
constexpr uint32_t kMissionWheel = 0x1000000E, kSetWheel = 0x2E;
constexpr uint32_t kTellWidget = 0x72820;  // (player, id, message, a, b)
// whether a codename has a mission's reward for a medal, cdecl (level, medal, player): as default.xbe asks it of Paris
// Prelude's gold (0x19D63) for the launch data's word that the missiles go four at a time
constexpr uint32_t kRewardWon = 0x7CE80;
constexpr uint32_t kFourMissilesLevel = 0x09000001, kFourMissilesMedal = 3;
// The game's way to another page (0x7F320): the lens on the left spins (the gunbarrel), the input waits and the page
// comes up 10 frames on. Each page's handler steps the spin of its own lens a frame, two frames a picture for ten, so
// one of the game's pages goes on with it, but ours has no lens and it would stop half way. Here the spin starts as
// 0x7F320 starts it and the page comes up once it is over.
constexpr uint32_t kSpin = 0x75C80;    // (stepping, player, lens id)
constexpr uint32_t kListLens = 0x10000102;
constexpr uint32_t kSpinning = 0x25D7B9, kSpinHeld = 0x25D7B8;  // bytes
constexpr uint32_t kSpinStep = 0x25D7B0, kSpinFrame = 0x25D7AC;
constexpr uint32_t kSendLater = 0x73240;  // (frames, record, message, a, b)
constexpr uint32_t kHoldInput = 0x68;
constexpr uint32_t kShownFrom = 0x17D54C;
constexpr uint32_t kSpinOver = 22;  // frames: its tenth picture is up by the twentieth
constexpr uint32_t kNewCodename = 0x7CD50;  // (player): starts the first mission, whether it did
constexpr uint32_t kPressed = 0x4B;
constexpr uint32_t kPickedRow = 0x40;
// the list's, as cheats_screen.cpp has them
constexpr uint32_t kAddRow = 0x10;
constexpr uint32_t kSetCell = 0x19;
constexpr uint32_t kColumnWidth = 0x28;
constexpr uint32_t kRowHeight = 0x75;
constexpr uint32_t kSelectRow = 0x1D;
constexpr uint32_t kSelectedRow = 0x34;
constexpr uint32_t kListWraps = 0x569;
constexpr uint32_t kListLoops = 0x26C;
constexpr uint32_t kListRowHeight = 0x530;  // float
constexpr uint32_t kListBar = 0x128;        // its scrollbar, a widget within it
constexpr uint32_t kBarThumb = 0x94;        // and the scrollbar's within that
constexpr uint32_t kDrawBox = 0x71E00;      // (widget, which of its style's pictures, x, y, width, height)

// the missions: a picture, a name, an id, the level and whether open
constexpr uint32_t kMissions = 0x17C580;
constexpr uint32_t kMissionSize = 0x18;
constexpr uint32_t kMissionName = 0x04;
constexpr uint32_t kMissionLevel = 0x0C;
constexpr uint32_t kMissionOpen = 0x10;  // byte
constexpr uint32_t kMissionCount = 12;
constexpr uint32_t kAllOpen = 0x25D79E;  // byte
// what 0x7CD50 goes by
constexpr uint32_t kCodenameMade = 0x17C558;  // byte
constexpr uint32_t kCodenameState = 0x17D544;
constexpr uint32_t kStartsMission = 2;

constexpr uint32_t kListId = 0x10000A50;
constexpr uint32_t kLogo = 0x0300016D;
constexpr uint32_t kCorner = 0x0300014C;
constexpr uint32_t kSuvPicture = 0x03000193, kArmourPicture = 0x0300009E;

// layout, 640x480
constexpr int kBigRows = 4;    // the most versions, and the modifiers' own
constexpr int kRows = 10;      // the most: three versions, the modifiers' own and them
constexpr int kRowTall = 30;   // a version's, and the modifiers' own
constexpr int kSmallTall = 24;  // a modifier's
constexpr int kGap = 12;       // between the versions and the modifiers' own
constexpr int kTop = 106, kFoot = 384;  // the rows of every mission begin at kTop, the most with the modifiers fit
constexpr int kNoteY = 364, kNoteTall = 40;  // lower when the rows reach it
constexpr int kX = 50, kWide = 380;
constexpr int kCardX = kX - 2, kCardWide = kWide + 4, kCardTall = 26;
constexpr int kSmallX = kX + 16, kSmallWide = kWide - 16, kSmallCardTall = 21;
constexpr int kTextTall = 17;
constexpr int kValueX = 212, kValueWide = 160;  // a row's value, for a modifier between its arrows
constexpr int kArrow = 10;
constexpr int kSideX = 450, kBig = 140;

constexpr uint32_t kWhite = 0x7F7F7FFF, kDim = 0x4C4238FF;

// a version of a mission
struct Way {
    const char* label;
    const char* what;
    uint32_t cheat = 0;    // a DrivingCheat
    uint32_t picture = 0;  // the mission's own when none
};
constexpr Way kAsItIs[] = {{"Start mission", "The mission as it is, with the modifiers you switch on."}};
constexpr Way kParisWays[] = {
    {"Assisted", "The guided version: automatic driving, scoping and slow motion."},
    {"Manual", "The full version: you drive and aim yourself."},
};
constexpr Way kVanquishWays[] = {
    {"Aston Martin", "The mission as it is, with the modifiers you switch on."},
    {"SUV", "Enemies Vanquished in an SUV. It does not score.", game::kDriveSuv, kSuvPicture},
    {"Bonus race", "A race in place of Enemies Vanquished. It does not score.", game::kBonusRace},
};

struct Mission {
    uint32_t level;  // its low byte the number Driving.xbe knows it by
    const Way* ways;
    int count;
    bool missiles;  // the player's vehicle fires them
};
constexpr uint32_t kParis = 0x09000001;
constexpr Mission kDriven[] = {
    {kParis, kParisWays, int(std::size(kParisWays)), true},
    {0x09000005, kAsItIs, 1, false},
    {0x09000006, kVanquishWays, int(std::size(kVanquishWays)), true},
    {0x09000002, kAsItIs, 1, false},  // torpedoes
    {0x09000003, kAsItIs, 1, true},
};

struct Modifier {
    const char* label;
    const char* what;
    uint32_t cheat;  // none for the armour, whose steps are below, and the missiles
    uint32_t picture;  // the mission's own when none
};
constexpr Modifier kModifiers[] = {
    {"Armour", "", 0, kArmourPicture},
    {"Super bullets", "Your shots explode and do double damage.", game::kSuperBullets, 0x03000102},
    {"Double speed", "The whole mission runs twice as fast.", game::kDoubleSpeed, 0x03000139},
    {"Speed trails", "The speed blur is always on.", game::kSpeedTrails, 0x03000103},
    {"Berserk", "Full health, unlimited ammo, super bullets and double speed.", game::kBerserk, 0x03000191},
    {"Missiles", "", 0, 0},  // last: shown only once the upgrade is won
};
constexpr int kModifierCount = int(std::size(kModifiers));
constexpr int kMissiles = kModifierCount - 1;
constexpr uint32_t kInBerserk = game::kSuperBullets | game::kDoubleSpeed | game::kSpeedTrails;

struct Armour {
    const char* label;
    const char* what;
    uint32_t cheat;
};
constexpr Armour kArmours[] = {
    {"Normal", "The armour your vehicle comes with.", 0},
    {"Double", "Twice the armour on your vehicle.", game::kDoubleArmour},
    {"Triple", "Three times the armour on your vehicle.", game::kTripleArmour},
    {"Quadruple", "Four times the armour on your vehicle.", game::kQuadrupleArmour},
};
constexpr int kArmourSteps = int(std::size(kArmours));

// the start that waits for the answer
enum class Start { None, MissionList, NewCodename };
struct Waiting {
    Start start = Start::None;
    bool shown = false;
    uint32_t mission = 0;  // its row in the game's list
    uint32_t player = 0;
    uint32_t wheel = 0, page_id = 0, a = 0, b = 0;  // the press on the mission list
    bool arriving = false;  // through the gunbarrel, and not up yet
};
Waiting g_waiting;
int g_picked_row = -1;  // the mission whose page was gone to from the mission list, until the list is back
bool g_answered = false;  // the start runs, with nothing more to ask

enum Slot { kTitle, kSubtitle, kLegend, kNote, kNames, kValues = kNames + kRows, kSlots = kValues + kRows };
struct Text {
    uint32_t widget = 0;
    uint32_t colour = 0;
    std::string shown;
};
struct Screen {
    uint32_t page = 0, list = 0;
    uint32_t cards[kRows] = {}, big_cards[kBigRows] = {};
    uint32_t card = 0, outline = 0, opener = 0, left = 0, right = 0, big = 0;
    Text texts[kSlots];
    const Mission* mission = kDriven;
    uint32_t row = 0;  // the mission's in the game's list
    uint32_t on = 0;   // the modifiers', DrivingCheat
    bool four_won = false;  // Q's upgrade, so the missiles' modifier is there where the mission has them
    bool two = false;       // that answered two
    bool open = false;  // the modifiers are shown
    int selected = 0;
    int frames = 0;  // since it opened
    bool stale = true;
};
Screen g_screen;
save::Keep g_keep{g_waiting, g_screen};

constexpr uint32_t kMaxText = 200;

uint32_t PutText(int slot, const std::string& text) {
    static const uint32_t base = mem::AllocSystem(kMaxText * uint32_t(kSlots));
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

const Mission* DrivenAt(uint32_t row) {
    if (row >= kMissionCount) return nullptr;
    uint32_t level = R32(kMissions + row * kMissionSize + kMissionLevel);
    const Mission* end = std::end(kDriven);
    const Mission* found = std::find_if(std::begin(kDriven), end, [&](const Mission& m) { return m.level == level; });
    return found == end ? nullptr : found;
}

bool MissionOpen(uint32_t row) {
    return G<uint8_t>(kAllOpen) || G<uint8_t>(kMissions + row * kMissionSize + kMissionOpen);
}

// ---- its rows: the mission's versions, the one that opens the modifiers, and them while it is open ----

int WayAt(int row) { return row >= 0 && row < g_screen.mission->count ? row : -1; }
int OpenerRow() { return g_screen.mission->count; }
int ModifiersShown() { return g_screen.four_won && g_screen.mission->missiles ? kModifierCount : kMissiles; }
int ModifierAt(int row) {
    int i = row - OpenerRow() - 1;
    return g_screen.open && i >= 0 && i < ModifiersShown() ? i : -1;
}
bool Shut(int row) { return WayAt(row) < 0 && ModifierAt(row) < 0 && row != OpenerRow(); }

int RowY(int row) {
    int big = std::min(row, OpenerRow() + 1);
    return kTop + big * kRowTall + (row - big) * kSmallTall + (row >= OpenerRow() ? kGap : 0);
}
// the one at y of the page, kRows for none
int RowAt(int y) {
    for (int row = 0; row < kRows; row++)
        if (!Shut(row) && y >= RowY(row) && y < RowY(row) + (row > OpenerRow() ? kSmallTall : kRowTall)) return row;
    return kRows;
}

int ArmourStep() {
    for (int i = kArmourSteps - 1; i > 0; i--)
        if (g_screen.on & kArmours[i].cheat) return i;
    return 0;
}

bool WithBerserk(int modifier) { return g_screen.on & game::kBerserk && kModifiers[modifier].cheat & kInBerserk; }

bool IsOn(int modifier) {
    if (modifier == kMissiles) return !g_screen.two;
    uint32_t cheat = kModifiers[modifier].cheat;
    return cheat ? g_screen.on & cheat || WithBerserk(modifier) : ArmourStep() > 0;
}

// the cheats on, not the missiles, which are the game's own once won
int CountOn() {
    int on = 0;
    for (int i = 0; i < kMissiles; i++) on += IsOn(i);
    return on;
}

const char* ModifierValue(int modifier) {
    if (modifier == kMissiles) return g_screen.two ? "Two" : "Four";
    if (!kModifiers[modifier].cheat) return kArmours[ArmourStep()].label;
    return IsOn(modifier) ? "ON" : "OFF";
}

const char* ModifierWhat(int modifier) {
    if (modifier == kMissiles)
        return g_screen.two ? "Your missiles fire two at a time, as before Q's upgrade."
                            : "Q's upgrade: your missiles fire four at a time.";
    return kModifiers[modifier].cheat ? kModifiers[modifier].what : kArmours[ArmourStep()].what;
}

// left and right do something to it
bool Changes(int row) {
    int modifier = ModifierAt(row);
    return modifier >= 0 && !WithBerserk(modifier);
}

void Say(X86Context& ctx, int slot, const std::string& text, uint32_t colour = kSand) {
    Text& t = g_screen.texts[slot];
    std::string shown = text.empty() ? " " : text;
    if (t.shown != shown) Post(ctx, t.widget, kSetLabel, PutText(slot, shown));
    if (t.colour != colour) Colour(ctx, t.widget, colour);
    t.shown = std::move(shown);
    t.colour = colour;
}

void Move(uint32_t widget, int x, int y) {
    if (!widget) return;
    G<int16_t>(widget + kRect) = int16_t(x);
    G<int16_t>(widget + kRect + 2) = int16_t(y);
}

void ShowRow(X86Context& ctx, int row) {
    Screen& s = g_screen;
    bool selected = row == s.selected;
    int way = WayAt(row), modifier = ModifierAt(row);
    std::string name, value;
    uint32_t colour = selected ? kWhite : kSand, value_colour = colour;
    const game::KeyPicture* card = nullptr;
    if (way >= 0) {
        name = game::GameText(s.mission->ways[way].label);
    } else if (modifier >= 0) {
        bool on = IsOn(modifier);
        name = game::GameText(kModifiers[modifier].label);
        value = game::GameText(ModifierValue(modifier));
        if (!selected) value_colour = on ? kWhite : kDim;
        card = game::RowCard(kSmallWide, kSmallCardTall, on);
    } else if (row == OpenerRow()) {
        name = game::GameText("Modifiers");
        if (int on = CountOn()) value = game::GameText("ON") + ": " + std::to_string(on);
    }
    bool small = row > OpenerRow();
    int y = RowY(row), text_y = y + (small ? (kSmallTall - kTextTall) / 2 : (kRowTall - kTextTall) / 2);
    Move(s.texts[kNames + row].widget, small ? kSmallX + 8 : row == OpenerRow() ? kX + 24 : kX + 8, text_y);
    Move(s.texts[kValues + row].widget, kX + kValueX, text_y);
    s.texts[kNames + row].shown.clear();  // one moved is laid out anew with its label
    s.texts[kValues + row].shown.clear();
    Say(ctx, kNames + row, name, colour);
    Say(ctx, kValues + row, value, value_colour);
    Move(s.cards[row], kSmallX, y + (kSmallTall - kSmallCardTall) / 2);
    if (row < kBigRows) {
        Move(s.big_cards[row], kCardX, y + (kRowTall - kCardTall) / 2);
        ShowPicture(ctx, s.big_cards[row], small || selected || Shut(row) ? nullptr : game::RowCard(kCardWide, kCardTall, false));
    }
    ShowPicture(ctx, s.cards[row], card);
    if (row == OpenerRow()) {
        Move(s.opener, kX + 8, y + (kRowTall - kArrow) / 2);
        ShowPicture(ctx, s.opener, s.open ? game::SmallArrowDown() : game::SmallArrow(true));
    }
    if (!selected) return;
    Move(s.card, kCardX, y + (kRowTall - kCardTall) / 2);
    ShowPicture(ctx, s.card, small ? nullptr : game::SelectedCard(kCardWide, kCardTall));
    Move(s.outline, kSmallX, y + (kSmallTall - kSmallCardTall) / 2);
    ShowPicture(ctx, s.outline, small ? game::SelectedOutline(kSmallWide, kSmallCardTall) : nullptr);
    int arrow_y = y + (kSmallTall - kArrow) / 2;
    Move(s.left, kX + kValueX + 1, arrow_y);
    Move(s.right, kX + kValueX + kValueWide - kArrow - 1, arrow_y);
    ShowPicture(ctx, s.left, Changes(row) ? game::SmallArrow(false) : nullptr);
    ShowPicture(ctx, s.right, Changes(row) ? game::SmallArrow(true) : nullptr);
}

void ShowAll(X86Context& ctx) {
    Screen& s = g_screen;
    s.stale = false;
    uint32_t mission = kMissions + s.row * kMissionSize;
    Say(ctx, kTitle, GuestText(ctx, R32(mission + kMissionName)));
    Say(ctx, kSubtitle, game::GameText("Choose how to play this mission"));
    for (int row = 0; row < kRows; row++) ShowRow(ctx, row);
    int last = OpenerRow() + (s.open ? ModifiersShown() : 0);
    Move(s.texts[kNote].widget, kX, std::max(kNoteY, RowY(last) + kSmallTall + 2));
    s.texts[kNote].shown.clear();
    int way = WayAt(s.selected), modifier = ModifierAt(s.selected);
    const char* what = "Armour, super bullets, speed and berserk for this mission.";
    uint32_t picture = R32(mission);
    if (way >= 0) {
        what = s.mission->ways[way].what;
        if (uint32_t own = s.mission->ways[way].picture) picture = own;
    } else if (modifier >= 0) {
        what = ModifierWhat(modifier);
        if (uint32_t own = kModifiers[modifier].picture) picture = own;
    }
    ShowPicture(ctx, s.big, game::MenuImage(picture));
    Say(ctx, kNote, game::GameText(what));
    std::string legend = Changes(s.selected) ? "~H " + game::GameText("Change") + "  " : "";
    Say(ctx, kLegend, legend + "~A " + game::GameText("Select") + "  ~B " + game::GameText("Back"));
}

// the selection passes over the rows that are none, the way it was going
int PassShut(X86Context& ctx, int selected) {
    if (!Shut(selected)) return selected;
    bool up = selected == g_screen.selected - 1;
    selected = std::clamp(selected, 0, kRows - 1);
    for (int i = 0; i < kRows && Shut(selected); i++) selected = (selected + (up ? kRows - 1 : 1)) % kRows;
    Post(ctx, g_screen.list, kSelectRow, uint32_t(selected));
    return selected;
}

void OpenModifiers(X86Context& ctx, bool open) {
    if (g_screen.open == open) return;
    g_screen.open = open;
    g_screen.stale = true;
    kernel::CallGuest(ctx, kPlaySound, {open ? kSoundHigher : kSoundLower});
}

void Change(X86Context& ctx, int step) {
    Screen& s = g_screen;
    if (s.selected == OpenerRow()) return OpenModifiers(ctx, step > 0);
    if (!Changes(s.selected)) return;
    if (ModifierAt(s.selected) == kMissiles) {
        s.two = !s.two;
    } else if (uint32_t cheat = kModifiers[ModifierAt(s.selected)].cheat) {
        s.on ^= cheat;
    } else {
        int armour = (ArmourStep() + step + kArmourSteps) % kArmourSteps;
        s.on = (s.on & ~game::kArmourCheats) | kArmours[armour].cheat;
    }
    kernel::CallGuest(ctx, kPlaySound, {step < 0 ? kSoundLower : kSoundHigher});
    s.stale = true;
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
    auto text = [&](int slot, Place at, bool centered) {
        s.texts[slot] = {MakeText(ctx, record, kPlainId, at, PutText(slot, " "), centered), kSand, " "};
    };
    auto image = [&](Place at) { return MakeImage(ctx, record, kPlainId, at, nullptr); };
    text(kTitle, {50, 34, 376, 17, 26}, false);
    text(kSubtitle, {50, 51, 376, 17, 26}, false);
    text(kLegend, {50, 419, 540, 21, 26}, true);
    text(kNote, {kX, kNoteY, 480, kNoteTall, 26}, true);
    MakeImage(ctx, record, kPlainId, {434, 34, 156, 43, 26}, game::MenuImage(kLogo));
    MakeImage(ctx, record, kPlainId, {0x181, 0xE2, 255, 255, 45}, game::MenuImage(kCorner));
    s.list = Make(ctx, record, kListId, kList, {kX, 84, kWide, kFoot - 84, 44}, 3, 1);
    Post(ctx, s.list, kColumnWidth, 0, 100);
    Colour(ctx, s.list, kSand);
    Post(ctx, s.list, kSetFlags, kSelectable);
    Finish(ctx, record, s.list);
    s.card = image({kCardX, kTop, kCardWide, kCardTall, 40});
    s.outline = image({kSmallX, kTop, kSmallWide, kSmallCardTall, 39});
    for (uint32_t* arrow : {&s.opener, &s.left, &s.right}) *arrow = image({kX, kTop, kArrow, kArrow, 24});
    for (int row = 0; row < kRows; row++) {
        s.cards[row] = image({kSmallX, kTop, kSmallWide, kSmallCardTall, 41});
        if (row < kBigRows)
            s.big_cards[row] = image({kCardX, kTop, kCardWide, kCardTall, 41});
        text(kNames + row, {kX + 8, kTop, 200, kTextTall, 26}, false);
        text(kValues + row, {kX + kValueX, kTop, kValueWide, kTextTall, 26}, true);
    }
    s.big = image({kSideX, kTop, kBig, kBig, 26});
    kernel::W32(page + kPageNav, 2);
    kernel::W32(page + kPageFocus, s.list);
    uint32_t list = s.list;
    g_screen = std::move(s);
    // made with the list, before its boxes were kept off
    for (uint32_t box : {list, list + kListBar, list + kListBar + kBarThumb})
        kernel::CallGuest(ctx, kDrawBox, {box, 0, ~0u, ~0u, ~0u, ~0u});
    G<uint8_t>(list + kListWraps) = 0;
    Post(ctx, list, kRowHeight, 100);
    float line = G<float>(list + kListRowHeight);
    if (line > 0) Post(ctx, list, kRowHeight, uint32_t(float(kSmallTall) / line * 100.0f + 0.5f));
    static const uint32_t nothing = [] {
        uint32_t at = mem::AllocSystem(2);
        G<uint16_t>(at) = ' ';
        return at;
    }();
    for (int row = 0; row < kRows; row++) Post(ctx, list, kSetCell, Post(ctx, list, kAddRow) << 16, nothing);
    G<uint8_t>(list + kListLoops) = 1;
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, from_id, kQuietly});
    return true;
}

// false when the page was not to be had, and the mission is to start unasked
bool Open(X86Context& ctx, uint32_t record) {
    const Mission* mission = DrivenAt(g_waiting.mission);
    if (!mission) return false;
    std::vector<uint32_t> images = {kLogo, kCorner, kSuvPicture, R32(kMissions + g_waiting.mission * kMissionSize)};
    for (const Modifier& m : kModifiers) images.push_back(m.picture);
    game::LoadMenuImages(ctx, images);
    uint32_t page = Find(record);
    if ((!page || page != g_screen.page) && !Build(ctx, record)) return false;
    Screen& s = g_screen;
    s.mission = mission;
    s.row = g_waiting.mission;
    // as the mission was last started, when it was the last one
    uint32_t last = game::Opt().driving_mission == mission->level ? game::Opt().driving_cheats : 0;
    s.on = last & ~game::kVanquishCheats;
    s.four_won = kernel::CallGuest(ctx, kRewardWon, {kFourMissilesLevel, kFourMissilesMedal, 0}) & 0xFF;
    s.two = game::Opt().two_missiles;
    s.open = false;
    s.selected = mission->level == kParis && game::Opt().paris_manual ? 1 : 0;
    for (int i = 0; i < mission->count; i++)
        if (last & mission->ways[i].cheat) s.selected = i;
    s.frames = 0;
    Post(ctx, s.list, kSelectRow, uint32_t(s.selected));
    ShowAll(ctx);
    // a codename's page shown again would begin another codename, so ours takes its place
    if (g_waiting.start == Start::MissionList) {
        G<uint8_t>(kSpinning) = 1, G<uint8_t>(kSpinHeld) = 0;
        kernel::W32(kSpinStep, 1), kernel::W32(kSpinFrame, 0);
        kernel::CallGuest(ctx, kSpin, {0, g_waiting.player, kListLens});
        kernel::W32(kSpinFrame, ~0u);
        kernel::CallGuest(ctx, kSendLater, {1, record, kHoldInput, 1, 0});
        kernel::CallGuest(ctx, kSendLater, {kSpinOver, record, kShowPage, kPageId, R32(kShownFrom)});
        g_waiting.arriving = true;
    } else {
        kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, kPageId, kInPlace});
    }
    g_waiting.shown = true;
    return true;
}

void Go(X86Context& ctx) {
    Waiting w = g_waiting;
    g_waiting = {};
    g_answered = true;
    if (w.start == Start::NewCodename) kernel::CallGuest(ctx, kNewCodename, {w.player});
    if (w.start == Start::MissionList)
        kernel::CallGuest(ctx, kMissionList, {w.player, w.wheel, w.page_id, kPressed, w.a, w.b});
    g_answered = false;
}

// while a page comes up its texts go to the colours they were made with, so theirs are set again after it has
void KeepColours(X86Context& ctx) {
    constexpr int kUpBy = 45;
    Screen& s = g_screen;
    if (s.frames > kUpBy || s.frames++ % 5) return;
    for (const Text& t : s.texts)
        if (t.widget) Colour(ctx, t.widget, t.colour);
}

bool Up(uint32_t page) { return page && page == g_screen.page && R32(page + kId) == kPageId; }

}  // namespace

bool game::DrivingStartList(uint32_t widget) {
    return widget && widget == g_screen.list && R32(widget + kId) == kListId;
}

bool game::DrivingStartBox(uint32_t widget) {
    uint32_t list = g_screen.list;
    return DrivingStartList(list) &&
           (widget == list || widget == list + kListBar || widget == list + kListBar + kBarThumb);
}

int game::DrivingRowAt(uint32_t list, int y) { return DrivingStartList(list) ? RowAt(y) : -1; }

void game::UpdateDrivingStart(X86Context& ctx, uint32_t record, bool input) {
    uint32_t page = R32(record + kRecordPage);
    if (!input || g_waiting.start == Start::None || record != kRecords + g_waiting.player * kRecordSize) return;
    if (!g_waiting.shown) {
        if (!Open(ctx, record)) Go(ctx);
        return;
    }
    Screen& s = g_screen;
    if (g_waiting.arriving) {
        if (!Up(page)) return;
        g_waiting.arriving = false;
    }
    if (!Up(page)) {  // gone back from
        g_waiting = {};
        return;
    }
    int selected = PassShut(ctx, int(Post(ctx, s.list, kSelectedRow)));
    if (std::exchange(s.selected, selected) != selected) s.stale = true;
    uint32_t port = G<uint16_t>(record + kRecordPort);
    for (auto [action, step] : {std::pair{kMenuLeft, -1}, std::pair{kMenuRight, 1}})
        if (kernel::CallGuest(ctx, kReadAction, {port, action, kPressedNow}) & 0xFFFF) Change(ctx, step);
    if (s.stale) ShowAll(ctx);
    KeepColours(ctx);
}

bool game::PointAtDrivingArrows(X86Context& ctx, uint32_t page, int x, int y, bool click) {
    constexpr int kReach = 18;
    if (!click || !Up(page)) return false;
    int row = RowAt(y);
    if (row != g_screen.selected || !Changes(row)) return false;
    int left = kX + kValueX, right = left + kValueWide;
    bool lower = x >= left - 4 && x < left + kReach, higher = x >= right - kReach && x < right + 4;
    if (lower || higher) Change(ctx, lower ? -1 : 1);
    return lower || higher;
}

void game::PickDrivingStart(X86Context& ctx, uint32_t page, uint32_t widget) {
    Screen& s = g_screen;
    if (!g_waiting.shown || widget != s.list || !Up(page)) return;
    int row = int(Post(ctx, s.list, kSelectedRow));
    if (Shut(row)) return;
    s.selected = row;
    s.stale = true;
    int way = WayAt(row);
    if (row == OpenerRow()) return OpenModifiers(ctx, !s.open);
    if (way < 0) return Change(ctx, 1);
    if (s.mission->level == kParis) Opt().paris_manual = way == 1;
    Opt().driving_mission = s.mission->level;
    Opt().driving_cheats = s.on | s.mission->ways[way].cheat;
    if (s.four_won && s.mission->missiles) Opt().two_missiles = s.two;
    app::Save();
    LOGR("driving: %X as \"%s\" with %X", s.mission->level, s.mission->ways[way].label, s.on);
    Go(ctx);
}

// the mission list's handler, cdecl (player, wheel, its id, message, a, b)
X86_EXTERN_FUNC(__imp__sub_00086690);
X86_FUNC(sub_00086690) {
    auto arg = [&](uint32_t i) { return R32(ctx.esp + 4 + i * 4); };
    if (arg(3) == kPressed && !g_answered) {
        uint32_t row = Post(ctx, arg(1), kPickedRow) & 0xFF;
        if (DrivenAt(row) && MissionOpen(row)) {
            g_waiting = {Start::MissionList, false, row, arg(0) & 0xFF, arg(1), arg(2), arg(4), arg(5)};
            g_picked_row = int(row);
            return kernel::Return(ctx, 1, 0);
        }
        // the driving missions played on to from another are as the game has them
        if (row < kMissionCount && MissionOpen(row)) game::Opt().driving_mission = 0;
    }
    __imp__sub_00086690(ctx, base);
}

// a new codename's first mission, cdecl (player); al whether it starts
X86_EXTERN_FUNC(__imp__sub_0007CD50);
X86_FUNC(sub_0007CD50) {
    bool starts = G<uint8_t>(kCodenameMade) && R32(kCodenameState) == kStartsMission;
    // the very first game: the first codename goes straight into Paris Prelude's assisted version, as the game has it,
    // without our page; it asks from the next codename and the mission list on
    if (starts && !g_answered && !game::Opt().first_paris_played) {
        game::Opt().first_paris_played = true;
        game::Opt().paris_manual = false;
        game::Opt().driving_mission = kParis;
        game::Opt().driving_cheats = 0;
        app::Save();
        LOGR("driving: the first codename starts Paris Prelude assisted, unasked");
        return __imp__sub_0007CD50(ctx, base);
    }
    if (starts && !g_answered) {
        g_waiting = {Start::NewCodename, false, 0, R32(ctx.esp + 4) & 0xFF};
        return kernel::Return(ctx, 1, 0);
    }
    __imp__sub_0007CD50(ctx, base);
}

// the mission select page's handler, cdecl (player, page, its id, message, a, the page come from)
X86_EXTERN_FUNC(__imp__sub_000864F0);
X86_FUNC(sub_000864F0) {
    uint32_t player = R32(ctx.esp + 4), from = R32(ctx.esp + 24);
    bool opened = R32(ctx.esp + 16) == kOpened;
    __imp__sub_000864F0(ctx, base);
    if (!opened) return;
    int row = std::exchange(g_picked_row, -1);
    bool back = from == kPageId || (g_waiting.start == Start::MissionList && g_waiting.shown);
    if (row < 0 || !back) return;
    const X86Context after = ctx;
    kernel::CallGuest(ctx, kTellWidget, {player, kMissionWheel, kSetWheel, uint32_t(row), 0});
    ctx = after;
}

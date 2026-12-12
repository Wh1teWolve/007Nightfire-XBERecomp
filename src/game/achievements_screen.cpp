// The achievements' page is made as the menu loader (0x93960) makes the pages in the menus' file. Its look is that of the
// file's pages, the title, the logo and the swept corner where they have them, or the pause menu's in a mission. It is made again whenever the player's menus were, as they free all
// their pages when they close. The images are the menus' own (menu_images.h).
#include "common/save_keep.h"
#include "game/achievements_screen.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "common/achievements.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/menu_images.h"
#include "game/menu_widgets.h"
#include "game/panel_art.h"
#include "game/paris_drive.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using namespace game::widgets;

constexpr uint32_t kPageId = 0x40000070;  // past the game's own, the last of which is 0x40000053
constexpr uint32_t kMainMenuId = 0x40000002;

// menu records, one a player
constexpr uint32_t kRecords = 0x25F1D0;
constexpr uint32_t kRecordSize = 0x1D8;
constexpr uint32_t kRecordPages = 0x98;  // the first page's link, which is at the page's +0xA4
constexpr uint32_t kRecordPage = 0x1BC;
constexpr uint32_t kPageLink = 0xA4;
constexpr uint32_t kPageFocus = 0xAC;
constexpr uint32_t kPageNav = 0xC0;  // 2 up and down
constexpr uint32_t kPageMovie = 0xC4;
constexpr uint32_t kSubPageMovie = 0x07350048;  // behind the main menu's other pages
constexpr uint32_t kId = 0x18;
constexpr uint32_t kRect = 0x70;  // a widget's, s16: x, y, width, height
// guest functions and messages
constexpr uint32_t kRecordMessage = 0x92C40;  // (record, message, a, b)
constexpr uint32_t kMakePage = 0x43;  // (id): made and shown
constexpr uint32_t kShowPage = 0x44;  // (id, how)
constexpr uint32_t kQuietly = 0x19;   // not to go back from, and no page told
// the list's, as options_menu.cpp has them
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
constexpr uint32_t kListTop = 0x534;        // the first row shown

constexpr uint32_t kListId = 0x10000A00;  // ours, as the rest of the page's that change
constexpr uint32_t kDescriptionId = 0x10000A01;
constexpr uint32_t kImageId = 0x10000A02;

constexpr uint32_t kOrange = 0x73330FC0;  // a choice not selected
constexpr uint32_t kBright = 0x7F7F7FFF;
constexpr uint32_t kDim = 0x544D44FF;
constexpr uint32_t kInk = 0x1A0A04FF;  // on the pause frame's band
constexpr uint32_t kShade = 0x90000000;  // ARGB
constexpr uint32_t kLogo = 0x0300016D;

// layout, 640x480
constexpr int kRows = 5;
constexpr int kRowTall = 48;
constexpr int kRowsAt = 19;  // the list leaves room for a heading
constexpr int kListX = 50, kListY = 84, kListW = 376, kListH = kRowsAt + kRows * kRowTall + 4;
constexpr int kThumb = 40;
// the card behind the selected row, clear of the scrollbar
constexpr int kCardX = kListX - 2, kCardW = kListW - 18, kCardH = kRowTall - 2;
constexpr int kThumbX = kListX + 4;
constexpr int kSideX = 450, kSideY = 100, kSideW = 136;
constexpr int kBig = 128;
// the scrollbar, between the list's arrows
constexpr int kBarX = kListX + kListW - 13, kBarY = kListY + 18, kBarW = 10, kBarH = kListH - 36;
constexpr int kBarReach = 3;  // the mouse takes hold of it this far off
// what a mission's medals give: two lines of two, each a medal and the reward's name
constexpr int kDescriptionY = 349;
constexpr int kRewardsY = 369, kRewardTall = 17, kMedal = 24;
constexpr int kRewardX[] = {50, 320}, kRewardW = 230;

// a mission's rewards, by medal from bronze: the mission's level, then from +0x1C the texts of their names
constexpr int kMedals = 4;
constexpr uint32_t kRewards = 0x17F478;
constexpr uint32_t kRewardSize = 0x40;
constexpr uint32_t kRewardCount = 12;
constexpr uint32_t kRewardNames = 0x1C;
constexpr uint32_t kMedalImages[kMedals] = {0x0300013D, 0x03000140, 0x0300013E, 0x0300013F};
constexpr uint32_t kProfile = 0x25D6E8;
constexpr uint32_t kLookUpReward = 0xB1740;  // (profile, level, medal from 1, give, result), its +0x0C: had already
constexpr uint32_t kTextOf = 0x6D460;        // (id, 0)

constexpr uint32_t kMaxText = 160;
enum Slot {
    kTitleText,
    kCountText,
    kLegendText,
    kDescriptionText,
    kStateText,
    kPointsText,
    kCellText,
    kRewardText,  // one a medal
    kSlots = kRewardText + kMedals
};
struct Screen {
    uint32_t page = 0;
    uint32_t list = 0;
    uint32_t count = 0;
    uint32_t description = 0;
    uint32_t state = 0;
    uint32_t points = 0;
    uint32_t big = 0;
    uint32_t thumbs[kRows] = {};
    uint32_t card = 0;
    uint32_t bar = 0;  // the part of the scrollbar that moves
    uint32_t medals[kMedals] = {};
    uint32_t rewards[kMedals] = {};
    uint32_t reward_colours[kMedals] = {kSand, kSand, kSand, kSand};
    uint32_t legend = 0;
    uint32_t legend_colour = kSand;
    int frames = 0;  // since it opened
    std::vector<game::Achievement> achievements;
    int selected = -1;
    int top = -1;
    bool dragged = false;  // the scrollbar, by the mouse, which holds it this far down it
    int held_at = 0;
};
Screen g_screen;
save::Keep g_keep{g_screen};

uint32_t Slot(int slot) {
    static const uint32_t base = mem::AllocSystem(kMaxText * kSlots);
    return base + uint32_t(slot) * kMaxText;
}

uint32_t PutText(int slot, const std::string& text) {
    uint32_t at = Slot(slot);
    size_t length = std::min<size_t>(text.size(), kMaxText - 1);
    std::memcpy(kernel::HostPtr(at), text.data(), length);
    G<char>(at + uint32_t(length)) = 0;
    return at;
}

void ShowImage(X86Context& ctx, uint32_t widget, uint32_t hash, bool bright) {
    ShowPicture(ctx, widget, game::MenuImage(hash, !bright));
}

uint32_t MakeMenuImage(X86Context& ctx, uint32_t record, uint32_t id, Place p, uint32_t hash) {
    return MakeImage(ctx, record, id, p, game::MenuImage(hash));
}

// the mission behind the page darkened, past the sides of a wide screen too
void MakeShade(X86Context& ctx, uint32_t record) {
    constexpr int kSide = 8;
    static const game::KeyPicture shade = game::MakePicture(kSide, kSide, std::vector<uint32_t>(kSide * kSide, kShade));
    MakeImage(ctx, record, kPlainId, {-640, 0, 1920, 480, 60}, &shade);
}

// its rim holds what the page shows in a mission, as the pause menu's does
void MakeFrame(X86Context& ctx, uint32_t record) {
    constexpr int kX = (640 - game::kPauseFrameWide) / 2, kY = 20;
    MakeImage(ctx, record, kPlainId, {kX, kY, game::kPauseFrameWide, game::kPauseFrameTall, 55}, game::PauseFrame());
}

int BarLength(int count) { return std::clamp(kBarH * kRows / std::max(count, 1), 16, kBarH); }

// the page of ours in the player's menus, 0 when they have none
uint32_t Find(uint32_t record) {
    uint32_t link = R32(record + kRecordPages);
    if (!link) return 0;
    // the list's head, as 0x92F80 walks it
    for (uint32_t page = link - R32(record + kRecordPages + 0xC) * 4; page;) {
        if (R32(page + kId) == kPageId) return page;
        uint32_t next = R32(page + kPageLink);
        page = next ? next - kPageLink : 0;
    }
    return 0;
}

bool Build(X86Context& ctx, uint32_t record) {
    uint32_t from = R32(record + kRecordPage);
    uint32_t from_id = R32(from + kId);
    uint32_t page = kernel::CallGuest(ctx, kRecordMessage, {record, kMakePage, kPageId, 0});
    if (!page) return false;
    bool movie = from_id == kMainMenuId;  // a mission shows none
    kernel::W32(page + kPageMovie, movie ? kSubPageMovie : 0);
    Finish(ctx, record, Make(ctx, record, kPageId, kRegion, {0, 0, 640, 480, 0}, 0));
    Screen s;
    s.page = page;
    uint32_t title = MakeText(ctx, record, kPlainId, {50, 40, 376, 17, 26}, PutText(kTitleText, game::GameText("Achievements")), false);
    s.count = MakeText(ctx, record, kPlainId, {50, 56, 376, 17, 26}, Slot(kCountText), false);
    PutText(kLegendText, "~V " + game::GameText("Scroll") + "  ~B " + game::GameText("Back"));
    s.legend = MakeText(ctx, record, kPlainId, {50, 419, 540, 21, 26}, Slot(kLegendText), true);
    MakeMenuImage(ctx, record, kPlainId, {434, 38, 156, 43, 26}, kLogo);
    if (!movie) {
        MakeShade(ctx, record);
        MakeFrame(ctx, record);
        s.legend_colour = kInk;
    }
    s.card = MakeImage(ctx, record, kPlainId, {kCardX, kListY + kRowsAt + 1, kCardW, kCardH, 40},
                       game::SelectedCard(kCardW, kCardH));
    MakeImage(ctx, record, kPlainId, {kBarX, kBarY, kBarW, kBarH, 24}, game::BarTrack(kBarW, kBarH));
    int length = BarLength(int(game::Achievements().size()));
    s.bar = MakeImage(ctx, record, kPlainId, {kBarX, kBarY, kBarW, length, 23}, game::BarThumb(kBarW, length));
    s.list = Make(ctx, record, kListId, kList, {kListX, kListY, kListW, kListH, 25}, 3, 1);
    Post(ctx, s.list, kColumnWidth, 0, 100);
    Post(ctx, s.list, kTextColour, kSand);
    Post(ctx, s.list, kSelectedColour, kOrange);
    Post(ctx, s.list, kSetFlags, kSelectable);
    Finish(ctx, record, s.list);
    for (int i = 0; i < kRows; i++) {
        Place p{kThumbX, kListY + kRowsAt + i * kRowTall + (kRowTall - kThumb) / 2, kThumb, kThumb, 24};
        s.thumbs[i] = MakeMenuImage(ctx, record, kImageId + uint32_t(i), p, kLogo);
    }
    s.big = MakeMenuImage(ctx, record, kImageId + kRows, {kSideX + (kSideW - kBig) / 2, kSideY, kBig, kBig, 26}, kLogo);
    s.state = MakeText(ctx, record, kPlainId, {kSideX, kSideY + kBig + 16, kSideW, 17, 26}, Slot(kStateText), true);
    s.points = MakeText(ctx, record, kPlainId, {kSideX, kSideY + kBig + 38, kSideW, 17, 26}, Slot(kPointsText), true);
    s.description = MakeText(ctx, record, kPlainId, {50, kDescriptionY, 540, 17, 26}, Slot(kDescriptionText), true);
    for (int i = 0; i < kMedals; i++) {
        int x = kRewardX[i % 2], y = kRewardsY + i / 2 * kRewardTall;
        s.medals[i] = MakeMenuImage(ctx, record, kPlainId, {x, y + (17 - kMedal) / 2, kMedal, kMedal, 26}, kMedalImages[i]);
        s.rewards[i] = MakeText(ctx, record, kPlainId, {x + kMedal + 6, y, kRewardW, 17, 26}, Slot(kRewardText + i), false);
    }
    if (!movie) {  // as the pause menu's own texts, which stand on its dark glass without
        for (uint32_t text : {title, s.count, s.legend, s.list, s.state, s.points, s.description}) Post(ctx, text, kOutline, 0);
        for (uint32_t text : s.rewards) Post(ctx, text, kOutline, 0);
    }
    kernel::W32(page + kPageNav, 2);
    kernel::W32(page + kPageFocus, s.list);
    g_screen = std::move(s);
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, from_id, kQuietly});
    return true;
}

void Fill(X86Context& ctx) {
    Screen& s = g_screen;
    s.achievements = game::Achievements();
    s.selected = s.top = -1;
    s.frames = 0;
    PutText(kCountText, game::AchievementsSummary(s.achievements));
    Post(ctx, s.count, kSetLabel, Slot(kCountText));
    G<uint8_t>(s.list + kListWraps) = 0;
    Post(ctx, s.list, kRowHeight, 100);
    float line = G<float>(s.list + kListRowHeight);
    if (line > 0) Post(ctx, s.list, kRowHeight, uint32_t(float(kRowTall) / line * 100.0f + 0.5f));
    Post(ctx, s.list, kClearRows);
    Post(ctx, s.list, kColumnWidth, 0, 14);
    Post(ctx, s.list, kAddColumn, 56, 0);
    Post(ctx, s.list, kAddColumn, 24, 2);
    for (const game::Achievement& a : s.achievements) {
        uint32_t row = Post(ctx, s.list, kAddRow);
        Post(ctx, s.list, kSetCell, row << 16 | 1, PutText(kCellText, a.title));
        Post(ctx, s.list, kSetCell, row << 16 | 2, PutText(kCellText, a.state));
    }
    Post(ctx, s.list, kSelectRow, 0);
    G<uint8_t>(s.list + kListLoops) = 1;
}

uint32_t RewardsOf(uint32_t level) {
    for (uint32_t i = 0; level && i < kRewardCount; i++) {
        if (R32(kRewards + i * kRewardSize) == level) return kRewards + i * kRewardSize;
    }
    return 0;
}

bool HasReward(X86Context& ctx, uint32_t level, uint32_t medal) {
    static const uint32_t result = mem::AllocSystem(16);
    G<uint8_t>(result + 0x0C) = 0;
    kernel::CallGuest(ctx, kLookUpReward, {kProfile, level, medal, 0, result});
    return G<uint8_t>(result + 0x0C);
}

void ShowRewards(X86Context& ctx, uint32_t level) {
    Screen& s = g_screen;
    uint32_t rewards = RewardsOf(level);
    for (int i = 0; i < kMedals; i++) {
        uint32_t text = rewards ? kernel::CallGuest(ctx, kTextOf, {R32(rewards + kRewardNames + uint32_t(i) * 4), 0}) : 0;
        if (!text) {
            ShowPicture(ctx, s.medals[i], nullptr);
            Post(ctx, s.rewards[i], kSetLabel, PutText(kRewardText + i, ""));
            continue;
        }
        bool had = HasReward(ctx, level, uint32_t(i) + 1);
        ShowImage(ctx, s.medals[i], kMedalImages[i], true);
        std::string name(static_cast<const char*>(kernel::HostPtr(text)));
        std::ranges::replace(name, '\n', ' ');
        s.reward_colours[i] = had ? kBright : kDim;
        Colour(ctx, s.rewards[i], s.reward_colours[i]);
        Post(ctx, s.rewards[i], kSetLabel, PutText(kRewardText + i, name));
    }
}

// while a page comes up its texts go to the colours they were made with, so theirs are set again after it has
void KeepColours(X86Context& ctx) {
    constexpr int kUpBy = 45;
    Screen& s = g_screen;
    if (s.frames > kUpBy || s.frames++ % 5) return;
    Colour(ctx, s.legend, s.legend_colour);
    for (int i = 0; i < kMedals; i++) Colour(ctx, s.rewards[i], s.reward_colours[i]);
}

// the scrollbar shows the list's place and moves it when the mouse takes hold of it
void PlaceBar(int top, int count) {
    int length = BarLength(count), last = std::max(count - kRows, 1);
    G<int16_t>(g_screen.bar + kRect + 2) = int16_t(kBarY + (kBarH - length) * std::clamp(top, 0, last) / last);
}

// the list follows its selection, which goes to the row that brings the top there
void ScrollTo(X86Context& ctx, int top) {
    constexpr uint32_t kPlaySound = 0x730F0;
    constexpr uint32_t kSoundLower = 3, kSoundHigher = 4;
    int now = int(R32(g_screen.list + kListTop));
    if (top == now) return;
    Post(ctx, g_screen.list, kSelectRow, uint32_t(top > now ? top + kRows - 1 : top));
    kernel::CallGuest(ctx, kPlaySound, {top < now ? kSoundLower : kSoundHigher});
}

void Describe(X86Context& ctx, const game::Achievement& a) {
    Screen& s = g_screen;
    ShowImage(ctx, s.big, a.image, a.unlocked);
    Post(ctx, s.description, kSetLabel, PutText(kDescriptionText, a.description));
    Post(ctx, s.state, kSetLabel, PutText(kStateText, a.unlocked ? a.when : a.state));
    Post(ctx, s.points, kSetLabel, PutText(kPointsText, std::to_string(a.points) + " points"));
    ShowRewards(ctx, a.mission);
}

}  // namespace

void game::LoadAchievementImages(X86Context& ctx) {
    std::vector<uint32_t> images = {kLogo};
    images.insert(images.end(), std::begin(kMedalImages), std::end(kMedalImages));
    for (const Achievement& a : Achievements()) images.push_back(a.image);
    LoadMenuImages(ctx, images);
}

void game::OpenAchievementsScreen(X86Context& ctx, uint32_t player) {
    uint32_t record = kRecords + (player & 0xFF) * kRecordSize;
    if (!R32(record + kRecordPage)) return;
    LoadAchievementImages(ctx);
    uint32_t page = Find(record);
    if ((!page || page != g_screen.page) && !Build(ctx, record)) return;
    Fill(ctx);
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, kPageId, 0});
    UpdateAchievementsScreen(ctx, g_screen.page);
}

void game::UpdateAchievementsScreen(X86Context& ctx, uint32_t page) {
    Screen& s = g_screen;
    if (!page || page != s.page || R32(page + kId) != kPageId) return;
    KeepColours(ctx);
    int count = int(s.achievements.size());
    int selected = int(Post(ctx, s.list, kSelectedRow));
    if (selected != s.selected && selected >= 0 && selected < count) {
        s.selected = selected;
        Describe(ctx, s.achievements[size_t(selected)]);
    }
    int top = int(R32(s.list + kListTop));
    int row = std::clamp(selected - top, 0, kRows - 1);
    G<int16_t>(s.card + kRect + 2) = int16_t(kListY + kRowsAt + row * kRowTall + 1);
    if (top == s.top) return;
    s.top = top;
    PlaceBar(top, count);
    for (int i = 0; i < kRows; i++) {
        bool shown = top >= 0 && top + i < count;
        if (!shown) {
            ShowPicture(ctx, s.thumbs[i], nullptr);
            continue;
        }
        const Achievement& a = s.achievements[size_t(top + i)];
        ShowImage(ctx, s.thumbs[i], a.image, a.unlocked);
    }
}

bool game::PointAtAchievementsBar(X86Context& ctx, uint32_t page, int x, int y, bool down, bool click) {
    Screen& s = g_screen;
    if (!page || page != s.page || R32(page + kId) != kPageId) return false;
    int count = int(s.achievements.size()), length = BarLength(count), last = std::max(count - kRows, 1);
    bool over = x >= kBarX - kBarReach && x < kBarX + kBarW + kBarReach && y >= kBarY && y < kBarY + kBarH;
    if (!down) s.dragged = false;
    if (click && over) {
        int at = G<int16_t>(s.bar + kRect + 2);
        s.dragged = true;
        s.held_at = y >= at && y < at + length ? y - at : length / 2;
    }
    if (!s.dragged) return over;
    int room = std::max(kBarH - length, 1);
    int top = (std::clamp(y - s.held_at - kBarY, 0, room) * last + room / 2) / room;
    ScrollTo(ctx, top);
    return true;
}

bool game::HasAchievementsScreen() { return true; }

// a widget's box in its style, cdecl (widget, pictures, x, y, width, height): a light one behind a list, which this
// page does without, and the choice of Paris Prelude's version too, with the scrollbar's; no pictures hides them
X86_EXTERN_FUNC(__imp__sub_00071E00);
X86_FUNC(sub_00071E00) {
    uint32_t widget = R32(ctx.esp + 4);
    if (widget && widget == g_screen.list && R32(widget + kId) == kListId) return kernel::Return(ctx, 0, 0);
    if (game::ParisDriveBox(widget)) kernel::W32(ctx.esp + 8, 0);
    __imp__sub_00071E00(ctx, base);
}

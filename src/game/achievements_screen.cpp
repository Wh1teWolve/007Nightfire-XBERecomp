// The achievements' page is made as the menu loader (0x93960) makes the pages in the menus' file. Its look is that of the file's pages, the title, the
// logo and the swept corner where they have them. It is made again whenever the player's menus were, as they free all
// their pages when they close. The images are the menus' own (menu_images.h).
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

constexpr uint32_t kCornerId = 0x10000224;
constexpr uint32_t kListId = 0x10000A00;  // ours, as the rest of the page's that change
constexpr uint32_t kDescriptionId = 0x10000A01;
constexpr uint32_t kImageId = 0x10000A02;

constexpr uint32_t kOrange = 0x73330FC0;  // a choice not selected
constexpr uint32_t kShade = 0xD8000000;  // ARGB
constexpr uint32_t kLogo = 0x0300016D;
constexpr uint32_t kCorner = 0x0300014C;

// layout, 640x480
constexpr int kRows = 5;
constexpr int kRowTall = 48;
constexpr int kRowsAt = 19;  // the list leaves room for a heading
constexpr int kListX = 50, kListY = 84, kListW = 392, kListH = kRowsAt + kRows * kRowTall + 4;
constexpr int kThumb = 42;
constexpr int kThumbX = kListX + 4;
constexpr int kSideX = 452, kSideY = 103, kSideW = 138;
constexpr int kBig = 136;

constexpr uint32_t kMaxText = 160;
enum Slot { kTitleText, kCountText, kLegendText, kDescriptionText, kStateText, kPointsText, kCellText, kSlots };
struct Screen {
    uint32_t page = 0;
    uint32_t list = 0;
    uint32_t count = 0;
    uint32_t description = 0;
    uint32_t state = 0;
    uint32_t points = 0;
    uint32_t big = 0;
    uint32_t thumbs[kRows] = {};
    std::vector<game::Achievement> achievements;
    int selected = -1;
    int top = -1;
};
Screen g_screen;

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
    MakeText(ctx, record, kPlainId, {50, 40, 376, 17, 26}, PutText(kTitleText, game::GameText("Achievements")), false);
    s.count = MakeText(ctx, record, kPlainId, {50, 56, 376, 17, 26}, Slot(kCountText), false);
    PutText(kLegendText, "~V " + game::GameText("Scroll") + "  ~B " + game::GameText("Back"));
    MakeText(ctx, record, kPlainId, {50, 419, 540, 21, 26}, Slot(kLegendText), true);
    MakeMenuImage(ctx, record, kPlainId, {434, 38, 156, 43, 26}, kLogo);
    if (movie) MakeMenuImage(ctx, record, kCornerId, {0x181, 0xE2, 255, 255, 45}, kCorner);
    else MakeShade(ctx, record);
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
    s.state = MakeText(ctx, record, kPlainId, {kSideX, kSideY + kBig + 10, kSideW, 17, 26}, Slot(kStateText), true);
    s.points = MakeText(ctx, record, kPlainId, {kSideX, kSideY + kBig + 30, kSideW, 17, 26}, Slot(kPointsText), true);
    s.description = MakeText(ctx, record, kPlainId, {50, 360, 540, 17, 26}, Slot(kDescriptionText), true);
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

void Describe(X86Context& ctx, const game::Achievement& a) {
    Screen& s = g_screen;
    ShowImage(ctx, s.big, a.image, a.unlocked);
    Post(ctx, s.description, kSetLabel, PutText(kDescriptionText, a.description));
    Post(ctx, s.state, kSetLabel, PutText(kStateText, a.unlocked ? a.when : a.state));
    Post(ctx, s.points, kSetLabel, PutText(kPointsText, std::to_string(a.points) + " points"));
}

}  // namespace

void game::OpenAchievementsScreen(X86Context& ctx, uint32_t player) {
    uint32_t record = kRecords + (player & 0xFF) * kRecordSize;
    if (!R32(record + kRecordPage)) return;
    std::vector<uint32_t> images = {kLogo, kCorner};
    for (const Achievement& a : Achievements()) images.push_back(a.image);
    LoadMenuImages(ctx, images);
    uint32_t page = Find(record);
    if ((!page || page != g_screen.page) && !Build(ctx, record)) return;
    Fill(ctx);
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, kPageId, 0});
    UpdateAchievementsScreen(ctx, g_screen.page);
}

void game::UpdateAchievementsScreen(X86Context& ctx, uint32_t page) {
    Screen& s = g_screen;
    if (!page || page != s.page || R32(page + kId) != kPageId) return;
    int count = int(s.achievements.size());
    int selected = int(Post(ctx, s.list, kSelectedRow));
    if (selected != s.selected && selected >= 0 && selected < count) {
        s.selected = selected;
        Describe(ctx, s.achievements[size_t(selected)]);
    }
    int top = int(R32(s.list + kListTop));
    if (top == s.top) return;
    s.top = top;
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

bool game::HasAchievementsScreen() { return true; }

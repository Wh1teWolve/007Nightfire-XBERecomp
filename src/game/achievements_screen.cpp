// The achievements' page is made as the menu loader (0x93960) makes the pages in the menus' file. Its look is that of the
// file's pages, the title, the logo and the swept corner where they have them, or the pause menu's in a mission. It is made again whenever the player's menus were, as they free all
// their pages when they close. The images are the menus' own (menu_images.h).
#include "common/save_keep.h"
#include "game/achievements_screen.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "common/achievements.h"
#include "common/notice_pictures.h"
#include "common/mouse_keyboard.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/menu_images.h"
#include "game/menu_scrollbar.h"
#include "game/menu_widgets.h"
#include "game/panel_art.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using namespace game::widgets;

constexpr uint32_t kPageId = 0x40000070;  // past the game's own, the last of which is 0x40000053
constexpr uint32_t kMainMenuId = 0x40000002;
constexpr uint32_t kDossierId = 0x4000002B;  // game/dossier.cpp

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
constexpr int kSideX = 432, kSideY = 92, kSideW = 176;  // midway between the scrollbar and the pause frame's rim
constexpr int kBig = 112;
// under the big icon: the name, the description in up to kLines lines (keep them that short in achievements.cpp), then a gap and,
// always in the same place, the state with the points; the rewards below, in their two columns
constexpr int kLines = 4, kLineTall = 18, kLineLetters = 21;  // letters a line holds, about
// the texts are wider than they show, centred under the icon: the game cuts a centred text well short of its width
constexpr int kTextW = 240, kTextX = kSideX + kSideW / 2 - kTextW / 2;
constexpr int kDescriptionY = kSideY + kBig + 32, kStateGap = 10;
// the scrollbar, between the list's arrows
constexpr int kBarX = kListX + kListW - 13, kBarY = kListY + 18, kBarW = 10, kBarH = kListH - 36;
// the grid the list can give way to (Y): the icons alone, over the list's place, the side as it was
constexpr int kGridCols = 6, kGridRows = 4, kCell = 60, kCellTall = 61, kIcon = 48;
constexpr int kGridX = kListX + 2, kGridY = kListY + kRowsAt - 4;
constexpr int kGridCard = 56;
constexpr int kGridMade = kGridRows + 1;  // a row more, coming in or going out as the grid slides
constexpr int kOff = -400;  // where a card waits while its view is not shown
constexpr uint32_t kMenuUp = 26, kMenuDown = 27, kMenuLeft = 28, kMenuRight = 29, kMenuY = 32, kMenuX = 33, kMenuBack = 34;
constexpr uint32_t kPlaySound = 0x730F0, kSoundLower = 3, kSoundHigher = 4;
constexpr int kLegendX = 50, kLegendY = 419, kLegendW = 540, kLegendH = 21;
constexpr uint32_t kReadAction = 0x72E20, kRecordPort = 0x1CC, kPressedOrAgain = 4 | 8;
// what a mission's medals give: two lines of two, each a medal and the reward's name; the medals no taller than a line
constexpr int kRewardsY = 368, kRewardTall = 21, kMedal = 20;
constexpr int kRewardX[] = {50, 320}, kRewardW = 230;

// a mission's rewards, by medal from bronze: the mission's level, then from +0x1C the texts of their names
constexpr int kMedals = 4;
constexpr uint32_t kRewards = 0x17F478;
constexpr uint32_t kRewardSize = 0x40;
constexpr uint32_t kRewardCount = 12;
constexpr uint32_t kRewardNames = 0x1C;
using game::kMedalImages;
constexpr uint32_t kProfile = 0x25D6E8;
constexpr uint32_t kLookUpReward = 0xB1740;  // (profile, level, medal from 1, give, result), its +0x0C: had already
constexpr uint32_t kTextOf = 0x6D460;        // (id, 0)

constexpr uint32_t kMaxText = 160;
enum Slot {
    kTitleText,
    kCountText,
    kLegendText,
    kNameText,
    kDescriptionText,  // one a line
    kLastLine = kDescriptionText + kLines - 1,
    kStateText,
    kCellText,
    kRewardText,  // one a medal
    kSlots = kRewardText + kMedals
};
struct Screen {
    uint32_t page = 0;
    bool outlined = true;  // the list's rows, as on the menus' movie
    uint32_t list = 0;
    uint32_t count = 0;
    uint32_t name = 0;
    uint32_t description[kLines] = {};
    uint32_t state = 0;
    uint32_t big = 0;
    uint32_t thumbs[kRows + 1] = {};  // one more for the row coming in as the list slides
    uint32_t thumb_alpha[kRows + 1] = {};
    int thumb_y[kRows + 1] = {};
    bool thumb_shown[kRows + 1] = {};
    float list_shown = -1;  // the list's first row as it slides there
    int list_first = -1;    // the row the thumbs' pictures start from
    float card_row = -1;    // the row the card is at as it glides
    uint32_t card = 0;
    uint32_t cells[kGridCols * kGridMade] = {};
    uint32_t cell_alpha[kGridCols * kGridMade] = {};
    int cell_y[kGridCols * kGridMade] = {};
    bool cell_shown[kGridCols * kGridMade] = {};
    uint32_t grid_card = 0;
    bool grid = true;  // as the page opens first
    int grid_top = -1;  // the first row of icons shown
    int grid_want = -1;  // the first row the wheel or the scrollbar would have shown next
    int grid_at = -1;    // the grid's choice, which the list is held to
    float grid_shown = -1;  // the first row as it slides there
    int grid_first = -1;    // the row the cells' pictures start from
    float card_x = -1, card_y = -1;  // the selected card as it glides
    std::chrono::steady_clock::time_point last;
    bool dossier = false;  // offered, from the main menu
    game::ScrollBar bar;
    uint32_t medals[kMedals] = {};
    uint32_t rewards[kMedals] = {};
    uint32_t reward_colours[kMedals] = {kSand, kSand, kSand, kSand};
    uint32_t legend = 0;
    uint32_t legend_colour = kSand;
    int frames = 0;  // since it opened
    std::vector<game::Achievement> achievements;
    int selected = -1;
    int top = -1;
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
    ShowPicture(ctx, widget, game::AchievementImage(hash, !bright));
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

std::string Legend(bool grid, bool dossier) {
    return "~V " + game::GameText("Scroll") + "  ~Y " + game::GameText(grid ? "List view" : "Grid view") +
           (dossier ? "  ~X " + game::GameText("Dossier") : std::string()) + "  ~B " + game::GameText("Back");
}

// the page shown again past the codename page, from the Dossier opened from the main menu: it has no page before it
// to go back to
bool g_back_to_menu = false;

bool Build(X86Context& ctx, uint32_t record) {
    uint32_t from = R32(record + kRecordPage);
    uint32_t from_id = R32(from + kId);
    uint32_t page = kernel::CallGuest(ctx, kRecordMessage, {record, kMakePage, kPageId, 0});
    if (!page) return false;
    bool movie = from_id == kMainMenuId;  // a mission shows none
    g_back_to_menu = false;
    kernel::W32(page + kPageMovie, movie ? kSubPageMovie : 0);
    Finish(ctx, record, Make(ctx, record, kPageId, kRegion, {0, 0, 640, 480, 0}, 0));
    Screen s;
    s.page = page;
    uint32_t title = MakeText(ctx, record, kPlainId, {50, 40, 376, 17, 26}, PutText(kTitleText, game::GameText("Achievements")), false);
    s.count = MakeText(ctx, record, kPlainId, {50, 56, 376, 17, 26}, Slot(kCountText), false);
    s.dossier = movie;
    PutText(kLegendText, Legend(false, s.dossier));
    s.legend = MakeText(ctx, record, kPlainId, {kLegendX, kLegendY, kLegendW, kLegendH, 26}, Slot(kLegendText), true);
    MakeMenuImage(ctx, record, kPlainId, {434, 38, 156, 43, 26}, kLogo);
    if (!movie) {
        MakeShade(ctx, record);
        MakeFrame(ctx, record);
        s.legend_colour = kInk;
    }
    s.card = MakeImage(ctx, record, kPlainId, {kCardX, kListY + kRowsAt + 1, kCardW, kCardH, 40},
                       game::SelectedCard(kCardW, kCardH));
    s.bar.Make(ctx, record, kBarX, kBarY, kBarW, kBarH, kRows, int(game::Achievements().size()));
    s.list = Make(ctx, record, kListId, kList, {kListX, kListY, kListW, kListH, 25}, 3, 1);
    Post(ctx, s.list, kColumnWidth, 0, 100);
    Post(ctx, s.list, kTextColour, kSand);
    Post(ctx, s.list, kSelectedColour, kOrange);
    Post(ctx, s.list, kSetFlags, kSelectable);
    Finish(ctx, record, s.list);
    for (int i = 0; i <= kRows; i++) {
        Place p{kThumbX, kListY + kRowsAt + i * kRowTall + (kRowTall - kThumb) / 2, kThumb, kThumb, 24};
        s.thumbs[i] = MakeMenuImage(ctx, record, i < kRows ? kImageId + uint32_t(i) : kPlainId, p, kLogo);
        s.thumb_y[i] = p.y;
        s.thumb_alpha[i] = 0xFF;
        s.thumb_shown[i] = true;
    }
    s.grid_card = MakeImage(ctx, record, kPlainId, {kGridX, kOff, kGridCard, kGridCard, 40}, game::SelectedCard(kGridCard, kGridCard));
    for (int i = 0; i < kGridCols * kGridMade; i++) {
        int x = kGridX + i % kGridCols * kCell + (kCell - kIcon) / 2, y = kGridY + i / kGridCols * kCellTall + (kCellTall - kIcon) / 2;
        s.cells[i] = MakeMenuImage(ctx, record, kImageId + kRows + 1 + uint32_t(i), {x, y, kIcon, kIcon, 24}, kLogo);
        ShowPicture(ctx, s.cells[i], nullptr);
        s.cell_alpha[i] = 0xFF;
        s.cell_y[i] = y;
    }
    s.big = MakeMenuImage(ctx, record, kImageId + kRows, {kSideX + (kSideW - kBig) / 2, kSideY, kBig, kBig, 26}, kLogo);
    int y = kSideY + kBig + 6;
    s.name = MakeText(ctx, record, kPlainId, {kTextX, y, kTextW, 17, 26}, Slot(kNameText), true);
    Colour(ctx, s.name, kOrange);
    for (int i = 0; i < kLines; i++)
        s.description[i] = MakeText(ctx, record, kPlainId, {kTextX, kDescriptionY + i * kLineTall, kTextW, 17, 26}, Slot(kDescriptionText + i), true);
    s.state = MakeText(ctx, record, kPlainId, {kTextX, kDescriptionY + kLines * kLineTall + kStateGap, kTextW, 17, 26}, Slot(kStateText), true);
    for (int i = 0; i < kMedals; i++) {
        int x = kRewardX[i % 2], y = kRewardsY + i / 2 * kRewardTall;
        // the medal's own picture, its coloured 007, twice as wide as tall
        s.medals[i] = MakeMenuImage(ctx, record, kPlainId, {x - 4, y + (17 - kMedal) / 2, kMedal * 2, kMedal, 26}, kMedalImages[i]);
        s.rewards[i] = MakeText(ctx, record, kPlainId, {x + kMedal * 2 - 2, y, kRewardW, 17, 26}, Slot(kRewardText + i), false);
    }
    s.outlined = movie;
    if (!movie) {  // as the pause menu's own texts, which stand on its dark glass without
        for (uint32_t text : {title, s.count, s.legend, s.list, s.state, s.name}) Post(ctx, text, kOutline, 0);
        for (uint32_t text : s.description) Post(ctx, text, kOutline, 0);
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
    s.selected = s.top = s.grid_top = s.grid_at = s.grid_first = -1;
    s.grid_shown = s.card_x = s.card_y = -1;
    s.list_shown = s.card_row = -1;
    s.list_first = -1;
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
        ShowPicture(ctx, s.medals[i], game::MenuImage(kMedalImages[i], !had));  // the medal's own colour, dark till won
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

// the words in lines of about kLineLetters, the last ending in dots when there is more
std::vector<std::string> WrapLines(const std::string& text) {
    std::vector<std::string> lines(1);
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find(' ', at);
        if (end == std::string::npos) end = text.size();
        std::string word = text.substr(at, end - at);
        at = end + 1;
        if (!lines.back().empty() && lines.back().size() + 1 + word.size() > size_t(kLineLetters)) lines.emplace_back();
        if (!lines.back().empty()) lines.back() += ' ';
        lines.back() += word;
    }
    if (lines.size() > size_t(kLines)) {
        lines.resize(kLines);
        lines.back() += "...";
    }
    return lines;
}

void Describe(X86Context& ctx, const game::Achievement& a) {
    Screen& s = g_screen;
    ShowImage(ctx, s.big, a.image, a.unlocked);
    Post(ctx, s.name, kSetLabel, PutText(kNameText, a.title));
    std::vector<std::string> lines = WrapLines(a.description);
    for (int i = 0; i < kLines; i++)
        Post(ctx, s.description[i], kSetLabel, PutText(kDescriptionText + i, i < int(lines.size()) ? lines[i] : ""));
    // LOCKED (10 points)
    std::string state = (a.unlocked ? a.when : a.state) + " (" + std::to_string(a.points) + " points)";
    Post(ctx, s.state, kSetLabel, PutText(kStateText, state));
    ShowRewards(ctx, a.mission);
}

}  // namespace

namespace {
void ShowView(X86Context& ctx, bool grid);
}

// the medals' 007s have no ring of their own and are set in the items' empty one, as all the others are round: they
// are twice as wide as tall and would be squeezed into a square
namespace {
constexpr std::pair<uint32_t, float> kUnringed[] = {
    {0x0300013D, 0.66f}, {0x03000140, 0.66f}, {0x0300013E, 0.66f}, {0x0300013F, 0.66f}};

// the part of the ring it is set in, 0 for one with its own
float PartOfRing(uint32_t hash) {
    for (auto [unringed, part] : kUnringed)
        if (hash == unringed) return part;
    return 0;
}
}  // namespace

const game::KeyPicture* game::AchievementImage(uint32_t hash, bool dark) {
    const float part = PartOfRing(hash);
    return part > 0 ? RingedMenuImage(hash, part, dark) : MenuImage(hash, dark);
}

void game::KeepAchievementPictures(X86Context& ctx) {
    static bool kept = false;
    if (kept) return;
    kept = true;
    std::vector<uint32_t> images;
    for (const Achievement& a : Achievements())
        if (std::ranges::find(images, a.image) == images.end()) images.push_back(a.image);
    if (NoticePicturesKept(images)) return;
    LoadAchievementImages(ctx);
    std::vector<NoticePicture> pictures;
    for (uint32_t image : images) {
        const float part = PartOfRing(image);
        if (std::optional<MenuPixels> p = part > 0 ? RingedImagePixels(image, part) : MenuImagePixels(image))
            pictures.push_back({image, p->width, p->height, p->bgra});
    }
    KeepNoticePictures(pictures);
}

void game::LoadAchievementImages(X86Context& ctx) {
    std::vector<uint32_t> images = {kLogo, game::kRing};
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
    ShowView(ctx, g_screen.grid);  // as it was left
    UpdateAchievementsScreen(ctx, g_screen.page);
}

namespace {

bool Pressed(X86Context& ctx, uint32_t record, uint32_t action, uint32_t state = 4) {
    return kernel::CallGuest(ctx, kReadAction, {G<uint16_t>(record + kRecordPort), action, state}) & 0xFFFF;
}

uint32_t RecordOf(uint32_t page) {
    for (uint32_t i = 0; i < 4; i++)
        if (R32(kRecords + i * kRecordSize + kRecordPage) == page) return kRecords + i * kRecordSize;
    return 0;
}

// the list's rows or the grid of icons: the one not shown has its pictures and card put away
void ShowView(X86Context& ctx, bool grid) {
    Screen& s = g_screen;
    s.grid = grid;
    s.top = s.grid_top = s.grid_first = -1;  // to show their pictures again
    s.grid_at = -1;
    s.grid_shown = s.card_x = s.card_y = -1;
    s.list_shown = s.card_row = -1;
    s.list_first = -1;
    // the grid keeps the list shown, its rows clear, for the arrows by the scrollbar; it stays one to be selected, as
    // one that is not draws its arrows elsewhere. The page's keys then move no cursor to it, and the mouse keeps off it
    // (PointAtAchievements)
    constexpr uint32_t kClear = 0x00000001;  // RGBA, all but unseen: 0 stands for the colour as it was
    Post(ctx, s.list, kTextColour, grid ? kClear : kSand);
    Post(ctx, s.list, kSelectedColour, grid ? kClear : kOrange);
    Post(ctx, s.list, kOutline, !grid && s.outlined ? 1u : 0u);
    // the list draws its selected row in a light of its own whatever its colours: the grid's rows say nothing
    // (an empty text leaves a cell as it was)
    for (size_t i = 0; i < s.achievements.size(); i++) {
        const game::Achievement& a = s.achievements[i];
        Post(ctx, s.list, kSetCell, uint32_t(i) << 16 | 1, PutText(kCellText, grid ? " " : a.title));
        Post(ctx, s.list, kSetCell, uint32_t(i) << 16 | 2, PutText(kCellText, grid ? " " : a.state));
    }
    kernel::W32(s.page + kPageNav, grid ? 0 : 2);
    kernel::W32(s.page + kPageFocus, grid ? s.big : s.list);  // the grid takes the keys here, as the lobby's page has an image
    if (grid) {
        for (uint32_t thumb : s.thumbs) ShowPicture(ctx, thumb, nullptr);
        G<int16_t>(s.card + kRect + 2) = int16_t(kOff);
    } else {
        for (uint32_t cell : s.cells) ShowPicture(ctx, cell, nullptr);
        G<int16_t>(s.grid_card + kRect + 2) = int16_t(kOff);
    }
    Post(ctx, s.legend, kSetLabel, PutText(kLegendText, Legend(grid, s.dossier)));
}

// the grid's keys move the choice a cell, on into the next row and back into the one before, or a row up and down; the
// list follows it
void MoveInGrid(X86Context& ctx, uint32_t record, int count) {
    Screen& s = g_screen;
    int at = std::clamp(s.grid_at, 0, std::max(count - 1, 0)), to = at;
    if (Pressed(ctx, record, kMenuLeft, kPressedOrAgain) && at) to = at - 1;
    if (Pressed(ctx, record, kMenuRight, kPressedOrAgain) && at + 1 < count) to = at + 1;
    if (Pressed(ctx, record, kMenuUp, kPressedOrAgain) && at >= kGridCols) to = at - kGridCols;
    if (Pressed(ctx, record, kMenuDown, kPressedOrAgain) && at / kGridCols < (count - 1) / kGridCols) to = std::min(at + kGridCols, count - 1);
    if (to != at) kernel::CallGuest(ctx, kPlaySound, {to < at ? kSoundLower : kSoundHigher});
    s.grid_at = to;
}

// the list under the grid keeps the grid's choice: its own keys would move it a row of the list
void HoldList(X86Context& ctx, int count) {
    Screen& s = g_screen;
    int selected = int(Post(ctx, s.list, kSelectedRow));
    if (s.grid_at < 0 || s.grid_at >= count) s.grid_at = std::clamp(selected, 0, std::max(count - 1, 0));
    if (selected != s.grid_at) Post(ctx, s.list, kSelectRow, uint32_t(s.grid_at));
}

float Seconds() {
    Screen& s = g_screen;
    auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - s.last).count();
    s.last = now;
    return std::clamp(dt, 0.0f, 0.1f);
}

// from now to where it is going, quickly and slowing as it gets there
float Ease(float now, float to, float dt) {
    if (now < -0.5f) return to;
    float next = now + (to - now) * (1 - std::exp(-dt * 16));
    return std::abs(to - next) < 0.02f ? to : next;
}

int GridRows(int count) { return (count + kGridCols - 1) / kGridCols; }
int LastGridTop(int count) { return std::max(GridRows(count) - kGridRows, 0); }

// the grid shows from row top on, the choice going as many rows with it
void ScrollGrid(X86Context& ctx, int count, int top) {
    Screen& s = g_screen;
    int now = s.grid_top < 0 ? 0 : s.grid_top;
    top = std::clamp(top, 0, LastGridTop(count));
    if (top == now || count <= 0) return;
    int at = std::max(s.grid_at, 0), to = std::clamp(at + (top - now) * kGridCols, 0, count - 1);
    s.grid_want = top;
    s.grid_at = to;
    kernel::CallGuest(ctx, kPlaySound, {top < now ? kSoundLower : kSoundHigher});
}

// the grid slides to its rows: the cells go up or down by the part of a row it has still to go, those past its top or
// bottom fading as they leave
void ShowGrid(X86Context& ctx, int count, float dt) {
    Screen& s = g_screen;
    int at = std::max(s.grid_at, 0);
    int row = at / kGridCols, rows = (count + kGridCols - 1) / kGridCols;
    int top = s.grid_want >= 0 ? s.grid_want : s.grid_top < 0 ? 0 : s.grid_top;
    s.grid_want = -1;
    if (row < top) top = row;
    if (row >= top + kGridRows) top = row - kGridRows + 1;
    top = std::clamp(top, 0, std::max(rows - kGridRows, 0));
    if (top != s.grid_top) {
        s.grid_top = top;
        // the bar as the list's would stand for the same rows
        int last_list_top = std::max(count - kRows, 1), last_grid_top = std::max(rows - kGridRows, 1);
        s.bar.Show(top * last_list_top / last_grid_top);
    }
    s.grid_shown = Ease(s.grid_shown, float(top), dt);
    int first = int(std::floor(s.grid_shown));
    float part = s.grid_shown - float(first);
    for (int i = 0; i < kGridCols * kGridMade; i++) {
        int r = i / kGridCols, index = (first + r) * kGridCols + i % kGridCols;
        float down = float(r) - part;  // rows from the grid's top
        float out = down < 0 ? -down : std::max(down - float(kGridRows - 1), 0.0f);
        uint32_t alpha = uint32_t(std::lround(std::clamp(1 - out * 1.2f, 0.0f, 1.0f) * 255));
        bool shown = index < count && alpha > 8;
        if (first != s.grid_first) {
            if (index < count) {
                const game::Achievement& a = s.achievements[size_t(index)];
                ShowImage(ctx, s.cells[i], a.image, a.unlocked);
            } else {
                ShowPicture(ctx, s.cells[i], nullptr);
            }
            s.cell_shown[i] = index < count;
            s.cell_alpha[i] = 0x100;  // to be set again
        }
        if (shown != s.cell_shown[i]) Post(ctx, s.cells[i], kSetFlags, (s.cell_shown[i] = shown) ? kStill : kAway);
        int y = kGridY + int(std::lround(down * kCellTall)) + (kCellTall - kIcon) / 2;
        if (y != s.cell_y[i]) G<int16_t>(s.cells[i] + kRect + 2) = int16_t(s.cell_y[i] = y);
        if (shown && alpha != s.cell_alpha[i]) Colour(ctx, s.cells[i], 0x7F7F7F00 | (s.cell_alpha[i] = alpha));
    }
    s.grid_first = first;
    // the card glides to the choice, and goes with the rows
    float x = float(kGridX + at % kGridCols * kCell + (kCell - kGridCard) / 2);
    float y = float(kGridY + (row - top) * kCellTall + (kCellTall - kGridCard) / 2);
    s.card_x = Ease(s.card_x, x, dt);
    s.card_y = Ease(s.card_y, y, dt);
    G<int16_t>(s.grid_card + kRect) = int16_t(std::lround(s.card_x));
    float shown_y = std::clamp(s.card_y + (float(top) - s.grid_shown) * kCellTall, float(kGridY),
                               float(kGridY + (kGridRows - 1) * kCellTall + (kCellTall - kGridCard) / 2));
    G<int16_t>(s.grid_card + kRect + 2) = int16_t(std::lround(shown_y));
}

// the list slides to its rows as the grid does: the game's rows are drawn moved by the part of a row still to go (the
// list's draw, below), one more row at the edge they come from, and the thumbs and the card go with them
void ShowList(X86Context& ctx, int count, int selected, float dt) {
    Screen& s = g_screen;
    int top = int(R32(s.list + kListTop));
    if (top != s.top) {
        s.top = top;
        s.bar.Show(top);
    }
    s.list_shown = std::clamp(Ease(s.list_shown, float(top), dt), float(top - 1), float(top + 1));
    int first = int(std::floor(s.list_shown));
    float part = s.list_shown - float(first);
    for (int i = 0; i <= kRows; i++) {
        int index = first + i;
        float down = float(i) - part;
        float out = down < 0 ? -down : std::max(down - float(kRows - 1), 0.0f);
        uint32_t alpha = uint32_t(std::lround(std::clamp(1 - out * 1.2f, 0.0f, 1.0f) * 255));
        bool shown = index >= 0 && index < count && alpha > 8;
        if (first != s.list_first) {
            if (index >= 0 && index < count) {
                const game::Achievement& a = s.achievements[size_t(index)];
                ShowImage(ctx, s.thumbs[i], a.image, a.unlocked);
            } else {
                ShowPicture(ctx, s.thumbs[i], nullptr);
            }
            s.thumb_shown[i] = !shown;  // a picture set shows the widget, whatever it was
            s.thumb_alpha[i] = 0x100;  // to be set again
        }
        if (shown != s.thumb_shown[i]) Post(ctx, s.thumbs[i], kSetFlags, (s.thumb_shown[i] = shown) ? kStill : kAway);
        int y = kListY + kRowsAt + int(std::lround(down * kRowTall)) + (kRowTall - kThumb) / 2;
        if (y != s.thumb_y[i]) G<int16_t>(s.thumbs[i] + kRect + 2) = int16_t(s.thumb_y[i] = y);
        if (shown && alpha != s.thumb_alpha[i]) Colour(ctx, s.thumbs[i], 0x7F7F7F00 | (s.thumb_alpha[i] = alpha));
    }
    s.list_first = first;
    if (selected < 0) return;
    s.card_row = Ease(s.card_row, float(selected), dt);
    float y = std::clamp(float(kListY + kRowsAt + 1) + (s.card_row - s.list_shown) * kRowTall, float(kListY + kRowsAt + 1),
                         float(kListY + kRowsAt + 1 + (kRows - 1) * kRowTall));
    G<int16_t>(s.card + kRect + 2) = int16_t(std::lround(y));
}

// The saved codenames as the Select Codename page (0x40000025) lists them, 32 bytes each from its name: New Codename,
// Default (play without saving), then the saves. A codename's progress (medals, rewards, scores) is in the game only
// once it is loaded, which that page does as a save is pressed in its list (0x8C360), going on to the difficulty
// (0x40000023) once loaded. 0x17D550 is the row loaded, 999 for none.
constexpr uint32_t kSaveList = 0x2251B8, kSaveEntry = 32, kFirstSave = 2, kMostSaves = 16;
constexpr uint32_t kLoadedRow = 0x17D550, kLoadedName = 0x17D558;
constexpr uint32_t kCodenamesPage = 0x40000025, kDifficultyPage = 0x40000023;
constexpr uint32_t kDossierFirst = 0x4000003A, kDossierLast = 0x4000003D;  // its Records, Rewards, Gadgets, Weapons
int g_codename_to_load = -1;   // its row, as the page opens
bool g_load_for_dossier = false;  // from its press until the page after it, which is the Dossier then
bool g_back_to_list = false;      // the Dossier so opened: Back to the page goes on to the achievements

std::string EntryName(uint32_t row) {
    const char* name = static_cast<const char*>(kernel::HostPtr(kSaveList + row * kSaveEntry));
    return std::string(name, strnlen(name, kSaveEntry));
}

// the codename to read the Dossier from, when none is loaded: the last one played, else the first saved; -1 for none
int CodenameToLoad() {
    std::string last = game::LastCodename();
    int first = -1;
    for (uint32_t row = kFirstSave; row < kFirstSave + kMostSaves; row++) {
        std::string name = EntryName(row);
        if (name.empty()) break;
        if (name == last) return int(row);
        if (first < 0) first = int(row);
    }
    return first;
}

// the dossier's page over this one: Back comes here again (game/dossier.cpp has it open as from the mission select).
// From the main menu no codename is loaded yet, so the last one played is loaded first, as the codename page would
void OpenDossier(X86Context& ctx, uint32_t record) {
    bool loaded = R32(kLoadedRow) < kFirstSave + kMostSaves && G<char>(kLoadedName) != 0;  // a save or Default
    int row = loaded ? -1 : CodenameToLoad();
    if (row < 0) {
        kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, kDossierId, 0});
        return;
    }
    LOGR("achievements: loading the codename %s for the Dossier", EntryName(uint32_t(row)).c_str());
    g_codename_to_load = row;
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, kCodenamesPage, 0});
}

}  // namespace

void game::UpdateAchievementsScreen(X86Context& ctx, uint32_t page) {
    Screen& s = g_screen;
    if (!page || page != s.page || R32(page + kId) != kPageId) return;
    KeepColours(ctx);
    int count = int(s.achievements.size());
    uint32_t record = RecordOf(page);
    float dt = Seconds();
    if (record && Pressed(ctx, record, kMenuY)) ShowView(ctx, !s.grid);
    if (record && s.dossier && Pressed(ctx, record, kMenuX)) return OpenDossier(ctx, record);
    if (s.grid) HoldList(ctx, count);
    if (record && s.grid) MoveInGrid(ctx, record, count);
    if (s.grid) {  // a notch a row, as the list's
        int notches = input::TakeMenuWheel();
        if (notches) ScrollGrid(ctx, count, (s.grid_top < 0 ? 0 : s.grid_top) - notches);
        HoldList(ctx, count);
    }
    int selected = int(Post(ctx, s.list, kSelectedRow));
    if (selected != s.selected && selected >= 0 && selected < count) {
        s.selected = selected;
        Describe(ctx, s.achievements[size_t(selected)]);
    }
    if (s.grid) return ShowGrid(ctx, count, dt);
    ShowList(ctx, count, selected, dt);
}

namespace {

// the legend's part under x, by the button it starts with: 'Y', 'B', or 0 for none
char LegendAt(X86Context& ctx, int x) {
    const Screen& s = g_screen;
    std::string legend = Legend(s.grid, s.dossier);
    uint32_t text = Slot(kLegendText);
    float wide = TextWidth(ctx, text);
    if (wide <= 0) return 0;
    float left = float(kLegendX) + (float(kLegendW) - wide) / 2;
    if (float(x) < left || float(x) >= left + wide) return 0;
    char part = 0;
    // measured from the end: what follows a gap starts with two spaces and a button, a legend's look in any menu (prompts.cpp),
    // so its buttons are measured as they are shown
    for (size_t at = legend.find('~'); at != legend.npos && at + 1 < legend.size(); at = legend.find('~', at + 1)) {
        float from = left;
        if (at) {  // a part goes from halfway through the gap before it
            size_t gap = legend.find_last_not_of(' ', at - 1) + 1;
            float rest = TextWidth(ctx, PutText(kCellText, legend.substr(gap)));
            float spaces = TextWidth(ctx, PutText(kCellText, legend.substr(gap, at - gap)));
            from = left + wide - rest + spaces / 2;
        }
        if (float(x) >= from) part = legend[at + 1];
    }
    return part;
}

}  // namespace

bool game::PointAtAchievements(X86Context& ctx, uint32_t page, int x, int y, bool down, bool click) {
    Screen& s = g_screen;
    if (!page || page != s.page || R32(page + kId) != kPageId) return false;
    // its buttons are pressed as their keys are: going back from here would close the page in the middle of its update
    if (click && y >= kLegendY && y < kLegendY + kLegendH) {
        char part = LegendAt(ctx, x);
        uint32_t action = part == 'Y' ? kMenuY : part == 'X' ? kMenuX : part == 'B' ? kMenuBack : 0;
        if (action) {
            input::PressMenuAction(action);
            return true;
        }
    }
    if (!s.grid) return s.bar.Point(ctx, s.list, x, y, down, click);
    int count = int(s.achievements.size());
    int top = s.grid_top < 0 ? 0 : s.grid_top;
    if (s.bar.Point(x, y, down, click, top, LastGridTop(count), [&](int to) { ScrollGrid(ctx, count, to); })) return true;
    // the list under the grid takes no pointer: a click picks the icon there
    bool over = x >= kListX && x < kListX + kListW && y >= kListY && y < kListY + kListH;
    int column = (x - kGridX) / kCell, row = (y - kGridY) / kCellTall;
    if (click && x >= kGridX && y >= kGridY && column < kGridCols && row < kGridRows) {
        int index = (top + row) * kGridCols + column;
        if (index < count && index != s.grid_at) {
            kernel::CallGuest(ctx, kPlaySound, {index < s.grid_at ? kSoundLower : kSoundHigher});
            s.grid_at = index;
            Post(ctx, s.list, kSelectRow, uint32_t(index));
        }
    }
    return over;
}

bool game::HasAchievementsScreen() { return true; }

bool game::AchievementsList(uint32_t widget) {
    return widget && widget == g_screen.list && R32(widget + kId) == kListId;
}


namespace {

// while our list draws as it slides: its cells' items moved by dy and faded as their middles leave the rows shown
struct Slide {
    int dy = 0;
    float rows = 0;  // where the first row shown starts, page units
};
const Slide* g_slide = nullptr;

// The list's cells by row drawn, five a row; the byte at +0x38 of one is 0xFF while it is not shown. The list puts away
// the row after its last one only where the list goes on, and as it closes only as many as it last drew: at the end of
// the list the row that slid in stayed, under the last one, and then on the menu the page went back to.
void PutExtraRowAway(uint32_t list) {
    constexpr uint32_t kRowCells = 0x280, kCellsInRow = 5, kItemShown = 0x38;
    for (uint32_t i = 0; i < kCellsInRow; i++)
        if (uint32_t item = R32(list + kRowCells + (uint32_t(kRows) * kCellsInRow + i) * 4)) G<uint8_t>(item + kItemShown) = 0xFF;
}

constexpr uint32_t kItemColour = 0x10, kItemY = 0x26;  // RGBA; s16, page units

}  // namespace

// a list's cell, put as an item of its draw: (item, ?, x, y, ...)
X86_EXTERN_FUNC(__imp__sub_00072550);
X86_FUNC(sub_00072550) {
    uint32_t item = R32(ctx.esp + 4);
    __imp__sub_00072550(ctx, base);
    if (!g_slide || !item) return;
    int16_t& y = G<int16_t>(item + kItemY);
    // its row, as the rows go: drawn a whole number of rows from the first, then moved
    float from_first = float(y) - g_slide->rows;
    float in_row = std::fmod(std::fmod(from_first, float(kRowTall)) + kRowTall, float(kRowTall));
    float row = (from_first - in_row + float(g_slide->dy)) / kRowTall;
    y = int16_t(y + g_slide->dy);
    float out = std::max({-row, row - float(kRows - 1), 0.0f});
    uint8_t& alpha = G<uint8_t>(item + kItemColour);
    alpha = uint8_t(std::lround(alpha * std::clamp(1 - out * 1.2f, 0.0f, 1.0f)));
}

// a list's draw (list, its 3rd argument): ours, while it slides, drawn a row longer toward the row coming in, its
// rows moved by the part of a row still to go
X86_EXTERN_FUNC(__imp__sub_00090FC0);
X86_FUNC(sub_00090FC0) {
    Screen& s = g_screen;
    uint32_t list = R32(ctx.esp + 12);
    if (!list || list != s.list || !game::AchievementsList(list)) return __imp__sub_00090FC0(ctx, base);
    if (s.grid || s.list_shown < -0.5f) {
        PutExtraRowAway(list);
        return __imp__sub_00090FC0(ctx, base);
    }
    int count = int(s.achievements.size());
    // where the list itself would go to keep its choice in sight, now, so the shift is from the rows it draws
    int top = int(R32(list + kListTop));
    int selected = int(Post(ctx, list, kSelectedRow));
    if (selected >= 0 && selected < count) {
        if (selected < top) top = selected;
        if (selected >= top + kRows) top = selected - kRows + 1;
    }
    top = std::clamp(top, 0, std::max(count - kRows, 0));
    float shown = std::clamp(s.list_shown, float(top - 1), float(top + 1));
    int16_t& rect_y = G<int16_t>(list + kRect + 2);
    int16_t& rect_h = G<int16_t>(list + kRect + 6);
    int16_t was_y = rect_y, was_h = rect_h;
    int from = top;
    if (shown < float(top) && top > 0) {  // the row above comes in
        from = top - 1;
        rect_y = int16_t(rect_y - kRowTall);
        rect_h = int16_t(rect_h + kRowTall);
    } else if (shown > float(top) && top + kRows < count) {  // the row below
        rect_h = int16_t(rect_h + kRowTall);
    }
    kernel::W32(list + kListTop, uint32_t(from));
    Slide slide;
    slide.dy = int(std::lround((float(top) - shown) * kRowTall));
    slide.rows = float(kListY + kRowsAt);
    g_slide = &slide;
    PutExtraRowAway(list);  // shown again below where one comes in
    __imp__sub_00090FC0(ctx, base);
    g_slide = nullptr;
    rect_y = was_y;
    rect_h = was_h;
    kernel::W32(list + kListTop, uint32_t(top));
}

// the Select Codename page (player, page, ?, message, ...): opened for the Dossier, it loads that codename once open, as
// a press on its row in its list does (0x8C443): 0x7FEF0 with the save's name in eax, 0 in ecx and dl (player, 0, 0xFF,
// its row, 0, 0, the list, 0). This page's handler then runs the load and goes on once it is done.
X86_EXTERN_FUNC(__imp__sub_00085D50);
X86_FUNC(sub_00085D50) {
    constexpr uint32_t kOpening = 0x4C;  // its opening clears the menus' load
    constexpr uint32_t kLoadCodename = 0x7FEF0;
    uint32_t player = R32(ctx.esp + 4), page = R32(ctx.esp + 8), message = R32(ctx.esp + 16);
    __imp__sub_00085D50(ctx, base);
    if (message == kOpening && g_back_to_list) {  // back from the Dossier opened from the achievements
        g_back_to_list = false;
        g_back_to_menu = true;
        kernel::CallGuest(ctx, kRecordMessage, {kRecords + (player & 0xFF) * kRecordSize, kShowPage, kPageId, kQuietly});
        return;
    }
    uint32_t list = page ? R32(page + kPageFocus) : 0;
    if (message == kOpening || g_codename_to_load < 0 || !list) return;
    const X86Context after = ctx;
    uint32_t row = uint32_t(g_codename_to_load);
    g_codename_to_load = -1;
    g_load_for_dossier = true;
    ctx.eax = kSaveList + row * kSaveEntry;
    ctx.ecx = 0;
    ctx.edx = 0;
    kernel::CallGuest(ctx, kLoadCodename, {player, 0, 0xFF, row, 0, 0, list, 0});
    ctx = after;
}

// the menus' way to a page (page, record, widget): the codename loaded for the Dossier goes on to it, not to the difficulty
X86_EXTERN_FUNC(__imp__sub_0007F320);
X86_FUNC(sub_0007F320) {
    uint32_t to = R32(ctx.esp + 4);
    // a saved codename loaded goes on to the difficulty: it is remembered for the Dossier from the main menu
    uint32_t row = R32(kLoadedRow);
    if (to == kDifficultyPage && row >= kFirstSave && row < kFirstSave + kMostSaves && G<char>(kLoadedName))
        game::NoteCodename(static_cast<const char*>(kernel::HostPtr(kLoadedName)));
    if (g_load_for_dossier && to == kDifficultyPage) {
        kernel::W32(ctx.esp + 4, kDossierId);
        g_back_to_list = true;
    } else if (to != kDossierId && to != kCodenamesPage && (to < kDossierFirst || to > kDossierLast)) {
        g_back_to_list = false;  // the Dossier's own Gadgets and Weapons come this way too: Back still goes on
    }
    if (to != kCodenamesPage) g_load_for_dossier = false;
    __imp__sub_0007F320(ctx, base);
}

bool game::AchievementsBackToMenu(X86Context& ctx, uint32_t record) {
    uint32_t page = R32(record + kRecordPage);
    if (!g_back_to_menu || !page || R32(page + kId) != kPageId) return false;
    g_back_to_menu = false;
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, kMainMenuId, 0});
    return true;
}

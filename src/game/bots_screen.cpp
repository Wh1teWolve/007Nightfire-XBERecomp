// Made as cheats_screen.cpp makes its page. The list holds no text, only which row is selected: each row's texts are
// widgets of their own over it, so that they have their own places and colours. One bot's rows are shown on the same
// page in place of everyone's, and going back from them shows everyone's again.
#include "game/bots_screen.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/save_keep.h"
#include "common/translations.h"
#include "game/bot_setup.h"
#include "game/menu_images.h"
#include "game/menu_widgets.h"
#include "game/panel_art.h"
#include "game/pc_fighters.h"
#include "game/xray.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using namespace game::widgets;
namespace bots = game::bots;
using bots::Level;
using bots::Sides;

constexpr uint32_t kPageId = 0x40000073;  // past the game's own, the achievements', the cheats' and the LAN's
constexpr uint32_t kGamesPage = 0x40000027;

// menu records and pages
constexpr uint32_t kRecordPages = 0x98;  // the first page's link, which is at the page's +0xA4
constexpr uint32_t kRecordPage = 0x1BC;
constexpr uint32_t kRecordPort = 0x1CC;  // u16
constexpr uint32_t kPageLink = 0xA4;
constexpr uint32_t kPageFocus = 0xAC;
constexpr uint32_t kPageNav = 0xC0;  // 2 up and down
constexpr uint32_t kPageMovie = 0xC4;
constexpr uint32_t kSubPageMovie = 0x07350048;
constexpr uint32_t kId = 0x18;
constexpr uint32_t kRect = 0x70;              // a widget's, s16: x, y, width, height
constexpr uint32_t kRecordMessage = 0x92C40;  // (record, message, a, b)
constexpr uint32_t kMakePage = 0x43;
constexpr uint32_t kShowPage = 0x44;
constexpr uint32_t kQuietly = 0x19;        // not to go back from, and no page told
constexpr uint32_t kGoBack = 0x5F;         // (0, 0): to the page before, as B
constexpr uint32_t kReadAction = 0x72E20;  // (port, action, state bits)
constexpr uint32_t kMenuLeft = 28, kMenuRight = 29;
constexpr uint32_t kPressedNow = 4;
constexpr uint32_t kTextOf = 0x6D460;  // (id, 0)
constexpr uint32_t kRowOf = 0x7CF70;   // (rows, number, count): its picture, then its name
constexpr uint32_t kCharacterRows = 0x17C8E0, kCharacters = 29, kRowSize = 0x18;
constexpr uint32_t kModeRows = 0x17C7A8, kModes = 13, kMode = 0x26003C;
constexpr uint32_t kPlaySound = 0x730F0;
constexpr uint32_t kSoundLower = 3, kSoundHigher = 4;
// the list's, as options_menu.cpp has them
constexpr uint32_t kAddRow = 0x10;
constexpr uint32_t kSetCell = 0x19;
constexpr uint32_t kColumnWidth = 0x28;
constexpr uint32_t kRowHeight = 0x75;
constexpr uint32_t kSelectRow = 0x1D;
constexpr uint32_t kSelectedRow = 0x34;
constexpr uint32_t kListWraps = 0x569;
constexpr uint32_t kListLoops = 0x26C;
constexpr uint32_t kListRowHeight = 0x530;  // float
constexpr uint32_t kListBar = 0x128;        // its scrollbar, inside it, of two widgets
constexpr uint32_t kBarSecond = 0x94;

constexpr uint32_t kListId = 0x10000A50;
constexpr uint32_t kLogo = 0x0300016D;
constexpr uint32_t kBotsPicture = 0x03000137;

// layout, 640x480
constexpr int kRows = 14;
// as tall as fit with eight bots in a team mode, and the same with fewer
constexpr int kTop = 82, kRowTall = 21;
constexpr int kHeadingTall = 20, kHeadingGap = 4;
constexpr int kX = 50, kY = 78, kWide = 392, kTall = 4 + kRows * kRowTall + 5;
constexpr int kTextTall = 17;
constexpr int kFace = 17;
// a row's texts, from kX
constexpr int kBotNameX = 34, kTeamX = 136, kPersonalityX = 184, kTeamPersonalityX = 208;
constexpr int kValueX = 212, kValueWide = 168;  // a setting's value between its arrows
constexpr int kLevelX = 300, kLevelWide = 88;   // a bot's difficulty between its
constexpr int kArrow = 10;
constexpr int kSideX = 452, kSideWide = 140, kSideY = 84, kBig = 110;
constexpr int kPipsWide = 45, kPipsTall = 8, kPips = 5, kSkillTall = 20;
constexpr int kPanelY = kSideY + kBig + 42, kPanelTall = (bots::kSkills - 1) * kSkillTall + 2;

constexpr uint32_t kWhite = 0x7F7F7FFF, kGold = 0x7F6234FF, kDim = 0x4C4238FF;
constexpr uint32_t kBlue = 0x4A667FFF, kRed = 0x7F4030FF, kGreen = 0x58704CFF, kAmber = 0x7F683CFF, kPale = 0x58687FFF;

enum class Row {
    Blank, Heading,
    Number, LevelOfAll, Bodies, TeamOfAll, Shuffle, Bot,         // everyone's
    Which, Character, Team, OwnLevel, Skill, GiveToAll,  // one's
};
struct Line {
    Row row = Row::Blank;
    int which = 0;  // a Bot's number or a Skill
};

enum Cell { kName, kSide, kKind, kValue, kCells };
enum Slot { kTitle, kSubtitle, kLegend, kNote, kWho, kAbout, kFirstSkill, kFirstCell = kFirstSkill + bots::kSkills };
constexpr int kSlots = kFirstCell + kRows * kCells;
constexpr uint32_t kMaxText = 160;

struct Text {
    uint32_t widget = 0;
    uint32_t colour = 0;
    std::string shown;
};
struct Screen {
    uint32_t page = 0, list = 0;
    uint32_t cards[kRows] = {}, faces[kRows] = {};
    uint32_t outline = 0, left = 0, right = 0, big = 0, panel = 0;
    uint32_t pips[bots::kSkills] = {};
    Text texts[kSlots];
    Line lines[kRows];
    int bot = -1;  // the one whose rows are shown, -1 everyone's
    int selected = 0;
    int frames = 0;  // since it opened
    bool stale = true;
};
Screen g_screen;
save::Keep g_keep{g_screen};

uint32_t PutText(int slot, const std::string& text) {
    static const uint32_t base = mem::AllocSystem(kMaxText * uint32_t(kSlots));
    uint32_t at = base + uint32_t(slot) * kMaxText;
    size_t length = std::min<size_t>(text.size(), kMaxText - 1);
    std::memcpy(kernel::HostPtr(at), text.data(), length);
    G<char>(at + uint32_t(length)) = 0;
    return at;
}

std::string Own(const char* english) { return game::GameText(english); }

std::string GuestText(X86Context& ctx, uint32_t id) {
    uint32_t at = kernel::CallGuest(ctx, kTextOf, {id, 0});
    return at ? std::string(&G<char>(at), strnlen(&G<char>(at), kMaxText - 1)) : std::string();
}

std::string RowName(X86Context& ctx, uint32_t rows, uint32_t number, uint32_t count) {
    uint32_t row = kernel::CallGuest(ctx, kRowOf, {rows, number, count});
    return row ? GuestText(ctx, R32(row + 4)) : std::string();
}

std::string CharacterName(X86Context& ctx, int bot) {
    return RowName(ctx, kCharacterRows, bots::Character(bot), kCharacters);
}

const char* LevelName(Level level, bool all) {
    constexpr const char* kNames[] = {"Easy", "Default", "Hard"};
    if (level == Level::Other) return all ? "Mixed" : "Custom";
    return kNames[int(level)];
}

uint32_t LevelColour(Level level) {
    constexpr uint32_t kColours[] = {kGreen, kAmber, kRed, kPale};
    return kColours[int(level)];
}

// the game's texts for each step of a skill, from the worst: what it is called, and a line on what the bot will do
struct Words {
    uint32_t label, about;
    const char* own = nullptr;  // where the game has no label
};
constexpr Words kPersonalities[] = {{0x10002D0, 0x10002DA}, {0x233, 0x1000080}, {0x234, 0x1000081},
                                    {0x235, 0x1000082},     {0x24A, 0x1000083}, {0x237, 0x1000084},
                                    {0x238, 0x1000085},     {0x239, 0x1000087}, {0x24B, 0x1000086}};
constexpr Words kAccuracies[] = {{0x241, 0x100008B}, {0x242, 0x100008C}, {0x243, 0x100008D}, {0x244, 0x100008E}};
constexpr Words kAggressions[] = {{0x3BD, 0x1000088}, {0x31B, 0x1000089}, {0x31C, 0x100008A}};
constexpr Words kSpeeds[] = {{0x23C, 0x100007D}, {0x23D, 0x100007E}, {0x23E, 0x100007F}};
constexpr Words kReactions[] = {{0x23B, 0x1000096}, {0x23C, 0x1000097}, {0x23D, 0x1000098},           {0x23E, 0x1000099},
                                {0x23F, 0x100009A}, {0, 0x100009B, "Extremely Fast"}, {0, 0x100009C, "Fastest"}};
constexpr Words kRecoveries[] = {{0, 0x10000A3, "Slowest"}, {0, 0x10000A2, "Extremely Slow"}, {0x23B, 0x10000A1}, {0x23C, 0x10000A0},
                                 {0x23D, 0x100009F},        {0x23E, 0x100009E},               {0x23F, 0x100009D}};
constexpr Words kHealths[] = {{0, 0x100008F, "50"},  {0, 0x1000090, "75"},  {0, 0x1000091, "100"},
                              {0, 0x1000092, "125"}, {0, 0x1000093, "150"}, {0, 0x1000094, "175"},
                              {0, 0x1000095, "200"}, {0, 0x1000328, "250"}, {0, 0x1000329, "300"}};
constexpr const Words* kWords[bots::kSkills] = {kPersonalities, kAccuracies, kAggressions, kSpeeds,
                                                kReactions,     kRecoveries, kHealths};
constexpr uint32_t kSkillNames[bots::kSkills] = {0x232, 0, 0x246, 0x247, 0x23A, 0x249, 0x1C6};
constexpr const char* kShortNames[bots::kSkills] = {"", "Accuracy", "Aggression", "Speed", "Reactions", "Recovery", "Health"};
constexpr uint32_t kFixedText = 0x10002D1;  // that its statistics and personality are fixed
constexpr uint32_t kAiBots = 0x1AD, kCharacterText = 0x219;

const Words& WordsOf(int bot, bots::Skill skill) { return kWords[skill][bots::SkillStep(bot, skill)]; }

std::string SkillName(X86Context& ctx, bots::Skill skill) {
    return kSkillNames[skill] ? GuestText(ctx, kSkillNames[skill]) : Own(kShortNames[skill]);
}

std::string SkillValue(X86Context& ctx, int bot, bots::Skill skill) {
    const Words& w = WordsOf(bot, skill);
    return w.own ? Own(w.own) : GuestText(ctx, w.label);
}

// ---- what is on the page ----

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

int RowTall(int row) { return g_screen.lines[row].row == Row::Heading ? kHeadingTall : kRowTall; }

int RowY(int row) {
    int y = kTop;
    for (int i = 0; i <= row; i++) {
        if (g_screen.lines[i].row == Row::Heading) y += kHeadingGap;
        if (i < row) y += RowTall(i);
    }
    return y;
}

void Put(uint32_t widget, int x, int y, int wide, int tall) {
    if (!widget) return;
    Move(widget, x, y);
    G<int16_t>(widget + kRect + 4) = int16_t(wide);
    G<int16_t>(widget + kRect + 6) = int16_t(tall);
}

int CellSlot(int row, int cell) { return kFirstCell + row * kCells + cell; }

const game::KeyPicture* FaceOf(X86Context& ctx, uint32_t character) {
    const char* file = game::PcFighterFace(character);
    if (!file) {
        character = game::PcFighterFaceOf(character);
        uint32_t row = kernel::CallGuest(ctx, kRowOf, {kCharacterRows, character, kCharacters});
        return row ? game::MenuImage(R32(row)) : nullptr;
    }
    static std::map<uint32_t, game::KeyPicture> made;
    auto [it, fresh] = made.try_emplace(character);
    if (fresh) {
        uint32_t side = 0;
        std::vector<uint32_t> pixels = game::RoundPixels(file, side);
        if (!pixels.empty()) it->second = game::MakePicture(int(side), int(side), std::move(pixels));
    }
    return it->second.texture ? &it->second : nullptr;
}

void ArrangeRows() {
    Screen& s = g_screen;
    std::vector<Line> lines;
    if (s.bot < 0) {
        lines = {{Row::Number}, {Row::LevelOfAll}, {Row::Bodies}};
        if (bots::TeamGame()) lines.push_back({Row::TeamOfAll});
        lines.push_back({Row::Shuffle});
        if (bots::Count()) lines.push_back({Row::Heading});
        for (int i = 0; i < bots::Count(); i++) lines.push_back({Row::Bot, i});
    } else {
        lines = {{Row::Which}, {Row::Character}};
        if (bots::TeamGame()) lines.push_back({Row::Team});
        lines.push_back({Row::Skill, bots::kPersonality});
        lines.push_back({Row::OwnLevel});
        lines.push_back({Row::Heading});
        for (int skill = bots::kAccuracy; skill < bots::kSkills; skill++) lines.push_back({Row::Skill, skill});
        lines.push_back({Row::GiveToAll});
    }
    lines.resize(kRows);
    std::ranges::copy(lines, s.lines);
}

bool Shut(int row) {
    if (row < 0 || row >= kRows) return true;
    Row kind = g_screen.lines[row].row;
    return kind == Row::Blank || kind == Row::Heading;
}

// a row that only takes left and right: Enter on it is done with the page, as B
bool Valued(const Line& line) {
    Row kind = line.row;
    return kind != Row::Bot && kind != Row::Shuffle && kind != Row::GiveToAll && kind != Row::Blank && kind != Row::Heading;
}

// one bot's speed or health while all have a player's, or any skill of one whose skills are fixed
bool Set(X86Context& ctx, const Line& line) {
    return bots::Fixed(ctx, g_screen.bot) || (bots::AsPlayer() && bots::OfBody(line.which));
}

// left and right do something to it
bool Changes(X86Context& ctx, const Line& line) {
    switch (line.row) {
        case Row::Blank:
        case Row::Heading:
        case Row::Shuffle:
        case Row::GiveToAll:
            return false;
        case Row::LevelOfAll:
        case Row::TeamOfAll:
            return bots::Count() > 0;
        case Row::Skill:
            return !Set(ctx, line);
        default:
            return true;
    }
}

const char* SidesName(Sides sides) {
    constexpr const char* kNames[] = {"Even", "All MI6", "All Phoenix", "Custom"};
    return kNames[int(sides)];
}

const char* TeamName(int bot) { return bots::OnMi6(bot) ? "MI6" : "Phoenix"; }

// the one at y of the page, kRows for none
int RowAt(int y) {
    for (int row = 0; row < kRows; row++)
        if (!Shut(row) && y >= RowY(row) && y < RowY(row) + RowTall(row)) return row;
    return kRows;
}

void ShowRow(X86Context& ctx, int row) {
    Screen& s = g_screen;
    const Line& line = s.lines[row];
    bool on = row == s.selected, teams = bots::TeamGame();
    bool table = line.row == Row::Bot || line.row == Row::Heading;  // its last text has a bot's place, not a setting's
    uint32_t plain = line.row == Row::Heading ? kGold : on ? kWhite : kSand;
    std::string cells[kCells];
    uint32_t colours[kCells] = {plain, plain, plain, plain};
    int name_x = 8;
    const game::KeyPicture* face = nullptr;
    switch (line.row) {
        case Row::Blank:
            break;
        case Row::Heading:
            name_x = 2;
            cells[kName] = Own(s.bot < 0 ? "BOT" : "SKILLS");
            if (s.bot >= 0) break;
            if (teams) cells[kSide] = Own("TEAM");
            cells[kKind] = Own("PERSONALITY");
            cells[kValue] = Own("LEVEL");
            break;
        case Row::Number:
            cells[kName] = Own("Number of bots");
            cells[kValue] = std::to_string(bots::Count());
            break;
        case Row::LevelOfAll:
            cells[kName] = Own("Difficulty for all");
            cells[kValue] = bots::Count() ? Own(LevelName(bots::LevelOfAll(ctx), true)) : "-";
            break;
        case Row::Bodies:
            cells[kName] = Own("Speed and health");
            cells[kValue] = Own(bots::AsPlayer() ? "Same as players" : "Their own");
            break;
        case Row::TeamOfAll:
            cells[kName] = Own("Teams");
            cells[kValue] = bots::Count() ? Own(SidesName(bots::SidesNow())) : "-";
            break;
        case Row::Shuffle:
            cells[kName] = Own("Shuffle characters");
            break;
        case Row::Bot: {
            constexpr std::string_view kSided = "Phoenix ";  // as the Team column says already, where there is less room
            Level level = bots::LevelOf(ctx, line.which);
            name_x = kBotNameX;
            face = FaceOf(ctx, bots::Character(line.which));
            cells[kName] = CharacterName(ctx, line.which);
            if (teams && cells[kName].starts_with(kSided)) cells[kName].erase(0, kSided.size());
            if (teams) cells[kSide] = TeamName(line.which);
            if (!on) colours[kSide] = bots::OnMi6(line.which) ? kBlue : kRed;
            cells[kKind] = SkillValue(ctx, line.which, bots::kPersonality);
            cells[kValue] = Own(LevelName(level, false));
            if (!on) colours[kValue] = LevelColour(level);
            break;
        }
        case Row::Which:
            cells[kName] = Own("Bot");
            cells[kValue] = std::to_string(s.bot + 1) + " / " + std::to_string(bots::Count());
            break;
        case Row::Character:
            cells[kName] = GuestText(ctx, kCharacterText);
            cells[kValue] = CharacterName(ctx, s.bot);
            break;
        case Row::Team:
            cells[kName] = Own("Team");
            cells[kValue] = TeamName(s.bot);
            break;
        case Row::OwnLevel:
            cells[kName] = Own("Difficulty");
            cells[kValue] = Own(LevelName(bots::LevelOf(ctx, s.bot), false));
            break;
        case Row::Skill:
            cells[kName] = SkillName(ctx, bots::Skill(line.which));
            cells[kValue] = SkillValue(ctx, s.bot, bots::Skill(line.which));
            if (Set(ctx, line)) colours[kValue] = kDim;
            break;
        case Row::GiveToAll:
            cells[kName] = Own("Give these skills to all bots");
            break;
    }
    const int card_tall = RowTall(row) - (line.row == Row::Heading ? 1 : 3);
    const int y = RowY(row) + 1, text_y = y + (card_tall - kTextTall) / 2;
    const int value_x = table ? kLevelX : kValueX, value_wide = table ? kLevelWide : kValueWide;
    const int kind_x = teams ? kTeamPersonalityX : kPersonalityX;
    const int places[kCells] = {name_x, kTeamX, kind_x, value_x};
    // one that is too long is cut where the next begins
    int name_end = line.row == Row::Bot ? (teams ? kTeamX : kind_x) : cells[kValue].empty() ? kWide - 8 : kValueX + kArrow;
    const int widths[kCells] = {name_end - name_x, kind_x - kTeamX, kLevelX + (line.row == Row::Heading ? 22 : 0) - kind_x, value_wide};
    for (int c = 0; c < kCells; c++) {
        Text& text = s.texts[CellSlot(row, c)];
        Move(text.widget, kX + places[c], text_y);
        if (text.widget) G<int16_t>(text.widget + kRect + 4) = int16_t(widths[c]);
        text.shown.clear();  // one moved is laid out anew with its label
        Say(ctx, CellSlot(row, c), cells[c], colours[c]);
    }
    const game::KeyPicture* card = nullptr;
    if (line.row == Row::Heading) card = game::HeadingLine(kWide, card_tall);
    else if (line.row != Row::Blank) card = game::RowCard(kWide, card_tall, on);
    Put(s.cards[row], kX, y, kWide, card_tall);
    Put(s.faces[row], kX + 7, y + (card_tall - kFace) / 2, kFace, kFace);
    ShowPicture(ctx, s.cards[row], card);
    ShowPicture(ctx, s.faces[row], face);
    if (!on) return;
    Put(s.outline, kX, y, kWide, card_tall);
    ShowPicture(ctx, s.outline, game::SelectedOutline(kWide, card_tall));
    bool arrows = Changes(ctx, line);
    int arrow_y = y + (card_tall - kArrow) / 2;
    Move(s.left, kX + value_x + 1, arrow_y);
    Move(s.right, kX + value_x + value_wide - kArrow - 1, arrow_y);
    ShowPicture(ctx, s.left, arrows ? game::SmallArrow(false) : nullptr);
    ShowPicture(ctx, s.right, arrows ? game::SmallArrow(true) : nullptr);
}

const char* AboutLevel(Level level) {
    switch (level) {
        case Level::Easy:
            if (bots::AsPlayer()) return "Bots aim worse, and react and recover more slowly.";
            return "Bots aim worse, react and recover more slowly, and have less health.";
        case Level::Default: return "Every bot keeps the skills its character came with.";
        case Level::Hard: return "Bots aim better, react and recover faster, and are bolder.";
        case Level::Other: return "The bots differ in how good they are.";
    }
    return "";
}

// beside the rows and below them: the bot selected or opened, or what the setting does
void ShowSide(X86Context& ctx) {
    Screen& s = g_screen;
    const Line& line = s.lines[s.selected];
    int bot = s.bot >= 0 ? s.bot : line.row == Row::Bot ? line.which : -1;
    ShowPicture(ctx, s.big, bot >= 0 ? FaceOf(ctx, bots::Character(bot)) : game::MenuImage(kBotsPicture));
    ShowPicture(ctx, s.panel, bot >= 0 ? game::RowCard(kSideWide, kPanelTall, false) : nullptr);
    for (int k = bots::kAccuracy; k < bots::kSkills; k++) {
        auto skill = bots::Skill(k);
        int last = bots::SkillSteps(skill) - 1;
        int lit = bot < 0 ? 0 : 1 + (bots::SkillStep(bot, skill) * (kPips - 1) + last / 2) / last;
        ShowPicture(ctx, s.pips[k], bot < 0 ? nullptr : game::PipRow(kPipsWide, kPipsTall, lit, kPips));
        Say(ctx, kFirstSkill + k, bot < 0 ? "" : Own(kShortNames[k]));
    }
    std::string who, about, note;
    if (bot >= 0) {
        who = CharacterName(ctx, bot);
        about = SkillValue(ctx, bot, bots::kPersonality);
        note = GuestText(ctx, WordsOf(bot, bots::kPersonality).about);
    }
    switch (line.row) {
        case Row::Number:
            who = std::to_string(bots::Count()) + " " + Own(bots::Count() == 1 ? "bot" : "bots");
            if (!bots::TeamGame()) note = Own("In this mode everyone fights everyone.");
            break;
        case Row::LevelOfAll:
            if (!bots::Count()) break;
            who = Own(LevelName(bots::LevelOfAll(ctx), true));
            note = Own(AboutLevel(bots::LevelOfAll(ctx)));
            break;
        case Row::Bodies:
            who = Own(bots::AsPlayer() ? "Same as players" : "Their own");
            note = Own(bots::AsPlayer() ? "All bots move as fast as a player and have a player's health." : "Every bot has the speed and health of its character.");
            break;
        case Row::TeamOfAll: {
            int mi6 = bots::PeopleOn(true), phoenix = bots::PeopleOn(false);
            for (int i = 0; i < bots::Count(); i++) (bots::OnMi6(i) ? mi6 : phoenix)++;
            who = "MI6: " + std::to_string(mi6);
            about = "Phoenix: " + std::to_string(phoenix);
            note = Own("Players count too. Edit a bot to change only its team.");
            break;
        }
        case Row::Shuffle:
            note = Own("Gives every bot another character, with its own personality.");
            break;
        case Row::OwnLevel:
            note = Own("Starts from the character's own skills. The personality stays.");
            break;
        case Row::Skill:
            note = bots::AsPlayer() && bots::OfBody(line.which)
                       ? Own("As a player's. Change it for all bots under Speed and health.")
                       : GuestText(ctx, bots::Fixed(ctx, bot) ? kFixedText : WordsOf(bot, bots::Skill(line.which)).about);
            break;
        case Row::GiveToAll:
            note = Own("Not the personality, and not to characters whose skills are fixed.");
            break;
        default:
            break;
    }
    Say(ctx, kWho, who, kWhite);
    Say(ctx, kAbout, about);
    Say(ctx, kNote, note);
    std::string legend = Changes(ctx, line) ? "~H " + Own("Change") + "  " : "";
    if (line.row == Row::Bot) legend += "~A " + Own("Edit") + "  ";
    else if (line.row == Row::Shuffle || line.row == Row::GiveToAll) legend += "~A " + Own("Select") + "  ";
    else if (Valued(line)) legend += "~A " + Own("Done") + "  ";
    Say(ctx, kLegend, legend + "~B " + Own("Back"));
}

void ShowAll(X86Context& ctx) {
    g_screen.stale = false;
    ArrangeRows();
    Say(ctx, kTitle, RowName(ctx, kModeRows, R32(kMode), kModes));
    Say(ctx, kSubtitle, GuestText(ctx, kAiBots));
    for (int row = 0; row < kRows; row++) ShowRow(ctx, row);
    ShowSide(ctx);
}

void Select(X86Context& ctx, int row) {
    g_screen.selected = row;
    g_screen.stale = true;
    Post(ctx, g_screen.list, kSelectRow, uint32_t(row));
}

// the selection passes over the rows that are none, the way it was going
int PassShut(X86Context& ctx, int selected) {
    if (!Shut(selected)) return selected;
    int was = g_screen.selected;
    int by = selected == was - 1 || (was == 0 && selected == kRows - 1) ? kRows - 1 : 1;
    selected = std::clamp(selected, 0, kRows - 1);
    for (int i = 0; i < kRows && Shut(selected); i++) selected = (selected + by) % kRows;
    Post(ctx, g_screen.list, kSelectRow, uint32_t(selected));
    return selected;
}

// ---- what its rows do ----

uint32_t g_record = 0;  // the menus' whose page ours is

int Turn(int now, int step, int count) { return ((now + step) % count + count) % count; }

void Change(X86Context& ctx, int step) {
    Screen& s = g_screen;
    const Line line = s.lines[s.selected];
    if (!Changes(ctx, line)) return;
    switch (line.row) {
        case Row::Number:
            bots::SetCount(ctx, Turn(bots::Count(), step, bots::Most() + 1));
            break;
        case Row::LevelOfAll:
            bots::SetLevelOfAll(ctx, Level(Turn(int(bots::LevelOfAll(ctx)), step, bots::kLevels + 1)));
            break;
        case Row::Bodies:
            bots::SetAsPlayer(!bots::AsPlayer());
            break;
        case Row::TeamOfAll: {
            constexpr int kSides = 3;  // to choose from
            int now = int(bots::SidesNow());
            bots::SetSides(ctx, Sides(now < kSides ? Turn(now, step, kSides) : 0));
            break;
        }
        case Row::Bot:
        case Row::OwnLevel: {
            int bot = line.row == Row::Bot ? line.which : s.bot;
            Level now = bots::LevelOf(ctx, bot);
            bots::SetLevel(ctx, bot, now == Level::Other ? Level::Default : Level(Turn(int(now), step, bots::kLevels)));
            break;
        }
        case Row::Which:
            s.bot = Turn(s.bot, step, bots::Count());
            break;
        case Row::Character:
            bots::ChangeCharacter(ctx, s.bot, step);
            break;
        case Row::Team:
            bots::ChangeSide(ctx, s.bot);
            break;
        case Row::Skill:
            bots::ChangeSkill(ctx, s.bot, bots::Skill(line.which), step);
            break;
        default:
            return;
    }
    kernel::CallGuest(ctx, kPlaySound, {step < 0 ? kSoundLower : kSoundHigher});
    s.stale = true;
}

bool Up(uint32_t page) { return page && page == g_screen.page && R32(page + kId) == kPageId; }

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
    uint32_t from = R32(R32(record + kRecordPage) + kId);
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
    text(kNote, {20, 386, 600, 17, 26}, true);
    MakeImage(ctx, record, kPlainId, {434, 34, 156, 43, 26}, game::MenuImage(kLogo));
    s.list = Make(ctx, record, kListId, kList, {kX, kY, kWide, kTall, 45}, 3, 1);
    Post(ctx, s.list, kColumnWidth, 0, 100);
    Colour(ctx, s.list, kSand);
    Post(ctx, s.list, kSetFlags, kSelectable);
    Finish(ctx, record, s.list);
    s.outline = image({kX, kTop, kWide, kRowTall, 40});
    s.left = image({kX, kTop, kArrow, kArrow, 24});
    s.right = image({kX, kTop, kArrow, kArrow, 24});
    for (int row = 0; row < kRows; row++) {
        int y = kTop;  // until it is shown
        s.cards[row] = image({kX, y, kWide, kRowTall, 41});
        s.faces[row] = image({kX + 7, y, kFace, kFace, 24});
        text(CellSlot(row, kName), {kX + 8, y, 204, kTextTall, 26}, false);
        text(CellSlot(row, kSide), {kX + kTeamX, y, 64, kTextTall, 26}, false);
        text(CellSlot(row, kKind), {kX + kPersonalityX, y, 100, kTextTall, 26}, false);
        text(CellSlot(row, kValue), {kX + kValueX, y, kValueWide, kTextTall, 26}, true);
    }
    s.big = image({kSideX + (kSideWide - kBig) / 2, kSideY, kBig, kBig, 26});
    text(kWho, {kSideX, kSideY + kBig + 4, kSideWide, kTextTall, 26}, true);
    text(kAbout, {kSideX, kSideY + kBig + 22, kSideWide, kTextTall, 26}, true);
    s.panel = image({kSideX, kPanelY, kSideWide, kPanelTall, 41});
    for (int skill = bots::kAccuracy; skill < bots::kSkills; skill++) {
        int y = kPanelY + 1 + (skill - 1) * kSkillTall;
        text(kFirstSkill + skill, {kSideX + 5, y, 86, kTextTall, 26}, false);
        s.pips[skill] = image({kSideX + kSideWide - kPipsWide - 4, y + 5, kPipsWide, kPipsTall, 24});
    }
    kernel::W32(page + kPageNav, 2);
    kernel::W32(page + kPageFocus, s.list);
    uint32_t list = s.list;
    g_screen = std::move(s);
    G<uint8_t>(list + kListWraps) = 0;
    Post(ctx, list, kRowHeight, 100);
    float line = G<float>(list + kListRowHeight);
    if (line > 0) Post(ctx, list, kRowHeight, uint32_t(float(kRowTall) / line * 100.0f + 0.5f));
    static const uint32_t nothing = [] {
        uint32_t at = mem::AllocSystem(2);
        G<uint16_t>(at) = ' ';
        return at;
    }();
    for (int row = 0; row < kRows; row++) Post(ctx, list, kSetCell, Post(ctx, list, kAddRow) << 16, nothing);
    G<uint8_t>(list + kListLoops) = 1;
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, from, kQuietly});
    return true;
}

bool Open(X86Context& ctx, uint32_t record) {
    std::vector<uint32_t> images = {kLogo, kBotsPicture};
    for (uint32_t i = 0; i < kCharacters; i++) images.push_back(R32(kCharacterRows + i * kRowSize));
    game::LoadMenuImages(ctx, images);
    uint32_t page = Find(record);
    if ((!page || page != g_screen.page) && !Build(ctx, record)) return false;
    g_screen.bot = -1;
    g_screen.frames = 0;
    bots::SetCount(ctx, bots::Count());
    ArrangeRows();
    Select(ctx, 0);
    ShowAll(ctx);
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, kPageId, 0});
    return true;
}

// while a page comes up its texts go to the colours they were made with, so theirs are set again after it has
void KeepColours(X86Context& ctx) {
    constexpr int kUpBy = 45;
    Screen& s = g_screen;
    if (s.frames > kUpBy || s.frames++ % 5) return;
    for (const Text& t : s.texts)
        if (t.widget) Colour(ctx, t.widget, t.colour);
}

}  // namespace

bool game::ShowBotsInstead(X86Context& ctx, uint32_t record, uint32_t page_id, uint32_t how) {
    if (page_id != kGamesPage || how == kQuietly || !R32(record + kRecordPage)) return false;
    const X86Context before = ctx;
    bool shown = Open(ctx, record);
    ctx = before;
    return shown;
}

bool game::LeaveBot(X86Context& ctx, uint32_t record) {
    Screen& s = g_screen;
    if (!Up(R32(record + kRecordPage)) || s.bot < 0) return false;
    const X86Context before = ctx;
    int bot = std::exchange(s.bot, -1), row = 0;
    ArrangeRows();
    while (row < kRows && !(s.lines[row].row == Row::Bot && s.lines[row].which == bot)) row++;
    Select(ctx, row % kRows);
    ctx = before;
    return true;
}

void game::UpdateBotsScreen(X86Context& ctx, uint32_t record, bool input) {
    Screen& s = g_screen;
    if (!Up(R32(record + kRecordPage))) return;
    g_record = record;
    int selected = PassShut(ctx, int(Post(ctx, s.list, kSelectedRow)));
    if (std::exchange(s.selected, selected) != selected) s.stale = true;
    if (input) {
        for (auto [action, step] : {std::pair{kMenuLeft, -1}, std::pair{kMenuRight, 1}}) {
            if (kernel::CallGuest(ctx, kReadAction, {G<uint16_t>(record + kRecordPort), action, kPressedNow}) & 0xFFFF) Change(ctx, step);
        }
    }
    if (s.stale) ShowAll(ctx);
    KeepColours(ctx);
}

bool game::PointAtBotArrows(X86Context& ctx, uint32_t page, int x, int y, bool click) {
    Screen& s = g_screen;
    constexpr int kReach = 18;
    if (!click || !Up(page)) return false;
    int row = RowAt(y);
    if (row != s.selected || Shut(row) || !Changes(ctx, s.lines[row])) return false;
    bool table = s.lines[row].row == Row::Bot;
    int left = kX + (table ? kLevelX : kValueX), right = left + (table ? kLevelWide : kValueWide);
    bool lower = x >= left - 4 && x < left + kReach, higher = x >= right - kReach && x < right + 4;
    if (lower || higher) Change(ctx, lower ? -1 : 1);
    return lower || higher;
}

void game::PickBotRow(X86Context& ctx, uint32_t page, uint32_t widget) {
    Screen& s = g_screen;
    if (!Up(page) || widget != s.list) return;
    int row = int(Post(ctx, s.list, kSelectedRow));
    if (Shut(row)) return;
    s.selected = row;
    s.stale = true;
    const Line line = s.lines[row];
    if (line.row == Row::Shuffle) return bots::Shuffle(ctx);
    if (line.row == Row::GiveToAll) return bots::GiveSkillsToAll(ctx, s.bot);
    if (Valued(line)) {
        if (g_record) kernel::CallGuest(ctx, kRecordMessage, {g_record, kGoBack, 0, 0});
        return;
    }
    if (line.row != Row::Bot) return;
    s.bot = line.which;
    ArrangeRows();
    Select(ctx, 1);
}

int game::BotRowAt(uint32_t list, int y) { return BotsList(list) ? RowAt(y) : -1; }

bool game::BotRowValued(uint32_t list, int row) { return BotsList(list) && !Shut(row) && Valued(g_screen.lines[row]); }

bool game::BotRowShut(uint32_t list, int row) { return BotsList(list) && Shut(row); }

bool game::BotsList(uint32_t widget) { return widget && widget == g_screen.list && R32(widget + kId) == kListId; }

bool game::BotsListBar(uint32_t widget) {
    uint32_t bar = g_screen.list + kListBar;
    return (widget == bar || widget == bar + kBarSecond) && BotsList(g_screen.list);
}

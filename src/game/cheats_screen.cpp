// The cheat list: the codes SECRET UNLOCKS takes (0x7D110) and the driving missions' button cheats, with what each does
// and an icon that tells what can be earned in play from what only a cheat gives. The codes unlock missions and medal
// rewards, whose names, pictures and medals come from the game's own tables. Selecting a code hands it to the game as
// the keypad does, and leaves one whose unlocks are all there alone, as the game's answer would take them away. The
// driving cheats are switched on and off here and applied by src/driving/cheats.cpp. Made as achievements_screen.cpp
// makes its page. The keypad stays what a controller opens; Y goes from one to the other.
#include "common/save_keep.h"
#include "game/cheats_screen.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "app/app.h"
#include "common/driving_cheats.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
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

constexpr uint32_t kPageId = 0x40000071;  // past the game's own and the achievements'
constexpr uint32_t kCodenamePage = 0x4000001D;
constexpr uint32_t kKeypadPage = 0x40000020;
constexpr uint32_t kEntersCheat = 0x25D7DE;  // byte: the keypad takes a cheat's code, not a new codename

// menu records
constexpr uint32_t kRecordPages = 0x98;  // the first page's link, which is at the page's +0xA4
constexpr uint32_t kRecordPage = 0x1BC;
constexpr uint32_t kRecordPort = 0x1CC;  // u16
constexpr uint32_t kPageLink = 0xA4;
constexpr uint32_t kPageFocus = 0xAC;
constexpr uint32_t kPageNav = 0xC0;  // 2 up and down
constexpr uint32_t kPageMovie = 0xC4;
constexpr uint32_t kSubPageMovie = 0x07350048;
constexpr uint32_t kId = 0x18;
constexpr uint32_t kParent = 0x0C;
// guest functions and messages
constexpr uint32_t kRecordMessage = 0x92C40;  // (record, message, a, b)
constexpr uint32_t kMakePage = 0x43;
constexpr uint32_t kShowPage = 0x44;
constexpr uint32_t kQuietly = 0x19;  // not to go back from, and no page told
constexpr uint32_t kGoBack = 0x5F;
constexpr uint32_t kStringText = 0x6D460;  // (string id, 0, 0): its text
constexpr uint32_t kReadAction = 0x72E20;  // (port, action, state bits)
constexpr uint32_t kMenuLeft = 28, kMenuRight = 29;
constexpr uint32_t kMenuY = 32;
constexpr uint32_t kPressedNow = 4;
constexpr uint32_t kRect = 0x70;  // a widget's, s16: x, y, width, height
constexpr uint32_t kRecords = 0x25F1D0;
constexpr uint32_t kRecordSize = 0x1D8;
// the game's popup (player, text, value, with a choice, alternate choice), and its answer once, 0 while none
constexpr uint32_t kAsk = 0x75FB0;
constexpr uint32_t kTakeAnswer = 0x761A0;
constexpr uint32_t kAnswerYes = 3;
constexpr uint32_t kEnterCode = 0x7D110;  // (code)
constexpr uint32_t kProfileChanged = 0x25D7DD;  // byte: leaving the Codename page asks to save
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

// the codename's unlocks: a bit a reward, and the missions, whose rows have a picture, a name, an id and whether open
constexpr uint32_t kRewardsWon = 0x25D6E8;
constexpr uint32_t kMissions = 0x17C580;
constexpr uint32_t kMissionSize = 0x18;
constexpr uint32_t kMissionName = 0x04;
constexpr uint32_t kMissionLevel = 0x0C;
constexpr uint32_t kMissionOpen = 0x10;
constexpr uint32_t kMissionCount = 12;
// the medals' rewards, a row a mission: its level, then by medal from bronze a bit and its kind, the text, the picture
constexpr uint32_t kRewards = 0x17F478;
constexpr uint32_t kRewardsSize = 0x40;
constexpr uint32_t kRewardBit = 0x04;  // each of the three by 4 times the medal, from 1
constexpr uint32_t kRewardText = 0x18;
constexpr uint32_t kRewardImage = 0x2C;
constexpr uint32_t kUpgrade = 4;  // the kind whose equal entries take the bits after the first's (0xB1740)
constexpr uint32_t kMedals = 4;
constexpr uint32_t kMedalNames[] = {0, 0x309, 0x308, 0x307, 0x306};
constexpr uint32_t kSecretUnlocks = 0x10002D4;
constexpr uint32_t kMissionHow = 0x1000009;  // "Continue playing to unlock this mission."

constexpr uint32_t kListId = 0x10000A10;  // ours, as the rest of the page's that change
constexpr uint32_t kImageId = 0x10000A12;
constexpr uint32_t kHintId = 0x10000A30;  // on the keypad's page

constexpr uint32_t kLogo = 0x0300016D;
constexpr uint32_t kEarnedIcon = 0x0300019C;  // the trophy
constexpr uint32_t kCheatIcon = 0x0300013A;   // the gold 007

// layout, 640x480
constexpr int kRows = 12;
constexpr int kRowTall = 22;
constexpr int kRowsAt = 4;
constexpr int kListX = 50, kListY = 76, kListW = 412, kListH = kRowsAt + kRows * kRowTall + 4;
constexpr int kIcon = 18;
constexpr int kIconX = kListX + 6;
// the card under each row, clear of the scrollbar, which is between the list's arrows
constexpr int kCardX = kListX, kCardW = kListW - 20, kCardH = kRowTall - 2;
constexpr int kBarW = 10, kBarX = kListX + kListW - 13, kBarY = kListY + 18, kBarH = kListH - 36;
constexpr int kSideX = 468, kSideY = 92, kSideW = 124;
constexpr int kBig = 124;

enum class Gives { Nothing, Driving, Mission, Reward, Upgrades, Group };
struct Cheat {
    Gives gives;
    const char* code;  // a heading's text
    uint32_t which = 0;  // a DrivingCheat, a mission's number, or a reward's bit, the first for Upgrades
    uint32_t level = 0;  // how many of the upgrades from that bit on
    uint64_t group = 0;  // the rewards' bits; none for all the missions
    const char* label = "";
    const char* how = "";
    uint32_t image = 0;
};
constexpr uint32_t kAllMissions = ~0u;

constexpr Cheat Heading(const char* label) { return {Gives::Nothing, label}; }
constexpr Cheat Driving(const char* code, uint32_t which, const char* label, const char* how, uint32_t image) {
    return {Gives::Driving, code, which, 0, 0, label, how, image};
}
constexpr Cheat Mission(const char* code, uint32_t which) { return {Gives::Mission, code, which}; }
constexpr Cheat Reward(const char* code, uint32_t bit) { return {Gives::Reward, code, bit}; }
constexpr Cheat Upgrades(const char* code, uint32_t bit, uint32_t level) { return {Gives::Upgrades, code, bit, level}; }
constexpr Cheat Group(const char* code, uint64_t bits, const char* label, const char* how, uint32_t image) {
    return {Gives::Group, code, 0, 0, bits, label, how, image};
}

constexpr Cheat kCheats[] = {
    Heading("DRIVING"),
    // the driving missions', their sequences at 0x1CA418 of Driving.xbe
    Driving("~B~B~B~B", game::kSuperBullets, "Super bullets", "Your shots explode and do double damage.", 0x03000102),
    Driving("~X~Y~Y~X~Y~B", game::kBerserk, "Berserk",
            "Full health, unlimited ammo, super bullets and double speed.", 0x03000191),
    Driving("~X~Y~B~X~Y~B", game::kDoubleSpeed, "Double speed", "The whole mission runs twice as fast.", 0x03000139),
    Driving("~X~B~B~X", game::kSpeedTrails, "Speed trails", "The speed blur is always on.", 0x03000103),
    Driving("~B~Y~X~B~B", game::kDoubleArmour, "Double armour", "Twice the armour on your vehicle.", 0x0300009E),
    Driving("~B~Y~X~B~B~B", game::kTripleArmour, "Triple armour", "Three times the armour on your vehicle.", 0x0300009E),
    Driving("~B~Y~X~B~B~B~B", game::kQuadrupleArmour, "Quadruple armour", "Four times the armour on your vehicle.",
            0x0300009E),
    Driving("~X~B~Y~X~Y", game::kDriveSuv, "Drive an SUV", "Enemies Vanquished in an SUV. It does not score.", 0x03000193),
    Driving("~B~B~X~X~Y", game::kBonusRace, "Bonus race", "A race in place of Enemies Vanquished. It does not score.",
            0x030000B2),
    // the keypad's, as 0x7D110's own table has them
    Heading("MISSIONS"),
    Group("PASSPORT", 0, "All missions", "Play on to open each mission.", 0x0300013B),
    Mission("POWDER", 2),
    Mission("TRACTION", 3),
    Mission("BONSAI", 4),
    Mission("HIGHRISE", 5),
    Mission("MELTDOWN", 6),
    Mission("FLAME", 7),
    Mission("AQUA", 8),
    Mission("PARADISE", 9),
    Mission("BLASTOFF", 10),
    Mission("VACUUM", 11),
    Heading("UPGRADES"),
    Group("Q LAB", 0x000000000124964F, "All upgrades", "Earn gold medals.", 0x03000137),
    Upgrades("AU PP7", 0, 1),
    Upgrades("P2000", 0, 2),
    Upgrades("AU P2K", 0, 3),
    Upgrades("SCOPE", 9, 1),
    Upgrades("MAGAZINE", 9, 2),
    Reward("LIFTOFF", 3),
    Reward("SHUTTER", 6),
    Reward("SLEEPY", 12),
    Reward("SESAME", 15),
    Reward("ZAP", 18),
    Reward("PHOTON", 21),
    Reward("LAUNCH", 24),
    Heading("MP SKINS"),
    Group("PARTY", 0x00FFEFC000000000, "All MP skins", "Earn silver and platinum medals.", 0x03000136),
    Reward("BOWLER", 38),
    Reward("BLACKTIE", 39),
    Reward("MARTIAL", 40),
    Reward("BITESIZE", 41),
    Reward("JOELWADE", 41),
    Reward("ASSASSIN", 42),
    Reward("DENTAL", 43),
    Reward("NUMBER 1", 54),
    Reward("VOODOO", 45),
    Reward("JANUS", 46),
    Reward("MIDAS", 47),
    Reward("BADGIRL", 48),
    Reward("SLICK", 49),
    Reward("NUCLEAR", 50),
    Reward("CIRCUS", 51),
    Reward("HEADCASE", 52),
    Reward("BLIMP", 53),
    Reward("HUGE EGO", 53),
    Reward("ZERO G", 55),
    Heading("MP SCENARIOS"),
    Group("GAMEROOM", 0x3F00000000000000, "All MP scenarios", "Earn silver medals.", 0x0300009A),
    Reward("TARGET", 56),
    Reward("TRANSMIT", 57),
    Reward("TEAMWORK", 58),
    Reward("TNT", 59),
    Reward("GUARDIAN", 60),
    Reward("ORBIT", 61),
    Reward("BOOM", 62),
};
constexpr int kCount = int(std::size(kCheats));

constexpr uint32_t kMaxText = 200;
enum Slot { kTitleText, kSubtitleText, kLegendText, kNameText, kHowText, kStateText, kEarnedText, kCheatText, kCellText, kHintText, kWarningText, kSlots };
enum Column { kIconColumn, kCodeColumn, kLabelColumn, kStateColumn };
struct Screen {
    uint32_t page = 0;
    uint32_t list = 0;
    uint32_t name = 0;
    uint32_t how = 0;
    uint32_t state = 0;
    uint32_t legend = 0;
    uint32_t big = 0;
    uint32_t icons[kRows] = {};
    uint32_t cards[kRows] = {};
    uint32_t selected_card = 0;
    game::ScrollBar bar;
    std::string states[kCount];
    int selected = -1;
    int top = -1;
};
Screen g_screen;
struct Keypad {
    uint32_t page = 0;
    uint32_t hint = 0;
};
Keypad g_keypad;
bool g_to_keypad = false;  // Y asked for it
int g_warned_for = -1;     // the cheat to use once the warning is answered
save::Keep g_keep{g_screen, g_keypad};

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

std::string MissionName(X86Context& ctx, uint32_t mission) {
    return GuestText(ctx, R32(kMissions + mission * kMissionSize + kMissionName));
}

uint32_t RewardEntry(uint32_t mission, uint32_t medal) {
    return R32(kRewards + mission * kRewardsSize + kRewardBit + medal * 4);
}

// the medal a reward's bit comes with
struct Medal {
    uint32_t row = 0;  // of kRewards, 0 for none
    uint32_t mission = 0;
    uint32_t medal = 0;
};
Medal MedalFor(uint32_t bit) {
    for (uint32_t m = 0; m < kMissionCount; m++) {
        for (uint32_t k = 1; k <= kMedals; k++) {
            uint32_t entry = RewardEntry(m, k);
            uint32_t own = entry & 0xFFFF;
            if (entry >> 16 == kUpgrade) {
                for (uint32_t before = 0; before < m; before++)
                    for (uint32_t j = 1; j <= kMedals; j++)
                        own += RewardEntry(before, j) == entry;
            }
            if (!entry || own != bit) continue;
            uint32_t row = kRewards + m * kRewardsSize, level = R32(row);
            for (uint32_t i = 0; i < kMissionCount; i++)
                if (R32(kMissions + i * kMissionSize + kMissionLevel) == level) return {row, i, k};
        }
    }
    return {};
}

std::string RewardName(X86Context& ctx, const Medal& m) {
    return m.row ? GuestText(ctx, R32(m.row + kRewardText + m.medal * 4)) : std::string();
}

// "MP Skin - Jaws" as "Jaws"
std::string ShortName(const std::string& name) {
    for (const char* dash : {" - ", " : "}) {
        size_t at = name.find(dash);
        if (at != name.npos) return name.substr(at + 3);
    }
    return name;
}

uint64_t RewardsWon() { return uint64_t(R32(kRewardsWon + 4)) << 32 | R32(kRewardsWon); }
bool MissionOpen(uint32_t mission) { return G<uint8_t>(kMissions + mission * kMissionSize + kMissionOpen) != 0; }

// the bits of the same upgrade, the first's and those counted on from it
std::vector<uint32_t> UpgradeBits(const Cheat& c) {
    std::vector<uint32_t> bits;
    uint32_t entry = kUpgrade << 16 | c.which;
    for (uint32_t m = 0; m < kMissionCount; m++)
        for (uint32_t k = 1; k <= kMedals; k++)
            if (RewardEntry(m, k) == entry) bits.push_back(c.which + uint32_t(bits.size()));
    return bits;
}

bool IsOn(const Cheat& c) {
    uint64_t won = RewardsWon();
    switch (c.gives) {
        case Gives::Nothing:
            return false;
        case Gives::Driving:
            return game::Opt().driving_cheats & c.which;
        case Gives::Mission:
            return MissionOpen(c.which);
        case Gives::Reward:
            return won >> c.which & 1;
        case Gives::Upgrades: {
            std::vector<uint32_t> bits = UpgradeBits(c);
            return std::ranges::count_if(bits, [&](uint32_t bit) { return won >> bit & 1; }) >= int(c.level);
        }
        case Gives::Group:
            if (c.group) return (won & c.group) == c.group;
            for (uint32_t i = 0; i < kMissionCount; i++)
                if (!MissionOpen(i)) return false;
            return true;
    }
    return false;
}

bool IsHeading(int row) { return row >= 0 && row < kCount && kCheats[row].gives == Gives::Nothing; }

// how many of a heading's rows are there or on, those that give all of them aside
std::string CountUnder(int heading) {
    int on = 0, count = 0;
    for (int i = heading + 1; i < kCount && !IsHeading(i); i++) {
        if (kCheats[i].gives == Gives::Group) continue;
        on += IsOn(kCheats[i]);
        count++;
    }
    return std::to_string(on) + " / " + std::to_string(count);
}

std::string StateOf(const Cheat& c) {
    if (c.gives == Gives::Nothing) return CountUnder(int(&c - kCheats));
    bool on = IsOn(c);
    if (c.gives == Gives::Driving) return game::GameText(on ? "ON" : "OFF");
    return game::GameText(on ? "UNLOCKED" : "LOCKED");
}

// the rewards' whole names, with the category the list leaves out
std::string NameOf(X86Context& ctx, const Cheat& c) {
    switch (c.gives) {
        case Gives::Mission:
            return MissionName(ctx, c.which);
        case Gives::Reward:
            return RewardName(ctx, MedalFor(c.which));
        case Gives::Upgrades:
            return RewardName(ctx, MedalFor(c.which)) + " " + std::to_string(c.level);
        default:
            return game::GameText(c.label);
    }
}

std::string LabelOf(X86Context& ctx, const Cheat& c) {
    bool rewards = c.gives == Gives::Reward || c.gives == Gives::Upgrades;
    return rewards ? ShortName(NameOf(ctx, c)) : NameOf(ctx, c);
}

// how to have it without the cheat, or for the driving ones what it does
std::string HowTo(X86Context& ctx, const Cheat& c) {
    switch (c.gives) {
        case Gives::Mission:
            return GuestText(ctx, kMissionHow);
        case Gives::Reward: {
            Medal m = MedalFor(c.which);
            return GuestText(ctx, kMedalNames[m.medal]) + ": " + MissionName(ctx, m.mission);
        }
        case Gives::Upgrades: {
            std::string text;
            std::vector<uint32_t> bits = UpgradeBits(c);
            for (uint32_t bit : bits) {
                Medal m = MedalFor(bit);
                text += text.empty() ? GuestText(ctx, kMedalNames[m.medal]) + ": " : ", ";
                text += MissionName(ctx, m.mission);
            }
            return text + " (" + std::to_string(c.level) + "/" + std::to_string(bits.size()) + ")";
        }
        default:
            return game::GameText(c.how);
    }
}

uint32_t ImageOf(const Cheat& c) {
    if (c.gives == Gives::Mission) return R32(kMissions + c.which * kMissionSize);
    if (c.gives != Gives::Reward && c.gives != Gives::Upgrades) return c.image;
    Medal m = MedalFor(c.which);
    if (!m.row) return kLogo;
    return R32(m.row + kRewardImage + m.medal * 4);
}

uint32_t KindIcon(const Cheat& c) { return c.gives == Gives::Driving ? kCheatIcon : kEarnedIcon; }

uint32_t MakeMenuImage(X86Context& ctx, uint32_t record, uint32_t id, Place p, uint32_t hash) {
    return MakeImage(ctx, record, id, p, game::MenuImage(hash));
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

std::string Legend() {
    return "~V " + game::GameText("Scroll") + "  ~H " + game::GameText("Category") + "  ~A " + game::GameText("Use cheat") + "  ~Y " +
           game::GameText("Keypad") + "  ~B " + game::GameText("Back");
}

int CardY(int row) { return kListY + kRowsAt + row * kRowTall + (kRowTall - kCardH) / 2; }

bool Build(X86Context& ctx, uint32_t record) {
    uint32_t from_id = R32(R32(record + kRecordPage) + kId);
    uint32_t page = kernel::CallGuest(ctx, kRecordMessage, {record, kMakePage, kPageId, 0});
    if (!page) return false;
    kernel::W32(page + kPageMovie, kSubPageMovie);
    Finish(ctx, record, Make(ctx, record, kPageId, kRegion, {0, 0, 640, 480, 0}, 0));
    Screen s;
    s.page = page;
    MakeText(ctx, record, kPlainId, {50, 34, 376, 17, 26}, PutText(kTitleText, GuestText(ctx, kSecretUnlocks)), false);
    MakeText(ctx, record, kPlainId, {50, 51, 376, 17, 26},
             PutText(kSubtitleText, game::GameText("Every code in the game, and what it does")), false);
    s.legend = MakeText(ctx, record, kPlainId, {50, 419, 540, 21, 26}, PutText(kLegendText, Legend()), true);
    MakeMenuImage(ctx, record, kPlainId, {434, 34, 156, 43, 26}, kLogo);
    for (int i = 0; i < kRows; i++)
        s.cards[i] = MakeImage(ctx, record, kPlainId, {kCardX, CardY(i), kCardW, kCardH, 41}, game::RowCard(kCardW, kCardH, false));
    s.selected_card = MakeImage(ctx, record, kPlainId, {kCardX, CardY(1), kCardW, kCardH, 40}, game::SelectedOutline(kCardW, kCardH));
    s.bar.Make(ctx, record, kBarX, kBarY, kBarW, kBarH, kRows, kCount);
    s.list = Make(ctx, record, kListId, kList, {kListX, kListY, kListW, kListH, 25}, 3, 1);
    Post(ctx, s.list, kColumnWidth, 0, 100);
    Colour(ctx, s.list, kSand);
    Post(ctx, s.list, kSetFlags, kSelectable);
    Finish(ctx, record, s.list);
    for (int i = 0; i < kRows; i++) {
        Place p{kIconX, kListY + kRowsAt + i * kRowTall + (kRowTall - kIcon) / 2, kIcon, kIcon, 24};
        s.icons[i] = MakeMenuImage(ctx, record, kImageId + uint32_t(i), p, kCheatIcon);
    }
    s.big = MakeMenuImage(ctx, record, kImageId + kRows, {kSideX, kSideY, kBig, kBig, 26}, kLogo);
    s.state = MakeText(ctx, record, kPlainId, {kSideX, kSideY + kBig + 8, kSideW, 17, 26}, PutText(kStateText, " "), true);
    // what the two icons mean
    int y = kSideY + kBig + 46;
    struct Kind {
        uint32_t icon;
        const char* label;
        int slot;
    };
    for (const Kind& kind : {Kind{kEarnedIcon, "Earned in play", kEarnedText}, Kind{kCheatIcon, "Cheat only", kCheatText}}) {
        MakeMenuImage(ctx, record, kPlainId, {kSideX, y, 24, 24, 26}, kind.icon);
        MakeText(ctx, record, kPlainId, {kSideX + 30, y + 3, kSideW - 30 + 20, 17, 26},
                 PutText(kind.slot, game::GameText(kind.label)), false);
        y += 28;
    }
    s.name = MakeText(ctx, record, kPlainId, {50, 354, 540, 17, 26}, PutText(kNameText, " "), true);
    s.how = MakeText(ctx, record, kPlainId, {50, 373, 540, 21, 26}, PutText(kHowText, " "), true);
    kernel::W32(page + kPageNav, 2);
    kernel::W32(page + kPageFocus, s.list);
    g_screen = std::move(s);
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, from_id, kQuietly});
    return true;
}

void SetCell(X86Context& ctx, uint32_t row, uint32_t column, const std::string& text) {
    Post(ctx, g_screen.list, kSetCell, row << 16 | column, PutText(kCellText, text));
}

void Fill(X86Context& ctx) {
    Screen& s = g_screen;
    s.selected = s.top = -1;
    G<uint8_t>(s.list + kListWraps) = 0;
    Post(ctx, s.list, kRowHeight, 100);
    float line = G<float>(s.list + kListRowHeight);
    if (line > 0) Post(ctx, s.list, kRowHeight, uint32_t(float(kRowTall) / line * 100.0f + 0.5f));
    Post(ctx, s.list, kClearRows);
    Post(ctx, s.list, kColumnWidth, 0, 7);
    Post(ctx, s.list, kAddColumn, 31, 0);
    Post(ctx, s.list, kAddColumn, 39, 0);
    Post(ctx, s.list, kAddColumn, 19, 2);
    for (int i = 0; i < kCount; i++) {
        uint32_t row = Post(ctx, s.list, kAddRow);
        s.states[i] = StateOf(kCheats[i]);
        SetCell(ctx, row, kCodeColumn, IsHeading(i) ? game::GameText(kCheats[i].code) : kCheats[i].code);
        if (!IsHeading(i)) SetCell(ctx, row, kLabelColumn, LabelOf(ctx, kCheats[i]));
        SetCell(ctx, row, kStateColumn, s.states[i]);
    }
    Post(ctx, s.list, kSelectRow, 1);  // under the first heading
    G<uint8_t>(s.list + kListLoops) = 1;
}

void Describe(X86Context& ctx, const Cheat& c) {
    Screen& s = g_screen;
    ShowPicture(ctx, s.big, game::MenuImage(ImageOf(c), !IsOn(c)));
    Post(ctx, s.state, kSetLabel, PutText(kStateText, StateOf(c)));
    bool driving = c.gives == Gives::Driving;
    std::string how = HowTo(ctx, c);
    Post(ctx, s.name, kSetLabel, PutText(kNameText, driving ? how : NameOf(ctx, c)));
    if (driving) {
        how = game::GameText("On a controller: pause, hold") + " ~L " + game::GameText("and press") + " " +
              c.code;
    }
    Post(ctx, s.how, kSetLabel, PutText(kHowText, how));
}

// those that changed, as one code can give what another does
void UpdateStates(X86Context& ctx) {
    Screen& s = g_screen;
    for (int i = 0; i < kCount; i++) {
        std::string state = StateOf(kCheats[i]);
        if (state == s.states[i]) continue;
        s.states[i] = state;
        SetCell(ctx, uint32_t(i), kStateColumn, state);
        if (i == s.selected) Describe(ctx, kCheats[i]);
        s.top = -1;
    }
}

void ShowRows(X86Context& ctx, int top) {
    Screen& s = g_screen;
    s.top = top;
    s.bar.Show(top);
    for (int i = 0; i < kRows; i++) {
        int row = top + i;
        bool shown = row >= 0 && row < kCount, heading = IsHeading(row);
        const game::KeyPicture* card = heading ? game::HeadingLine(kCardW, kCardH) : nullptr;
        if (shown && !heading) card = game::RowCard(kCardW, kCardH, IsOn(kCheats[row]));
        ShowPicture(ctx, s.cards[i], card);
        ShowPicture(ctx, s.icons[i], shown && !heading ? game::MenuImage(KindIcon(kCheats[row])) : nullptr);
    }
}

// the selection passes over the headings, the way it was going; the scrollbar's stays among the rows it shows
int PassHeading(X86Context& ctx, int selected) {
    Screen& s = g_screen;
    if (!IsHeading(selected)) return selected;
    bool up = selected == s.selected - 1;
    if (s.bar.Dragged()) up = selected > int(R32(s.list + kListTop));
    selected = (selected + (up ? kCount - 1 : 1)) % kCount;
    Post(ctx, s.list, kSelectRow, uint32_t(selected));
    return selected;
}

// the first row of the category before or after the selected one's
void ChangeCategory(X86Context& ctx, bool next) {
    constexpr uint32_t kPlaySound = 0x730F0;
    constexpr uint32_t kSoundLower = 3, kSoundHigher = 4;
    int heading = g_screen.selected;
    while (heading > 0 && !IsHeading(heading)) heading--;
    do heading = (heading + (next ? 1 : kCount - 1)) % kCount;
    while (!IsHeading(heading));
    kernel::W32(g_screen.list + kListTop, uint32_t(std::clamp(heading, 0, kCount - kRows)));  // with its heading on top
    Post(ctx, g_screen.list, kSelectRow, uint32_t(heading + 1));
    kernel::CallGuest(ctx, kPlaySound, {next ? kSoundHigher : kSoundLower});
}

void Open(X86Context& ctx, uint32_t record) {
    std::vector<uint32_t> images = {kLogo, kEarnedIcon, kCheatIcon};
    for (const Cheat& c : kCheats) images.push_back(ImageOf(c));
    game::LoadMenuImages(ctx, images);
    uint32_t page = Find(record);
    if ((!page || page != g_screen.page) && !Build(ctx, record)) return;
    Fill(ctx);
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, kPageId, 0});
    game::UpdateCheatsScreen(ctx, record, false);
}

void Use(X86Context& ctx, const Cheat& c) {
    if (c.gives == Gives::Driving) {
        uint32_t& on = game::Opt().driving_cheats;
        bool was = on & c.which;
        for (uint32_t one_of : {game::kArmourCheats, game::kVanquishCheats})
            if (c.which & one_of) on &= ~one_of;
        on = was ? on & ~c.which : on | c.which;
        app::Save();
        LOGR("cheats: driving cheats now %X", on);
        return;
    }
    if (IsOn(c)) return;
    kernel::CallGuest(ctx, kEnterCode, {PutText(kCellText, c.code)});
    if (IsOn(c)) G<uint8_t>(kProfileChanged) = 1;
    LOGR("cheats: %s %s", c.code, IsOn(c) ? "unlocked" : "was not taken");
}

// asks before the first one unlocked, and once answered does it or not
void Pick(X86Context& ctx, int row) {
    const Cheat& c = kCheats[row];
    if (c.gives == Gives::Driving || game::Opt().secrets_warned || IsOn(c)) return Use(ctx, c);
    g_warned_for = row;
    uint32_t player = (R32(g_screen.page + kParent) - kRecords) / kRecordSize;
    uint32_t text = PutText(kWarningText, game::GameText("Unlocking secrets here breaks the game's progression: you no "
                                                         "longer earn them by playing. Unlock anyway?"));
    kernel::CallGuest(ctx, kAsk, {player, text, 0, 1, 0});
}

void TakeAnswer(X86Context& ctx) {
    uint32_t answer = kernel::CallGuest(ctx, kTakeAnswer, {0});
    if (!answer) return;
    int row = std::exchange(g_warned_for, -1);
    LOGR("cheats: the warning was answered %u", answer);
    if (answer != kAnswerYes) return;
    game::Opt().secrets_warned = true;
    app::Save();
    Use(ctx, kCheats[row]);
}

bool Pressed(X86Context& ctx, uint32_t record, uint32_t action) {
    uint32_t port = G<uint16_t>(record + kRecordPort);
    return kernel::CallGuest(ctx, kReadAction, {port, action, kPressedNow}) & 0xFFFF;
}

// the list to the keypad or back, over the Codename page both open from
void Switch(X86Context& ctx, uint32_t record, bool to_keypad) {
    kernel::CallGuest(ctx, kRecordMessage, {record, kGoBack, 0, 0});
    if (R32(R32(record + kRecordPage) + kId) != kCodenamePage) return;
    if (!to_keypad) return Open(ctx, record);
    g_to_keypad = true;
    kernel::CallGuest(ctx, kRecordMessage, {record, kShowPage, kKeypadPage, 0});
    g_to_keypad = false;
}

// the keypad's page for a cheat: Y opens the list. The keyboard types there, and gets the list first.
void UpdateKeypad(X86Context& ctx, uint32_t record, uint32_t page) {
    bool shown = G<uint8_t>(kEntersCheat) && !input::KeyboardActive();
    if (g_keypad.page != page || (g_keypad.hint && R32(g_keypad.hint + kId) != kHintId)) {
        if (!shown) return;
        g_keypad.page = page;
        g_keypad.hint = MakeText(ctx, record, kHintId, {50, 366, 540, 21, 26},
                                 PutText(kHintText, "~Y " + game::GameText("List of cheats")), true);
    }
    constexpr uint32_t kStill = 6, kAway = 7;
    Post(ctx, g_keypad.hint, kSetFlags, shown ? kStill : kAway);
    if (shown && Pressed(ctx, record, kMenuY)) Switch(ctx, record, false);
}

}  // namespace

bool game::ShowCheatsInstead(X86Context& ctx, uint32_t record, uint32_t page_id) {
    if (page_id != kKeypadPage || g_to_keypad || !input::KeyboardActive()) return false;
    uint32_t page = R32(record + kRecordPage);
    if (!page || R32(page + kId) != kCodenamePage) return false;
    Open(ctx, record);
    return true;
}

void game::UpdateCheatsScreen(X86Context& ctx, uint32_t record, bool input) {
    uint32_t page = R32(record + kRecordPage);
    uint32_t id = page ? R32(page + kId) : 0;
    if (id == kKeypadPage && input) return UpdateKeypad(ctx, record, page);
    Screen& s = g_screen;
    if (id != kPageId || page != s.page) return;
    bool answering = g_warned_for >= 0;
    if (answering) TakeAnswer(ctx);
    UpdateStates(ctx);
    int selected = PassHeading(ctx, int(Post(ctx, s.list, kSelectedRow)));
    if (selected != s.selected && selected >= 0 && selected < kCount) {
        s.selected = selected;
        Describe(ctx, kCheats[selected]);
    }
    int top = int(R32(s.list + kListTop));
    if (top != s.top) ShowRows(ctx, top);
    G<int16_t>(s.selected_card + kRect + 2) = int16_t(CardY(std::clamp(selected - top, 0, kRows - 1)));
    if (!input || answering) return;
    if (Pressed(ctx, record, kMenuLeft)) ChangeCategory(ctx, false);
    if (Pressed(ctx, record, kMenuRight)) ChangeCategory(ctx, true);
    if (Pressed(ctx, record, kMenuY)) Switch(ctx, record, true);
}

void game::PickCheat(X86Context& ctx, uint32_t page, uint32_t widget) {
    const Screen& s = g_screen;
    if (page != s.page || widget != s.list || R32(page + kId) != kPageId || g_warned_for >= 0) return;
    int selected = int(Post(ctx, s.list, kSelectedRow));
    if (selected >= 0 && selected < kCount && !IsHeading(selected)) Pick(ctx, selected);
}

bool game::PointAtCheatsBar(X86Context& ctx, uint32_t page, int x, int y, bool down, bool click) {
    Screen& s = g_screen;
    if (!page || page != s.page || R32(page + kId) != kPageId) return false;
    return s.bar.Point(ctx, s.list, x, y, down, click);
}

bool game::CheatHeading(uint32_t list, int row) { return CheatsList(list) && IsHeading(row); }

bool game::CheatsList(uint32_t widget) {
    return widget && widget == g_screen.list && R32(widget + kId) == kListId;
}

bool game::CheatWarningUp() { return g_warned_for >= 0; }

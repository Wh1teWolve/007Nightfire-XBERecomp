#include "game/dossier.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iterator>
#include <map>
#include <numbers>
#include <string>
#include <vector>

#include "common/achievements.h"
#include "common/guest_call.h"
#include "common/translations.h"
#include "d3d/d3d8.h"
#include "d3d/strokes.h"
#include "game/menu_images.h"
#include "game/menu_widgets.h"
#include "game/pc_guns.h"
#include "game/xray.h"
#include "kernel/memory.h"

using kernel::G;
using kernel::R32;
using kernel::W32;

namespace {

constexpr uint32_t kRows = 0x17D168;  // picture, name, description, what improves it, unlocked, text while locked
constexpr uint32_t kRowSize = 0x18;
constexpr uint32_t kGameRows = 27;

constexpr uint32_t kGlock = 2, kMagnum = 3, kStorm = 5, kAims = 7, kSamurai = 14;  // rows
// the first row is one of Bond's two pistols, by what he has earned
struct Pistol {
    uint32_t picture, name, about;
} constexpr kPpk = {0x30000F3, 0x33D, 0x359}, kP99 = {0x30000F2, 0x33E, 0x35A};
constexpr uint32_t kGoldP99 = 0x3C7;  // its name
constexpr uint32_t kNever = 0x3F;  // what improves no weapon

constexpr uint32_t kFirstText = 0x1000980;     // past the game's texts and our others: a name and a description each
constexpr uint32_t kFirstPicture = 0x3000F80;  // past the game's pictures and our others

struct Weapon {
    uint32_t after;     // the game's row it comes after
    const char* name;   // null for a PC gun's own
    const char* about;
    const char* picture;  // null for that of the row
    int gun;            // of pc_guns.h, -1 for the console's
} constexpr kWeapons[] = {
    {kMagnum, "Desert Eagle .50", "Magnum handgun firing .50 rounds. Twice the damage of the .357 model, but only a 7-round clip.",
     "dossier_eagle50", -1},
    {kStorm, nullptr, "Fully automatic machine pistol with a silencer and a 32-round clip.", "dossier_mp9s", 1},
    {kStorm, nullptr, "Compact submachine gun with a 50-round magazine. Fully automatic, with a red dot sight.", "dossier_p90", 0},
    {kAims, nullptr, "Bullpup assault rifle with a 25-round clip. Switch between fully automatic fire and 3-round bursts.",
     "dossier_famas", int(game::kFamas)},
    {kSamurai, nullptr, "Rotary machine gun fed by a 100-round box. Devastating sustained fire, but slow to reload.", "dossier_minigun", 2},
};
constexpr uint32_t kCount = uint32_t(std::size(kWeapons));
constexpr uint32_t kGlockPicture = kFirstPicture + kCount;  // of the Glock 17 as glock.h has it, in place of the game's

// the game's pictures of its guns, drawn again from their models like ours (tools/dossier), where the files are there
struct Redrawn {
    uint32_t picture;
    const char* file;
} constexpr kRedrawn[] = {
    {0x30000F3, "dossier_30000f3"}, {0x30000F2, "dossier_30000f2"}, {0x30000ED, "dossier_30000ed"},
    {0x30000F0, "dossier_30000f0"}, {0x30000E9, "dossier_30000e9"}, {0x30000F8, "dossier_30000f8"},
    {0x30000F6, "dossier_30000f6"}, {0x30000E8, "dossier_30000e8"}, {0x30000EC, "dossier_30000ec"},
    {0x30000FE, "dossier_30000fe"}, {0x30000FA, "dossier_30000fa"}, {0x30000F1, "dossier_30000f1"},
    {0x30000F5, "dossier_30000f5"}, {0x3000191, "dossier_3000191"}, {0x30000EF, "dossier_30000ef"},
};
constexpr uint32_t kFirstRedrawn = kGlockPicture + 1;

// the picture a row shows: the game's own, or ours of the same gun
uint32_t Shown(uint32_t picture) {
    static int there[std::size(kRedrawn)] = {};  // 0 not looked for yet, 1 there, -1 not
    for (uint32_t i = 0; i < std::size(kRedrawn); i++) {
        if (kRedrawn[i].picture != picture) continue;
        if (!there[i]) there[i] = game::HasXrayFile((std::string(kRedrawn[i].file) + ".xrp").c_str()) ? 1 : -1;
        return there[i] > 0 ? kFirstRedrawn + i : picture;
    }
    return picture;
}

bool Here(const Weapon& weapon) {
    if (weapon.gun < 0) return true;
    return weapon.gun == int(game::kFamas) ? game::FamasHere() : game::PcGunsHere();
}

struct Rows {
    uint32_t at, count;
};

// the game's rows as they are now, with the other pistol and ours among them
Rows Ready() {
    static const uint32_t rows = mem::AllocSystem((kGameRows + 1 + kCount) * kRowSize);
    uint32_t count = 0;
    for (uint32_t own = 0; own < kGameRows; own++) {
        uint32_t from = kRows + own * kRowSize;
        auto add = [&] {
            uint32_t to = rows + count++ * kRowSize;
            std::memcpy(&G<uint8_t>(to), &G<uint8_t>(from), kRowSize);
            return to;
        };
        uint32_t shown = add();
        W32(shown, own == kGlock ? kGlockPicture : Shown(R32(shown)));
        if (own == 0) {
            uint32_t name = R32(from + 4), row = add();
            const Pistol& other = name == kP99.name || name == kGoldP99 ? kPpk : kP99;
            W32(row, Shown(other.picture));
            W32(row + 4, other.name);
            W32(row + 8, other.about);
            W32(row + 12, kNever);
        }
        for (uint32_t i = 0; i < kCount; i++) {
            if (kWeapons[i].after != own || !Here(kWeapons[i])) continue;
            uint32_t row = add();
            if (kWeapons[i].picture) W32(row, kFirstPicture + i);
            W32(row + 4, kFirstText + i * 2);
            W32(row + 8, kFirstText + i * 2 + 1);
            W32(row + 12, kNever);
        }
    }
    return {rows, count};
}

// The codename page's list (0x17CEC8, its handler 0x8C7F0): picture, name, description, value, shown, 0. The Dossier
// goes in after Secret Unlocks; the game's own mission select opens it with Y only.
constexpr uint32_t kCodenameRows = 0x17CEC8;
constexpr uint32_t kCodenameCount = 7;
constexpr uint32_t kDossierRow = 1;
constexpr uint32_t kBriefcase = 0x0300019B;    // the dossier's own picture, its Records row's
constexpr uint32_t kDossierValue = 7;          // what 0x759D0 looks for: none of the game's rows has it
constexpr uint32_t kDossierName = 0x1000990;  // past the weapons' texts; then its description
constexpr uint32_t kDossierPage = 0x4000002B;

bool g_shift = false;  // the game's handler of that list runs, past our row

uint32_t CodenameRows() {
    static const uint32_t rows = mem::AllocSystem((kCodenameCount + 1) * kRowSize);
    for (uint32_t own = 0; own < kCodenameCount; own++) {  // the game changes the last row's name as it likes
        uint32_t to = rows + (own < kDossierRow ? own : own + 1) * kRowSize;
        std::memcpy(&G<uint8_t>(to), &G<uint8_t>(kCodenameRows + own * kRowSize), kRowSize);
    }
    uint32_t row = rows + kDossierRow * kRowSize;
    std::memcpy(&G<uint8_t>(row), &G<uint8_t>(kCodenameRows + kRowSize), kRowSize);
    W32(row, kBriefcase);
    W32(row + 4, kDossierName);
    W32(row + 8, kDossierName + 1);
    W32(row + 12, kDossierValue);
    return rows;
}

}  // namespace

void game::ShiftCodenameRow(uint32_t widget, uint32_t message, uint32_t& row) {
    constexpr uint32_t kGetRow = 0x40;
    if (g_shift && widget && message == kGetRow && row > kDossierRow) row--;
}

// the list as 0x759D0 puts it on a row, cdecl (list, rows, count, value): see pc_maps.cpp's hook
bool game::CodenameListPlace(X86Context& ctx) {
    if (R32(ctx.esp + 8) != kCodenameRows || R32(ctx.esp + 12) != kCodenameCount) return false;
    W32(ctx.esp + 8, CodenameRows());
    W32(ctx.esp + 12, kCodenameCount + 1);
    return true;
}

uint32_t game::DossierText(uint32_t id) {
    if (id == kDossierName || id == kDossierName + 1) {
        static uint32_t texts[2] = {};
        uint32_t& text = texts[id - kDossierName];
        if (!text) {
            std::string words = GameText(id == kDossierName ? "Dossier" : "Records, rewards, gadgets and weapons of every mission.");
            text = mem::AllocSystem(uint32_t(words.size()) + 1);
            std::memcpy(&G<char>(text), words.c_str(), words.size() + 1);
        }
        return text;
    }
    if (id < kFirstText || id >= kFirstText + kCount * 2) return 0;
    const Weapon& weapon = kWeapons[(id - kFirstText) / 2];
    bool about = (id - kFirstText) % 2;
    if (!about && weapon.gun >= 0) return PcGunName(size_t(weapon.gun));
    static uint32_t texts[kCount * 2] = {};
    uint32_t& text = texts[id - kFirstText];
    if (!text) {
        std::string words = about ? GameText(weapon.about) : weapon.name;
        text = mem::AllocSystem(uint32_t(words.size()) + 1);
        std::memcpy(&G<char>(text), words.c_str(), words.size() + 1);
    }
    return text;
}

const char* game::DossierPicture(uint32_t id) {
    if (id == kGlockPicture) return "dossier_glock";
    if (id >= kFirstRedrawn && id < kFirstRedrawn + std::size(kRedrawn)) return kRedrawn[id - kFirstRedrawn].file;
    return id >= kFirstPicture && id < kFirstPicture + kCount ? kWeapons[id - kFirstPicture].picture : nullptr;
}

uint32_t game::DossierHostPicture(uint32_t id) {
    if (id >= kFirstRedrawn && id < kFirstRedrawn + std::size(kRedrawn)) return kRedrawn[id - kFirstRedrawn].picture;
    uint32_t row = id == kGlockPicture ? kGlock : kWeapons[id - kFirstPicture].after;
    return R32(kRows + row * kRowSize);
}

// what happens to the list of weapons, cdecl (page, list, ?, event): the game's own, over our rows
X86_EXTERN_FUNC(__imp__sub_00086AD0);
X86_FUNC(sub_00086AD0) {
    constexpr uint32_t kOpened = 0x49, kAsked = 0x51, kMoved = 0x54;
    constexpr uint32_t kShowRows = 0x7F680, kTellWidget = 0x72630, kTellPage = 0x72820, kImprovement = 0x7CED0, kText = 0x6D460;
    constexpr uint32_t kSetLast = 0x27, kRefresh = 0x2E, kGetRow = 0x40, kSetText = 0x18;  // told to a widget
    constexpr uint32_t kDial = 0x10000171, kPicture = 0x10000170, kAbout = 0x10000172, kRing = 0x1000016E;
    constexpr uint32_t kSniper = 9, kImprovedTexts = 0x3B1;  // the two of it, after its description
    uint32_t page = R32(ctx.esp + 4), list = R32(ctx.esp + 8), event = R32(ctx.esp + 16);
    if (event != kOpened && event != kAsked && event != kMoved) {
        __imp__sub_00086AD0(ctx, base);
        return;
    }
    const X86Context before = ctx;
    Rows rows = Ready();
    if (event == kAsked) {
        kernel::CallGuest(ctx, kTellWidget, {list, kSetLast, 0, rows.count - 1});
        kernel::CallGuest(ctx, kTellWidget, {list, kRefresh, 0, 0});
    } else {
        kernel::CallGuest(ctx, kShowRows, {page, list, rows.at, kDial, kPicture, kAbout, kRing, event == kOpened});
        uint32_t row = rows.at + kernel::CallGuest(ctx, kTellWidget, {list, kGetRow, 0, 0}) * kRowSize;
        uint32_t improves = R32(row + 12), improved = kernel::CallGuest(ctx, kImprovement, {improves, 0});
        std::string about = &G<char>(kernel::CallGuest(ctx, kText, {R32(row + 8), 0}));
        if (improves == kSniper && (improved == 1 || improved == 2))
            about += std::string("\n") + &G<char>(kernel::CallGuest(ctx, kText, {kImprovedTexts + improved - 1, 0}));
        constexpr uint32_t kMost = 0x200;
        static const uint32_t shown = mem::AllocSystem(kMost);
        strncpy_s(&G<char>(shown), kMost, about.c_str(), _TRUNCATE);
        kernel::CallGuest(ctx, kTellPage, {page, kAbout, kSetText, shown, 0});
    }
    ctx = before;
    kernel::Return(ctx, 1, 0);
}

// what happens to the codename page's list, cdecl (player, list, ?, event): the game's own, over our rows. The Dossier
// opens as Secret Unlocks opens the keypad; the rows after it go to the game's handler one less.
X86_EXTERN_FUNC(__imp__sub_0008C7F0);
X86_FUNC(sub_0008C7F0) {
    constexpr uint32_t kOpened = 0x49, kPressed = 0x4B, kAsked = 0x51, kMoved = 0x54;
    constexpr uint32_t kShowRows = 0x7F680, kTellWidget = 0x72630, kRecordMessage = 0x92C40;
    constexpr uint32_t kSetLast = 0x27, kGetRow = 0x40, kShowPage = 0x44;
    constexpr uint32_t kDial = 0x100000FF, kPicture = 0x100001A5, kAbout = 0x100001EC, kRing = 0x10000109;
    constexpr uint32_t kRecords = 0x25F1D0, kRecordSize = 0x1D8;
    uint32_t player = R32(ctx.esp + 4), list = R32(ctx.esp + 8), event = R32(ctx.esp + 16);
    const X86Context before = ctx;
    if (event == kOpened || event == kMoved) {
        kernel::CallGuest(ctx, kShowRows, {player, list, CodenameRows(), kDial, kPicture, kAbout, kRing, event == kOpened});
    } else if (event == kAsked) {
        kernel::CallGuest(ctx, kTellWidget, {list, kSetLast, 0, kCodenameCount});
    } else if (event == kPressed && kernel::CallGuest(ctx, kTellWidget, {list, kGetRow, 0, 0}) == kDossierRow) {
        kernel::CallGuest(ctx, kRecordMessage, {kRecords + (player & 0xFF) * kRecordSize, kShowPage, kDossierPage, 0});
    } else {
        ctx = before;
        g_shift = event == kPressed;
        __imp__sub_0008C7F0(ctx, base);
        g_shift = false;
        return;
    }
    ctx = before;
    kernel::Return(ctx, 1, 0);
}

// The dossier's Records and Rewards pages, over the game's own: its mission row with the arrows stays, the rest of the
// page is hidden and ours is laid over it. Records has the mission's scores and medal, the bests this fork keeps of its
// runs (common/achievements.cpp) and its achievements; Rewards has the mission's reward card, which tilts toward the mouse
// with a foil shine, and its three other rewards in round frames.
namespace {
namespace pages {

using namespace game::widgets;

constexpr uint32_t kRecordsPage = 0x4000003A, kRewardsPage = 0x4000003B;
constexpr uint32_t kRecordsMission = 0x10000174, kRewardsMission = 0x1000017A;  // the row of missions
constexpr uint32_t kOurId = 0x10000A41;
constexpr uint32_t kId = 0x18, kRect = 0x70;
constexpr uint32_t kPageWidgets = 0x94, kPageLink = 0xA0;
constexpr uint32_t kMissionLevel = 0x35;  // a widget message: the mission row's mission, by its first level
constexpr int kMostWidgets = 256;
// the game's
constexpr uint32_t kMissionRecord = 0xB1200;  // (level): +0x30 the high score, +0x18 its Bond Moves' (+0 of, +8 found)
constexpr uint32_t kMedals = 0x7F500;         // (level): bytes, bronze +4, silver +0x10, gold +0x1C, platinum +0x28
constexpr uint32_t kMedalAt[] = {0x04, 0x10, 0x1C, 0x28};
constexpr uint32_t kUpgrade = 0xB1740, kUpgrades = 0x25D6E8;  // (upgrades, level, which 1..4, 0, out): out 4 when had
constexpr uint32_t kTextOf = 0x6D460;                         // (id, 0)
constexpr uint32_t kMedalNames[] = {0x309, 0x308, 0x307, 0x306};  // BRONZE MEDAL .. PLATINUM MEDAL
// the rewards, a row a mission: its first level, then by medal their texts and pictures; bronze's is the reward card
constexpr uint32_t kRewards = 0x17F478, kRewardsSize = 0x40, kRewardTexts = 0x1C, kRewardPictures = 0x30;
constexpr uint32_t kMissionCount = 12;

// colours as the menus take them, 0x7F full: the mockup's
constexpr uint32_t kOrange = 0x744D1EFF, kBright = 0x7F796EFF, kDimText = 0x453D34FF, kLockedText = 0x5A3A26FF;
constexpr uint32_t kLabel = 0x746E62FF, kSmallText = 0x5C4D3CFF;
// the menus' fonts (0xFF then which, from 0x17BD90): 2 is their smallest, the rows' and the legend's; the small parts of
// the mockup are in it too, their colour dim
constexpr char kBigFont[] = "\xFF\x02", kSmallFont[] = "\xFF\x02", kSmallCentred[] = "\xFF\x02\xFE\x03";
// and the mockup's smaller texts are that font drawn smaller (SetTextScale): its headings, the small parts after values
constexpr float kHeadingSize = 0.78f, kSmallSize = 0.72f, kCountSize = 0.87f;

// Records, page units, as the mockup has them
constexpr int kLeftBox = 68, kRightBox = 320, kBoxTop = 159, kLeftWide = 243, kRightWide = 253, kBoxTall = 197;
constexpr int kRowTop = kBoxTop + 30, kRowStep = 27, kLineAt = 51, kTextTall = 17, kInset = 12;
constexpr int kGoalsTop = 362, kGoalsWide = 505, kGoalsTall = 54, kGoal = 32, kGoalStep = 42, kGoalsX = kLeftBox + 138;
// Rewards
constexpr int kRewardsTop = 124, kRewardsTall = 284;
constexpr int kCardX = 84, kCardY = 141, kCardW = 170, kCardH = 250;
constexpr int kOtherX = 272, kOtherTop = 136, kOtherStep = 90, kOtherPicture = 60, kOtherMedal = 24, kOtherText = 344;

constexpr int kMissionRows = 5, kBestRows = 6, kGoals = 6, kOthers = 3;
constexpr uint32_t kMaxText = 96;
constexpr int kSlots = 64;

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

std::string GuestText(uint32_t at) {
    std::string text;
    for (uint32_t i = 0; at && i < 200 && G<char>(at + i); i++) text += G<char>(at + i);
    return text;
}

std::string TextOf(X86Context& ctx, uint32_t id) { return GuestText(kernel::CallGuest(ctx, kTextOf, {id, 0})); }

void MoveTo(uint32_t widget, int x, int y, int w = -1) {
    if (!widget) return;
    G<int16_t>(widget + kRect) = int16_t(x);
    G<int16_t>(widget + kRect + 2) = int16_t(y);
    if (w >= 0) G<int16_t>(widget + kRect + 4) = int16_t(w);
}

uint32_t FirstWidget(uint32_t page) {
    uint32_t w = R32(page + kPageWidgets);
    return w ? w - R32(page + kPageLink) * 4 : 0;
}

uint32_t WidgetOf(uint32_t page, uint32_t id) {
    int n = 0;
    for (uint32_t w = FirstWidget(page); w && n < kMostWidgets; w = R32(w), n++)
        if (R32(w + kId) == id) return w;
    return 0;
}

// --- pictures drawn here, in the look of the page's boxes and of a collector's card

using Pixels = std::vector<std::array<float, 4>>;  // premultiplied, rows of `side`

struct Paint {
    int side;
    Pixels px;
    explicit Paint(int s) : side(s), px(size_t(s) * size_t(s), {0, 0, 0, 0}) {}
    void Over(int x, int y, float r, float g, float b, float a) {
        if (x < 0 || y < 0 || x >= side || y >= side || a <= 0) return;
        auto& p = px[size_t(y) * size_t(side) + size_t(x)];
        a = std::min(a, 1.0f);
        p = {r * a + p[0] * (1 - a), g * a + p[1] * (1 - a), b * a + p[2] * (1 - a), a + p[3] * (1 - a)};
    }
    std::vector<uint32_t> Bgra() const {
        std::vector<uint32_t> out(px.size());
        for (size_t i = 0; i < px.size(); i++) {
            float a = px[i][3];
            auto c = [&](int k) { return uint32_t(std::clamp(a > 0 ? px[i][k] / a : 0.0f, 0.0f, 1.0f) * 255 + 0.5f); };
            out[i] = uint32_t(std::clamp(a, 0.0f, 1.0f) * 255 + 0.5f) << 24 | c(0) << 16 | c(1) << 8 | c(2);
        }
        return out;
    }
};

// how far inside a box with round corners a point is, negative within; texels
float Inside(float x, float y, float x0, float y0, float x1, float y1, float r) {
    float cx = std::clamp(x, x0 + r, x1 - r), cy = std::clamp(y, y0 + r, y1 - r);
    float dx = x - cx, dy = y - cy;
    if (x >= x0 + r && x <= x1 - r) return std::max(y0 - y, y - y1);
    if (y >= y0 + r && y <= y1 - r) return std::max(x0 - x, x - x1);
    return std::sqrt(dx * dx + dy * dy) - r;
}

float Cover(float distance) { return std::clamp(0.5f - distance, 0.0f, 1.0f); }  // a pixel's share inside

game::KeyPicture Upload(const Paint& p) { return game::MakePicture(p.side, p.side, p.Bgra()); }

// a box as the mockup draws them: dark and nearly opaque, shading down, a thin brown rim lit along its top, lines across
// it under the rows at `lines` (units from its top). Four texels a unit where that fits a texture, sharp on a big screen.
struct Shade {
    float top[3], bottom[3], alpha;
};
constexpr Shade kBoxShade = {{0x2C, 0x14, 0x0B}, {0x1A, 0x0A, 0x05}, 0.99f};
constexpr Shade kWideShade = {{0x24, 0x10, 0x0A}, {0x14, 0x07, 0x04}, 0.98f};

const game::KeyPicture* BoxPicture(int w, int h, const std::vector<int>& lines, const Shade& shade = kBoxShade) {
    static std::map<std::string, game::KeyPicture> made;
    std::string key = std::to_string(w) + "x" + std::to_string(h) + (&shade == &kBoxShade ? "" : "w");
    for (int l : lines) key += "," + std::to_string(l);
    if (auto it = made.find(key); it != made.end()) return &it->second;
    constexpr int kTexels = 4, kMost = 1024;
    int tw = std::min(int(std::bit_ceil(uint32_t(w * kTexels))), kMost), th = std::min(int(std::bit_ceil(uint32_t(h * kTexels))), kMost);
    float sx = float(tw) / float(w), sy = float(th) / float(h);  // drawn over the whole texture, shown at w x h
    std::vector<uint32_t> bgra(size_t(tw) * size_t(th));
    for (int y = 0; y < th; y++) {
        for (int x = 0; x < tw; x++) {
            float ux = (x + 0.5f) / sx, uy = (y + 0.5f) / sy;  // units
            float d = Inside(ux, uy, 0, 0, float(w), float(h), 2);
            float in = Cover(d * std::min(sx, sy));
            float t = uy / float(h);
            float c[3];
            for (int k = 0; k < 3; k++) c[k] = (shade.top[k] + (shade.bottom[k] - shade.top[k]) * t) / 255;
            auto mix = [&](float r, float g, float b, float a) {
                c[0] += (r - c[0]) * a, c[1] += (g - c[1]) * a, c[2] += (b - c[2]) * a;
            };
            float rim = std::clamp((d + 1.0f) * std::min(sx, sy) + 0.5f, 0.0f, 1.0f);  // the last unit in
            if (uy > 1.0f && uy < 1.6f && d < -1.0f) mix(0x8A / 255.0f, 0x50 / 255.0f, 0x28 / 255.0f, 0.38f);  // lit top
            for (int l : lines)
                if (std::abs(uy - float(l)) < 0.25f + 0.5f / sy && ux > kInset && ux < w - kInset)
                    mix(0x6B / 255.0f, 0x3A / 255.0f, 0x1C / 255.0f, 0.5f);
            mix(0x5C / 255.0f, 0x30 / 255.0f, 0x18 / 255.0f, rim);
            float alpha = in * shade.alpha;
            auto ch = [](float v) { return uint32_t(std::clamp(v, 0.0f, 1.0f) * 255 + 0.5f); };
            bgra[size_t(y) * size_t(tw) + size_t(x)] = ch(alpha) << 24 | ch(c[0]) << 16 | ch(c[1]) << 8 | ch(c[2]);
        }
    }
    return &made.emplace(key, game::MakePicture(tw, th, std::move(bgra))).first->second;
}

// the mission row's bar as the mockup draws it, in place of the game's: shading down, a brown rim lit along its top, its
// top right corner rounded wide. Four texels a unit.
const game::KeyPicture* BarPicture(int w, int h) {
    static std::map<std::pair<int, int>, game::KeyPicture> made;
    if (auto it = made.find({w, h}); it != made.end()) return &it->second;
    constexpr int kTexels = 4, kMost = 2048;
    int tw = std::min(int(std::bit_ceil(uint32_t(w * kTexels))), kMost), th = std::min(int(std::bit_ceil(uint32_t(h * kTexels))), kMost);
    float sx = float(tw) / float(w), sy = float(th) / float(h);
    std::vector<uint32_t> bgra(size_t(tw) * size_t(th));
    for (int y = 0; y < th; y++) {
        for (int x = 0; x < tw; x++) {
            float ux = (x + 0.5f) / sx, uy = (y + 0.5f) / sy;
            float r = ux > w / 2.0f && uy < h / 2.0f ? 15.0f : 3.0f;
            float d = Inside(ux, uy, 0, 0, float(w), float(h), r);
            float in = Cover(d * std::min(sx, sy));
            float t = uy / float(h);
            float c[3] = {(0x3A + (0x1C - 0x3A) * t) / 255, (0x1C + (0x0B - 0x1C) * t) / 255, (0x10 + (0x06 - 0x10) * t) / 255};
            auto mix = [&](float cr, float cg, float cb, float al) {
                c[0] += (cr - c[0]) * al, c[1] += (cg - c[1]) * al, c[2] += (cb - c[2]) * al;
            };
            float rim = std::clamp((d + 1.0f) * std::min(sx, sy) + 0.5f, 0.0f, 1.0f);
            if (uy > 1.0f && uy < 1.5f && d < -1.0f) mix(0xA0 / 255.0f, 0x60 / 255.0f, 0x30 / 255.0f, 0.5f);
            mix(0x6B / 255.0f, 0x3A / 255.0f, 0x1C / 255.0f, rim);
            auto ch = [](float v) { return uint32_t(std::clamp(v, 0.0f, 1.0f) * 255 + 0.5f); };
            bgra[size_t(y) * size_t(tw) + size_t(x)] = ch(in) << 24 | ch(c[0]) << 16 | ch(c[1]) << 8 | ch(c[2]);
        }
    }
    return &made.emplace(std::pair{w, h}, game::MakePicture(tw, th, std::move(bgra))).first->second;
}

// --- the reward card, 170 x 250 units: a gold frame, the card's picture inside it, its name on a plate below

constexpr float kFrame = 4;  // units of gold round the picture
constexpr int kTwice = 4;    // texels a unit of the frame's and the plate's
constexpr int kCardSide = 1024, kArtSide = 256, kMaskSide = 256, kShadowSide = 64;
constexpr int kArtW = 169, kArtH = 252;  // of the picture's 170 x 255 within its 256, as shown
constexpr float kShadowMargin = 18;
constexpr int kBadge = 29;  // the emblem's side, units

struct CardPictures {
    game::KeyPicture frame{}, mask{}, shadow{};
};

const CardPictures& Card() {
    static const CardPictures pictures = [] {
        CardPictures c;
        Paint frame(kCardSide);
        float w = kCardW * kTwice, h = kCardH * kTwice;
        // the gold's light, across at 135 degrees
        constexpr std::array<std::pair<float, std::array<float, 3>>, 5> kGold = {{{0.0f, {0.97f, 0.85f, 0.54f}},
                                                                                {0.3f, {0.60f, 0.42f, 0.13f}},
                                                                                {0.5f, {0.95f, 0.82f, 0.48f}},
                                                                                {0.75f, {0.48f, 0.31f, 0.09f}},
                                                                                {1.0f, {0.91f, 0.75f, 0.44f}}}};
        for (int y = 0; y < kCardSide; y++) {
            for (int x = 0; x < kCardSide; x++) {
                float px = x + 0.5f, py = y + 0.5f;
                float d = Inside(px, py, 0, 0, w, h, 11 * kTwice);
                float in = Cover(d);
                if (!in) continue;
                float t = std::clamp((px / w + py / h) / 2, 0.0f, 1.0f);
                size_t k = 0;
                while (k + 2 < kGold.size() && t > kGold[k + 1].first) k++;
                float f = (t - kGold[k].first) / (kGold[k + 1].first - kGold[k].first);
                std::array<float, 3> g;
                for (int i = 0; i < 3; i++) g[size_t(i)] = kGold[k].second[size_t(i)] * (1 - f) + kGold[k + 1].second[size_t(i)] * f;
                frame.Over(x, y, g[0], g[1], g[2], in);
                if (d > -2) frame.Over(x, y, 0.23f, 0.13f, 0.03f, 0.9f * in);  // its dark edge
                float inner = Inside(px, py, kFrame * kTwice, kFrame * kTwice, w - kFrame * kTwice, h - kFrame * kTwice, 7.5f * kTwice);
                if (inner < 1.5f) frame.Over(x, y, 0.1f, 0.06f, 0.02f, Cover(inner - 1.5f) * 0.8f);  // a groove round the picture
            }
        }
        c.frame = Upload(frame);
        Paint mask(kMaskSide);
        for (int y = 0; y < kMaskSide; y++)
            for (int x = 0; x < kMaskSide; x++) mask.Over(x, y, 1, 1, 1, Cover(Inside(x + 0.5f, y + 0.5f, 0, 0, kCardW, kCardH, 11)));
        c.mask = Upload(mask);
        Paint shadow(kShadowSide);
        float sw = kCardW + 2 * kShadowMargin, sh = kCardH + 2 * kShadowMargin;
        for (int y = 0; y < kShadowSide; y++) {
            for (int x = 0; x < kShadowSide; x++) {
                float ux = (x + 0.5f) * sw / kShadowSide - kShadowMargin, uy = (y + 0.5f) * sh / kShadowSide - kShadowMargin;
                float d = Inside(ux, uy, 0, 0, kCardW, kCardH, 11);
                float a = std::clamp(0.5f - d / (2 * kShadowMargin), 0.0f, 1.0f);
                shadow.Over(x, y, 0, 0, 0, 0.62f * a * a);
            }
        }
        c.shadow = Upload(shadow);
        return c;
    }();
    return pictures;
}

// the card's picture with its corners round, greyed and dark while it is locked
const game::KeyPicture* ArtPicture(uint32_t hash, bool locked) {
    static std::map<uint64_t, game::KeyPicture> made;
    uint64_t key = uint64_t(hash) << 1 | (locked ? 1 : 0);
    if (auto it = made.find(key); it != made.end()) return &it->second;
    auto pixels = game::MenuImagePixels(hash);
    if (!pixels || pixels->width < kArtW + 1 || pixels->height < kArtH + 1) return nullptr;
    std::vector<uint32_t> art(size_t(kArtSide) * kArtSide, 0);
    float r = 7.5f * kArtW / (kCardW - 2 * kFrame);
    for (int y = 0; y < kArtH; y++) {
        for (int x = 0; x < kArtW; x++) {
            uint32_t c = pixels->bgra[size_t(y + 1) * pixels->width + size_t(x + 1)];
            float in = Cover(Inside(x + 0.5f, y + 0.5f, 0, 0, kArtW, kArtH, r));
            if (locked) {
                uint32_t grey = ((c >> 16 & 0xFF) * 77 + (c >> 8 & 0xFF) * 150 + (c & 0xFF) * 29) >> 8;
                grey = grey * 56 / 255;
                c = (c & 0xFF000000) | grey << 16 | grey << 8 | grey;
            }
            // its alpha is a round mask for the game's round use of it, not for the card's oblong: left out, the
            // picture is whole across the card
            art[size_t(y) * kArtSide + size_t(x)] = uint32_t(255 * in + 0.5f) << 24 | (c & 0xFFFFFF);
        }
    }
    return &made.emplace(key, game::MakePicture(kArtSide, kArtSide, std::move(art))).first->second;
}

// over the picture: REWARD CARD along the top, the name on a dark plate at the foot, LOCKED and how to earn it
const game::KeyPicture* PlatePicture(const std::string& name, bool locked, const std::string& earn) {
    static std::map<std::string, game::KeyPicture> made;
    std::string key = name + (locked ? "\1" + earn : "");
    if (auto it = made.find(key); it != made.end()) return &it->second;
    namespace s = gpu::strokes;
    s::Canvas c{1, kCardSide, std::vector<std::array<float, 4>>(size_t(kCardSide) * kCardSide, {0, 0, 0, 0})};
    float w = (kCardW - 2 * kFrame) * kTwice, h = (kCardH - 2 * kFrame) * kTwice;
    float r = 7.5f * kTwice;
    auto over = [&](int x, int y, float cr, float cg, float cb, float a) {
        auto& p = c.px[size_t(y) * kCardSide + size_t(x)];
        p = {cr * a + p[0] * (1 - a), cg * a + p[1] * (1 - a), cb * a + p[2] * (1 - a), a + p[3] * (1 - a)};
    };
    constexpr float kTop = 22 * kTwice, kPlate = 43 * kTwice;
    for (int y = 0; y < int(h); y++) {
        for (int x = 0; x < int(w); x++) {
            float in = Cover(Inside(x + 0.5f, y + 0.5f, 0, 0, w, h, r));
            float a = 0;
            if (y < kTop) a = 0.87f * (1 - y / kTop);
            float foot = (y - (h - kPlate)) / kPlate;  // 0 to 1 down the plate
            if (foot > 0) a = std::max(a, 0.93f * std::min(foot / 0.4f, 1.0f));
            if (locked) a = std::max(a, 0.35f);
            if (a > 0 && in > 0) over(x, y, 0, 0, 0, a * in);
        }
    }
    auto text = [&](const std::string& t, float cx, float cy, float tall, float most_wide, s::Colour colour) {
        float wide = s::TextWidth(t.c_str(), tall);
        if (wide > most_wide) tall *= most_wide / wide;
        s::Text(c, t.c_str(), cx, cy, tall, std::max(0.8f * kTwice, tall * 0.16f), colour);
    };
    std::string upper = name;
    for (char& ch : upper) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    constexpr float k = kTwice / 2.0f;  // the sizes were set at two texels a unit
    text("REWARD CARD", 8 * kTwice + s::TextWidth("REWARD CARD", 11 * k) / 2, 22 * k, 11 * k, w / 2, {243, 211, 138, 255});
    text(upper, w / 2, h - 30 * k, 22 * k, w - 36 * k, {255, 255, 255, 255});
    if (locked) {
        text("LOCKED", w / 2, h * 0.42f, 20 * k, w - 40 * k, {216, 176, 128, 255});
        text(earn, w / 2, h * 0.42f + 34 * k, 10 * k, w - 30 * k, {200, 160, 110, 255});
    }
    // the bronze medal's badge at the top right, as the card's emblem
    if (auto badge = game::MedalBadgePixels(0, kBadge * kTwice, locked)) {
        int side = kBadge * kTwice, left = int(w) - side - 5 * kTwice, top = 4 * kTwice;
        for (int y = 0; y < side; y++)
            for (int x = 0; x < side; x++) {
                uint32_t b = (*badge)[size_t(y) * size_t(side) + size_t(x)];
                float ba = float(b >> 24) / 255;
                if (ba > 0) over(left + x, top + y, float(b >> 16 & 0xFF) / 255, float(b >> 8 & 0xFF) / 255, float(b & 0xFF) / 255, ba);
            }
    }
    std::vector<uint32_t> bgra(c.px.size());
    for (size_t i = 0; i < c.px.size(); i++) {
        float a = c.px[i][3];
        auto ch = [&](int k) { return uint32_t(std::clamp(a > 0 ? c.px[i][size_t(k)] / a : 0.0f, 0.0f, 1.0f) * 255 + 0.5f); };
        bgra[i] = uint32_t(std::clamp(a, 0.0f, 1.0f) * 255 + 0.5f) << 24 | ch(0) << 16 | ch(1) << 8 | ch(2);
    }
    return &made.emplace(key, game::MakePicture(kCardSide, kCardSide, std::move(bgra))).first->second;
}

// --- the card drawn in perspective: its pieces queued as the game's sprites, flat, and their corners moved where the
// tilted card has them as the game hands them to DrawVerticesUP

constexpr uint32_t kSprite = 0xE6790;  // cdecl (x, y, w, h, u, v, uw, vh, colour)
constexpr uint32_t kFlush = 0xE6030;
constexpr uint32_t kSetTexture = 0x103EB0;  // D3DDevice_SetTexture (stage, texture)
constexpr uint32_t kBlend = 0xE5060, kBlendNow = 0x2C6F90, kAdd = 1;
constexpr uint32_t kTextureSet = 0x2C6F84, kNone = 0xFFFFFFFF;
constexpr uint32_t kTextures = 0x2CC400, kTextureSize = 0x24, kMostTextures = 0x800;
constexpr uint32_t kQuads = 8, kVertexSize = 0x18;  // x, y, colour, u, v as 0xE6030 writes them

struct Quad {
    float fx, fy, fw, fh;  // as queued
    std::array<float, 4> x, y, u, v;  // its corners: top left, top right, bottom right, bottom left
    std::array<uint32_t, 4> colour;
};
std::vector<Quad> g_quads;
size_t g_next = 0;

void EditVertices(uint32_t prim, uint32_t count, uint32_t vertices, uint32_t stride) {
    if (prim != kQuads || stride != kVertexSize) return;
    for (uint32_t q = 0; q + 4 <= count && g_next < g_quads.size(); q += 4, g_next++) {
        const Quad& d = g_quads[g_next];
        uint32_t v0 = vertices + q * stride;
        // where the flat rect went: the menus' placement, moved and scaled
        float x0 = G<float>(v0), x1 = G<float>(v0 + stride), y0 = G<float>(v0 + 4), y3 = G<float>(v0 + 3 * stride + 4);
        float ax = (x1 - x0) / d.fw, bx = x0 - ax * d.fx, ay = (y3 - y0) / d.fh, by = y0 - ay * d.fy;
        for (uint32_t j = 0; j < 4; j++) {
            uint32_t at = v0 + j * stride;
            G<float>(at) = ax * d.x[j] + bx;
            G<float>(at + 4) = ay * d.y[j] + by;
            W32(at + 8, d.colour[j]);
            G<float>(at + 12) = d.u[j];
            G<float>(at + 16) = d.v[j];
        }
    }
}

struct Tilt {
    float x = 0.5f, y = 0.5f;  // the card's lean toward, shares of it
    bool pointed = false;      // the mouse over it
    float px = 0.5f, py = 0.5f;
    std::chrono::steady_clock::time_point last{};
    float time = 0;
};
Tilt g_tilt;

struct CardShown {
    uint32_t page = 0;
    const game::KeyPicture* art = nullptr;
    const game::KeyPicture* plate = nullptr;
    bool locked = true;
};
CardShown g_card;

uint32_t Argb(float r, float g, float b, float a) {
    auto c = [](float v) { return uint32_t(std::clamp(v, 0.0f, 1.0f) * 255 + 0.5f); };
    return c(a) << 24 | c(r) << 16 | c(g) << 8 | c(b);
}

void Rainbow(float hue, float& r, float& g, float& b) {
    hue = (hue - std::floor(hue)) * 6;
    auto ch = [&](float k) {
        float v = std::fmod(k + hue, 6.0f);
        return 1 - 0.6f * std::clamp(std::min(v, 4 - v), 0.0f, 1.0f);
    };
    r = ch(5), g = ch(3), b = ch(1);
}

void Queue(X86Context& ctx, float X, float Y, float W, float H, float ry, float rx, float s0, float t0, float s1, float t1,
           float u0, float v0, float u1, float v1, int cols, int rows, const std::function<uint32_t(float, float)>& colour,
           bool flat = false) {
    float depth = W * 900.0f / 340.0f;  // the mockup's perspective
    auto project = [&](float s, float t, float& sx, float& sy) {
        float x = (s - 0.5f) * W, y = (t - 0.5f) * H;
        if (flat) {
            sx = X + W / 2 + x, sy = Y + H / 2 + y;
            return;
        }
        float y1 = y * std::cos(rx), z1 = y * std::sin(rx);
        float x2 = x * std::cos(ry) + z1 * std::sin(ry), z2 = -x * std::sin(ry) + z1 * std::cos(ry);
        float k = depth / (depth - z2);
        sx = X + W / 2 + x2 * k, sy = Y + H / 2 + y1 * k;
    };
    for (int j = 0; j < rows; j++) {
        for (int i = 0; i < cols; i++) {
            float sa = s0 + (s1 - s0) * i / cols, sb = s0 + (s1 - s0) * (i + 1) / cols;
            float ta = t0 + (t1 - t0) * j / rows, tb = t0 + (t1 - t0) * (j + 1) / rows;
            float ua = u0 + (u1 - u0) * i / cols, ub = u0 + (u1 - u0) * (i + 1) / cols;
            float va = v0 + (v1 - v0) * j / rows, vb = v0 + (v1 - v0) * (j + 1) / rows;
            Quad q{X + sa * W, Y + ta * H, (sb - sa) * W, (tb - ta) * H, {}, {}, {ua, ub, ub, ua}, {va, va, vb, vb}, {}};
            const float ss[4] = {sa, sb, sb, sa}, tt[4] = {ta, ta, tb, tb};
            for (size_t k = 0; k < 4; k++) {
                project(ss[k], tt[k], q.x[k], q.y[k]);
                q.colour[k] = colour(ss[k], tt[k]);
            }
            g_quads.push_back(q);
            kernel::CallGuest(ctx, kSprite, {game::Bits(q.fx), game::Bits(q.fy), game::Bits(q.fw), game::Bits(q.fh), 0, 0,
                                             game::Bits(1), game::Bits(1), q.colour[0]});
        }
    }
}

void UpdateTilt() {
    auto now = std::chrono::steady_clock::now();
    float dt = g_tilt.last == std::chrono::steady_clock::time_point{} ? 0 : std::chrono::duration<float>(now - g_tilt.last).count();
    g_tilt.last = now;
    dt = std::min(dt, 0.1f);
    g_tilt.time += dt;
    float gx = g_tilt.px, gy = g_tilt.py;
    if (!g_tilt.pointed) {  // a slow sway while the mouse is away
        gx = 0.5f + 0.18f * std::sin(g_tilt.time * 0.7f);
        gy = 0.5f + 0.12f * std::sin(g_tilt.time * 0.53f + 1);
    }
    float k = 1 - std::exp(-dt * 9);
    g_tilt.x += (gx - g_tilt.x) * k;
    g_tilt.y += (gy - g_tilt.y) * k;
}

}  // namespace pages
}  // namespace

bool game::DrawRewardCard(X86Context& ctx) {
    using namespace pages;
    static bool drawing = false;
    if (drawing || !g_card.art || !g_card.plate) return false;
    uint32_t number = R32(kTextureSet);
    if (number >= kMostTextures) return false;
    const CardPictures& card = Card();
    if (!card.frame.texture || R32(kTextures + number * kTextureSize) != card.frame.texture) return false;
    float X = G<float>(ctx.esp + 4), Y = G<float>(ctx.esp + 8), W = G<float>(ctx.esp + 12), H = G<float>(ctx.esp + 16);
    // the menus' colours are half of full, their pictures shown twice as bright
    uint32_t tint = R32(ctx.esp + 36), alpha = tint >> 24;
    if (W <= 0 || H <= 0) return false;
    UpdateTilt();
    float ry = (g_tilt.x - 0.5f) * 36 * std::numbers::pi_v<float> / 180;
    float rx = -(g_tilt.y - 0.5f) * 30 * std::numbers::pi_v<float> / 180;
    float fade = float(alpha) / 255;
    X86Context before = ctx;
    drawing = true;
    kernel::CallGuest(ctx, kFlush, {});
    g_quads.clear();
    g_next = 0;
    d3d::EditUpVertices(EditVertices);
    auto plain = [&](float, float) { return tint; };
    auto layer = [&](const game::KeyPicture& p) {
        kernel::CallGuest(ctx, kSetTexture, {0, p.texture});
    };
    // its shadow, flat on the page under it
    float m = kShadowMargin * W / kCardW;
    layer(card.shadow);
    Queue(ctx, X - m, Y - m + 12 * H / kCardH, W + 2 * m, H + 2 * m, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 1, plain, true);
    kernel::CallGuest(ctx, kFlush, {});
    float fs = kFrame / kCardW, ft = kFrame / kCardH;
    layer(card.frame);
    Queue(ctx, X, Y, W, H, ry, rx, 0, 0, 1, 1, 0, 0, float(kCardW * kTwice) / kCardSide, float(kCardH * kTwice) / kCardSide, 8, 12, plain);
    kernel::CallGuest(ctx, kFlush, {});
    layer(*g_card.art);
    Queue(ctx, X, Y, W, H, ry, rx, fs, ft, 1 - fs, 1 - ft, 0, 0, float(kArtW) / kArtSide, float(kArtH) / kArtSide, 8, 12, plain);
    kernel::CallGuest(ctx, kFlush, {});
    layer(*g_card.plate);
    Queue(ctx, X, Y, W, H, ry, rx, fs, ft, 1 - fs, 1 - ft, 0, 0, (kCardW - 2 * kFrame) * kTwice / kCardSide,
          (kCardH - 2 * kFrame) * kTwice / kCardSide, 8, 12, plain);
    kernel::CallGuest(ctx, kFlush, {});
    if (!g_card.locked) {
        // the foil: a light rainbow that shifts as the card leans, a glare where the mouse is and a sheen across
        float tx = g_tilt.x, ty = g_tilt.y;
        float strength = 0.05f + 0.22f * std::hypot(tx - 0.5f, ty - 0.5f);
        auto foil = [&](float s, float t) {
            float r, g, b;
            Rainbow(0.9f * s + 0.6f * t + 1.5f * tx + 1.0f * ty, r, g, b);
            float glare = std::max(0.0f, 1 - std::hypot(s - tx, t - ty) / 0.6f);
            glare = 0.26f * glare * glare;
            float band = std::abs(0.8f * s + 0.6f * t - (0.7f + (tx - 0.5f) * 0.8f + (ty - 0.5f) * 0.4f));
            float sheen = 0.09f * std::max(0.0f, 1 - band / 0.12f);
            float white = glare + sheen;
            float half = 0.5f * fade;
            return Argb((r * strength + white) * half, (g * strength + white) * half, (b * strength + white) * half, 1);
        };
        uint32_t blend = R32(kBlendNow);
        kernel::CallGuest(ctx, kBlend, {kAdd});
        layer(card.mask);
        Queue(ctx, X, Y, W, H, ry, rx, 0, 0, 1, 1, 0, 0, float(kCardW) / kMaskSide, float(kCardH) / kMaskSide, 12, 18, foil);
        kernel::CallGuest(ctx, kFlush, {});
        kernel::CallGuest(ctx, kBlend, {blend});
    }
    d3d::EditUpVertices(nullptr);
    kernel::W32(kTextureSet, kNone);
    drawing = false;
    ctx = before;
    kernel::Return(ctx, ctx.eax, 0);
    return true;
}

namespace {
namespace pages {

struct Row {
    uint32_t label = 0, value = 0, more = 0;  // more: a small dim part after the value, "of 7"
    int label_slot = 0, value_slot = 0, more_slot = 0;
    int right = 0, y = 0;
};

struct Records {
    uint32_t page = 0, mission = 0, level = ~0u;
    Row rows[kMissionRows + kBestRows];
    uint32_t medal = 0;  // the best medal's 007, before its name
    uint32_t goals[kGoals] = {}, goals_text = 0;
};

struct Rewards {
    uint32_t page = 0, mission = 0, level = ~0u;
    uint32_t card = 0;
    uint32_t pictures[kOthers] = {}, medals[kOthers] = {}, titles[kOthers] = {}, kinds[kOthers] = {}, states[kOthers] = {};
};

Records g_records;
Rewards g_rewards;

// the slots of the texts: Records' rows' labels 0.., values 11.., small parts 22..; its achievements' text, its titles;
// Rewards' from 40
constexpr int kGoalsSlot = 33, kTitleSlots = 34, kRewardSlots = 40;

// the menus' styles, in guest memory
uint32_t Style(const char* style) {
    static const uint32_t at = [] {
        uint32_t memory = mem::AllocSystem(16);
        std::memcpy(kernel::HostPtr(memory), kBigFont, sizeof kBigFont);
        std::memcpy(kernel::HostPtr(memory + 4), kSmallFont, sizeof kSmallFont);
        std::memcpy(kernel::HostPtr(memory + 8), kSmallCentred, sizeof kSmallCentred);
        return memory;
    }();
    return at + (style == kBigFont ? 0 : style == kSmallFont ? 4 : 8);
}

float Measure(X86Context& ctx, uint32_t text, bool small) {
    constexpr uint32_t kMeasureText = 0x6A5D0;  // (text, style, size out, scale or 0 for 1, characters or -1)
    static const uint32_t size = mem::AllocSystem(8);
    G<float>(size) = 0;
    kernel::CallGuest(ctx, kMeasureText, {text, Style(small ? kSmallFont : kBigFont), size, 0, 0xFFFFFFFF});
    return G<float>(size);
}

void SetText(X86Context& ctx, uint32_t widget, int slot, const std::string& text, uint32_t colour) {
    if (!widget) return;
    Post(ctx, widget, kSetLabel, PutText(slot, text.empty() ? " " : text));
    Colour(ctx, widget, colour);
}

// a value at the right of its row, and after it a small part in the small font
void SetValue(X86Context& ctx, const Row& r, const std::string& text, uint32_t colour, const std::string& more = {}) {
    SetText(ctx, r.more, r.more_slot, more.empty() ? " " : more, kSmallText);
    // laid out at the font's size, so its widget is that wide, then drawn smaller from its left
    float more_full = more.empty() ? 0 : Measure(ctx, Slot(r.more_slot), true);
    int more_wide = int(more_full * kSmallSize + 0.5f);
    MoveTo(r.more, r.right - more_wide, r.y, int(more_full + 0.5f) + 2);
    SetText(ctx, r.value, r.value_slot, text, colour);
    int wide = int(Measure(ctx, Slot(r.value_slot), false) + 0.5f);
    int end = r.right - (more_wide ? more_wide + 4 : 0);
    MoveTo(r.value, end - wide, r.y, wide + 2);
}

uint32_t Text(X86Context& ctx, uint32_t record, int slot, int x, int y, int w, const std::string& text, uint32_t colour,
              const char* font = kSmallFont) {
    uint32_t widget = MakeText(ctx, record, kOurId, {x, y, w, kTextTall, 24}, PutText(slot, text), false);
    Post(ctx, widget, kSetStyle, Style(font));
    Colour(ctx, widget, colour);
    return widget;
}

uint32_t Image(X86Context& ctx, uint32_t record, int x, int y, int w, int h, const game::KeyPicture* picture, int z = 25) {
    return MakeImage(ctx, record, kOurId, {x, y, w, h, z}, picture);
}

// the game's own below the mission row, out of sight
// the game's bar under the mission row (a wide picture above `below`): ours in its place, the game's out of sight
void ReplaceBar(X86Context& ctx, uint32_t record, uint32_t page, int below) {
    int n = 0;
    for (uint32_t w = FirstWidget(page); w && n < kMostWidgets; w = R32(w), n++) {
        if (R32(w + kId) == kOurId) continue;
        int x = G<int16_t>(w + kRect), y = G<int16_t>(w + kRect + 2), wide = G<int16_t>(w + kRect + 4), tall = G<int16_t>(w + kRect + 6);
        if (y < 60 || y >= below || wide < 400 || tall < 24 || tall > 48) continue;
        G<int16_t>(w + kRect) = int16_t(-4000);
        Image(ctx, record, x, y, wide, tall, BarPicture(wide, tall), 30);
        return;
    }
}

void HideTheGames(uint32_t page, uint32_t keep, int from, int to) {
    int n = 0;
    for (uint32_t w = FirstWidget(page); w && n < kMostWidgets; w = R32(w), n++) {
        uint32_t id = R32(w + kId);
        if (id == kOurId || id == keep) continue;
        int y = G<int16_t>(w + kRect + 2);
        if (y >= from && y < to) G<int16_t>(w + kRect) = int16_t(-4000);
    }
}

std::vector<uint32_t> Pictures() {
    std::vector<uint32_t> hashes(std::begin(game::kMedalImages), std::end(game::kMedalImages));
    for (uint32_t m = 0; m < kMissionCount; m++)
        for (uint32_t k = 0; k < 4; k++) hashes.push_back(R32(kRewards + m * kRewardsSize + kRewardPictures + k * 4));
    for (const game::Achievement& a : game::Achievements())
        if (a.played_in) hashes.push_back(a.image);
    return hashes;
}

std::vector<int> Lines(int rows) {
    std::vector<int> lines;
    for (int i = 0; i + 1 < rows; i++) lines.push_back(kLineAt + i * kRowStep);
    return lines;
}

void BuildRecords(X86Context& ctx, uint32_t record, uint32_t page) {
    Records r;
    r.page = page;
    r.mission = WidgetOf(page, kRecordsMission);
    Image(ctx, record, kLeftBox, kBoxTop, kLeftWide, kBoxTall, BoxPicture(kLeftWide, kBoxTall, Lines(kMissionRows)), 30);
    Image(ctx, record, kRightBox, kBoxTop, kRightWide, kBoxTall, BoxPicture(kRightWide, kBoxTall, Lines(kBestRows)), 30);
    Image(ctx, record, kLeftBox, kGoalsTop, kGoalsWide, kGoalsTall, BoxPicture(kGoalsWide, kGoalsTall, {}), 30);
    Text(ctx, record, kTitleSlots, kLeftBox + 11, kBoxTop + 6, 200, game::GameText("MISSION"), kOrange);
    Text(ctx, record, kTitleSlots + 1, kRightBox + 11, kBoxTop + 6, 200, game::GameText("YOUR BEST"), kOrange);
    Text(ctx, record, kTitleSlots + 2, kLeftBox + 11, kGoalsTop + (kGoalsTall - kTextTall) / 2, 110, game::GameText("ACHIEVEMENTS"), kOrange);
    for (int t = 0; t < 3; t++) SetTextScale(Slot(kTitleSlots + t), kHeadingSize);
    for (int t = 0; t < kMissionRows + kBestRows; t++) SetTextScale(Slot(22 + t), kSmallSize);
    SetTextScale(Slot(kGoalsSlot), kCountSize);
    for (int i = 0; i < kMissionRows + kBestRows; i++) {
        bool left = i < kMissionRows;
        int box = left ? kLeftBox : kRightBox, wide = left ? kLeftWide : kRightWide;
        int y = kRowTop + (left ? i : i - kMissionRows) * kRowStep;
        Row& row = r.rows[i];
        row.label_slot = i;
        row.value_slot = 11 + i;
        row.more_slot = 22 + i;
        row.right = box + wide - kInset;
        row.y = y;
        row.label = Text(ctx, record, row.label_slot, box + kInset, y, 160, " ", kLabel, kBigFont);
        row.value = Text(ctx, record, row.value_slot, row.right - 40, y, 40, " ", kBright, kBigFont);
        row.more = Text(ctx, record, row.more_slot, row.right - 20, y, 20, " ", kSmallText);
    }
    r.medal = Image(ctx, record, 0, kRowTop + kRowStep, 44, 22, nullptr, 24);
    for (int i = 0; i < kGoals; i++)
        r.goals[i] = Image(ctx, record, kGoalsX + i * kGoalStep, kGoalsTop + (kGoalsTall - kGoal) / 2, kGoal, kGoal, nullptr, 24);
    r.goals_text = Text(ctx, record, kGoalsSlot, kGoalsX, kGoalsTop + (kGoalsTall - kTextTall) / 2, 200, " ", kBright, kBigFont);
    HideTheGames(page, kRecordsMission, 150, 418);
    ReplaceBar(ctx, record, page, 150);
    g_records = r;
}

void BuildRewards(X86Context& ctx, uint32_t record, uint32_t page) {
    Rewards r;
    r.page = page;
    r.mission = WidgetOf(page, kRewardsMission);
    Image(ctx, record, kLeftBox, kRewardsTop, kGoalsWide, kRewardsTall, BoxPicture(kGoalsWide, kRewardsTall, {}, kWideShade), 30);
    r.card = Image(ctx, record, kCardX, kCardY, kCardW, kCardH, &Card().frame, 26);
    for (int i = 0; i < kOthers; i++) {
        int y = kOtherTop + i * kOtherStep;
        r.pictures[i] = Image(ctx, record, kOtherX, y + 6, kOtherPicture, kOtherPicture, nullptr, 26);
        r.medals[i] = Image(ctx, record, kOtherX + kOtherPicture - 17, y + 6 + kOtherPicture - 20, kOtherMedal, kOtherMedal, nullptr, 25);
        int slot = kRewardSlots + i * 3;
        r.titles[i] = Text(ctx, record, slot, kOtherText, y + 12, 220, " ", kBright, kBigFont);
        r.kinds[i] = Text(ctx, record, slot + 1, kOtherText, y + 33, 220, " ", kOrange);
        r.states[i] = Text(ctx, record, slot + 2, kOtherText, y + 49, 220, " ", kLabel);
        SetTextScale(Slot(slot + 1), kSmallSize);
        SetTextScale(Slot(slot + 2), kSmallSize);
    }
    HideTheGames(page, kRewardsMission, 115, 418);
    ReplaceBar(ctx, record, page, 115);
    g_rewards = r;
}

struct Medals {
    bool won[4] = {};
    int best = -1;  // 0 bronze .. 3 platinum
    int count = 0;
};

Medals MedalsOf(X86Context& ctx, uint32_t level) {
    Medals m;
    uint32_t at = kernel::CallGuest(ctx, kMedals, {level});
    for (int i = 0; at && i < 4; i++) {
        m.won[i] = G<uint8_t>(at + kMedalAt[i]) != 0;
        if (m.won[i]) m.best = i, m.count++;
    }
    return m;
}

uint32_t RewardsRow(uint32_t level) {
    for (uint32_t m = 0; m < kMissionCount; m++)
        if (R32(kRewards + m * kRewardsSize) == level) return kRewards + m * kRewardsSize;
    return 0;
}

bool Driving(uint32_t level) { return level >> 24 == 0x09; }

std::string Time(uint32_t hundredths) {
    uint32_t seconds = hundredths / 100;
    char text[16];
    std::snprintf(text, sizeof text, "%u:%02u", seconds / 60, seconds % 60);
    return text;
}

// 184,250
std::string Thousands(uint32_t n) {
    std::string digits = std::to_string(n), out;
    for (size_t i = 0; i < digits.size(); i++) {
        if (i && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return out;
}

void ShowRecords(X86Context& ctx, Records& r, uint32_t level) {
    uint32_t record = kernel::CallGuest(ctx, kMissionRecord, {level});
    uint32_t moves = record ? R32(record + 0x18) : 0;
    uint32_t high = record ? R32(record + 0x30) : 0, found = moves ? R32(moves + 8) : 0, of = moves ? R32(moves) : 0;
    static const uint32_t out = mem::AllocSystem(4);
    int upgrades = 0;
    for (uint32_t which = 1; which <= 4; which++) {
        W32(out, 0);
        if ((kernel::CallGuest(ctx, kUpgrade, {kUpgrades, level, which, 0, out}) & 0xFF) && R32(out) == 4) upgrades++;
    }
    Medals medals = MedalsOf(ctx, level);
    game::MissionRuns runs = game::MissionRunsOf(level);
    const std::string of_text = game::GameText("of") + " ";
    auto row = [&](int i, const std::string& label, const std::string& value, bool dim = false, const std::string& more = {}) {
        SetText(ctx, r.rows[i].label, r.rows[i].label_slot, label, dim ? kDimText : kLabel);
        SetValue(ctx, r.rows[i], value, dim ? kDimText : kBright, more);
    };
    row(0, game::GameText("High Score"), Thousands(high));
    // the best medal's own 007 in its colour, its name small after it
    static constexpr const char* kMedalWords[] = {"Bronze", "Silver", "Gold", "Platinum"};
    if (medals.best < 0) {
        row(1, game::GameText("Best Medal"), game::GameText("None"), true);
    } else {
        row(1, game::GameText("Best Medal"), " ", false, game::GameText(kMedalWords[medals.best]));
        int more = int(Measure(ctx, Slot(r.rows[1].more_slot), true) * kSmallSize + 0.5f);
        MoveTo(r.medal, r.rows[1].right - more - 4 - 44, r.rows[1].y - 3);
    }
    ShowPicture(ctx, r.medal, medals.best < 0 ? nullptr : game::MenuImage(game::kMedalImages[medals.best]));
    if (of) row(2, game::GameText("Bond Moves"), std::to_string(found), false, of_text + std::to_string(of));
    else row(2, game::GameText("Bond Moves"), "-", true);
    row(3, game::GameText("Upgrades Unlocked"), std::to_string(upgrades));
    row(4, game::GameText("Rewards"), std::to_string(medals.count), false, of_text + "4");
    bool done = runs.completed != 0;
    const std::string none = "-";
    int i = kMissionRows;
    row(i++, game::GameText("Best Time"), done && runs.best_time ? Time(runs.best_time) : none, !done);
    if (Driving(level)) {
        bool aston = level == 0x09000001 || level == 0x09000006;  // the crashes are the Aston Martin's
        row(i++, game::GameText("Times Completed"), std::to_string(runs.completed), !done);
        row(i++, game::GameText("Cars Crashed"), aston ? std::to_string(runs.crashes) : none, !aston || !runs.crashes);
        row(i++, game::GameText("Damage Taken"), done ? std::to_string(100 - std::min(runs.health, 100u)) + "%" : none, !done);
        row(i++, game::GameText("Accuracy"), none, true);
        row(i++, " ", " ");
    } else {
        row(i++, game::GameText("Best Accuracy"), done ? std::to_string(runs.accuracy) + "%" : none, !done);
        row(i++, game::GameText("Enemies Down"), done ? std::to_string(runs.kills) : none, !done);
        row(i++, game::GameText("Subdued"), done ? std::to_string(runs.subdued) : none, !done);
        row(i++, game::GameText("Times Completed"), std::to_string(runs.completed), !done);
        row(i++, game::GameText("Deaths"), std::to_string(runs.deaths), !done && !runs.deaths);
    }
    // the mission's achievements, lit when unlocked
    int shown = 0, unlocked = 0;
    for (const game::Achievement& a : game::Achievements()) {
        if (a.played_in != level || shown >= kGoals) continue;
        ShowPicture(ctx, r.goals[shown++], game::MenuImage(a.image, !a.unlocked));
        if (a.unlocked) unlocked++;
    }
    for (int k = shown; k < kGoals; k++) ShowPicture(ctx, r.goals[k], nullptr);
    SetText(ctx, r.goals_text, kGoalsSlot, std::to_string(unlocked) + " " + of_text + std::to_string(shown) + " " + game::GameText("unlocked"), kBright);
    MoveTo(r.goals_text, kGoalsX + shown * kGoalStep + 10, kGoalsTop + (kGoalsTall - kTextTall) / 2);
}

void ShowRewards(X86Context& ctx, Rewards& r, uint32_t level) {
    uint32_t row = RewardsRow(level);
    Medals medals = MedalsOf(ctx, level);
    g_card = {};
    if (!row) return;
    std::string name = TextOf(ctx, R32(row + kRewardTexts));
    if (size_t at = name.find('\n'); at != std::string::npos) name = name.substr(at + 1);
    std::string earn = "EARN THE " + TextOf(ctx, kMedalNames[0]);
    for (char& ch : earn) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    g_card.page = r.page;
    g_card.locked = !medals.won[0];
    g_card.art = ArtPicture(R32(row + kRewardPictures), g_card.locked);
    g_card.plate = PlatePicture(name, g_card.locked, earn);
    for (int i = 0; i < kOthers; i++) {
        int medal = i + 1;
        bool won = medals.won[medal];
        uint32_t picture = R32(row + kRewardPictures + uint32_t(medal) * 4);
        ShowPicture(ctx, r.pictures[i], game::MenuImage(picture, !won));
        ShowPicture(ctx, r.medals[i], game::MedalBadge(medal, !won));
        int slot = kRewardSlots + i * 3;
        SetText(ctx, r.titles[i], slot, TextOf(ctx, R32(row + kRewardTexts + uint32_t(medal) * 4)), won ? kBright : kDimText);
        SetText(ctx, r.kinds[i], slot + 1, TextOf(ctx, kMedalNames[medal]), kOrange);
        SetText(ctx, r.states[i], slot + 2, game::GameText(won ? "UNLOCKED" : "LOCKED"), won ? kLabel : kLockedText);
    }
}

}  // namespace pages
}  // namespace

namespace {
namespace pages {

// ours still on this page: a page made again where a freed one was has the same address, but not our widgets
bool OnPage(uint32_t page, uint32_t widget) {
    if (!widget) return false;
    int n = 0;
    for (uint32_t w = FirstWidget(page); w && n < kMostWidgets; w = R32(w), n++)
        if (w == widget) return R32(w + kId) == kOurId;
    return false;
}

}  // namespace pages
}  // namespace

void game::UpdateDossierPages(X86Context& ctx, uint32_t record, uint32_t page) {
    using namespace pages;
    // called each frame for the page in front: one come to again shows its mission again, its records may have changed
    static uint32_t last = 0;
    bool again = page != last;
    last = page;
    uint32_t id = page ? R32(page + kId) : 0;
    if (id != kRecordsPage && id != kRewardsPage) return;
    // once the page has its own widgets, ours after them
    if (!WidgetOf(page, id) || !WidgetOf(page, id == kRecordsPage ? kRecordsMission : kRewardsMission)) return;
    const X86Context before = ctx;
    static bool loaded = false;
    if (!loaded) {
        game::LoadMenuImages(ctx, Pictures());
        loaded = true;
    }
    if (id == kRecordsPage) {
        if (g_records.page != page || !OnPage(page, g_records.rows[0].label)) BuildRecords(ctx, record, page);
        else if (again) g_records.level = ~0u;
        uint32_t level = g_records.mission ? Post(ctx, g_records.mission, kMissionLevel) : 0;
        if (level && level != g_records.level) {
            g_records.level = level;
            ShowRecords(ctx, g_records, level);
        }
    } else {
        if (g_rewards.page != page || !OnPage(page, g_rewards.card)) BuildRewards(ctx, record, page);
        else if (again) g_rewards.level = ~0u;
        uint32_t level = g_rewards.mission ? Post(ctx, g_rewards.mission, kMissionLevel) : 0;
        if (level && level != g_rewards.level) {
            g_rewards.level = level;
            ShowRewards(ctx, g_rewards, level);
        }
    }
    ctx = before;
}

int game::PointAtDossier(uint32_t page, int x, int y) {
    using namespace pages;
    uint32_t id = page ? R32(page + kId) : 0;
    g_tilt.pointed = false;
    if (id != kRecordsPage && id != kRewardsPage) return 0;
    if (id == kRewardsPage) {
        float sx = float(x - kCardX) / kCardW, sy = float(y - kCardY) / kCardH;
        g_tilt.pointed = sx > -0.25f && sx < 1.25f && sy > -0.15f && sy < 1.15f;
        g_tilt.px = std::clamp(sx, 0.0f, 1.0f);
        g_tilt.py = std::clamp(sy, 0.0f, 1.0f);
    }
    // the mission row's arrows, near its ends
    uint32_t row = WidgetOf(page, id == kRecordsPage ? kRecordsMission : kRewardsMission);
    if (!row) return 0;
    int rx = G<int16_t>(row + kRect), ry = G<int16_t>(row + kRect + 2), rw = G<int16_t>(row + kRect + 4), rh = G<int16_t>(row + kRect + 6);
    constexpr int kReach = 16;
    if (y < ry - 6 || y > ry + rh + 6) return 0;
    if (std::abs(x - (rx + 10)) <= kReach) return -1;
    if (std::abs(x - (rx + rw - 10)) <= kReach) return 1;
    return 0;
}

void game::DossierPointerGone() { pages::g_tilt.pointed = false; }

// the dossier's page handler, cdecl (player, page, ?, message, a, from). The game's opens it from the mission select
// (and two other pages of the game's, 0x40000036 and 38): then the wheel comes in and its list (0x1000010C) is refreshed, so the
// rows have their names at once. From any other page it only sets the wheel still and leaves the list as the page file
// has it, every row "1", until the list is next told to show its rows. Opened from a page of ours (the codename page,
// the achievements, the Select Codename page that loads a codename for the achievements' Dossier) it is as if from the
// mission select; come back to from its own Records, Rewards, Gadgets or Weapons, the wheel stays still as the game has
// it, and the list is refreshed as from the mission select.
X86_EXTERN_FUNC(__imp__sub_00086810);
X86_FUNC(sub_00086810) {
    constexpr uint32_t kOpened = 0x4C, kMissionSelect = 0x4000001C;
    constexpr uint32_t kList = 0x1000010C, kRefresh = 0x2E, kTellPage = 0x72820;  // (player, id, message, a, b)
    constexpr uint32_t kOwnFirst = 0x4000003A, kOwnLast = 0x4000003D;  // Records, Rewards, Gadgets, Weapons
    uint32_t player = R32(ctx.esp + 4), from = R32(ctx.esp + 24);
    bool opened = R32(ctx.esp + 16) == kOpened;
    bool back = from >= kOwnFirst && from <= kOwnLast;
    if (opened && !back && from != kMissionSelect && from != 0x40000036 && from != 0x40000038)
        W32(ctx.esp + 24, kMissionSelect);
    __imp__sub_00086810(ctx, base);
    if (opened && back) {
        const X86Context after = ctx;
        kernel::CallGuest(ctx, kTellPage, {player, kList, kRefresh, 0, 0});
        ctx = after;
    }
}

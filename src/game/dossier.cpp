#include "game/dossier.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <thread>
#include <tuple>
#include <string>
#include <vector>

#include "common/achievements.h"
#include "common/guest_call.h"
#include "common/translations.h"
#include "d3d/d3d8.h"
#include "d3d/strokes.h"
#include "game/level_start.h"
#include "game/menu_images.h"
#include "game/menu_widgets.h"
#include "game/mission_tally.h"
#include "game/mp9_silencer.h"
#include "game/pc_fighters.h"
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

constexpr uint32_t kGlock = 2, kMagnum = 3, kStorm = 5, kCommando = 6, kAims = 7, kShotgun = 8, kTactical = 10, kScorpion = 13, kSamurai = 14;  // rows
// the first row is the one of Bond's four pistols he has earned last (0x869D0 sets it by the pistol's upgrade): a PPK,
// gold PPK, P99, gold P99. Here all four are rows, the P99 and the PPK always, each gold one once it is earned.
struct Pistol {
    uint32_t picture, name, about;
} constexpr kPistols[] = {{0x30000F3, 0x33D, 0x359}, {0x300014F, 0x3C5, 0x3C6}, {0x30000F2, 0x33E, 0x35A},
                          {0x3000150, 0x3C7, 0x3C8}};
constexpr bool kGoldPistol[] = {false, true, false, true};
constexpr uint32_t kNever = 0x3F;  // what improves no weapon

constexpr uint32_t kFirstText = 0x1000980;     // past the game's texts and our others: a name and a description each
constexpr int kRetro = int(game::kPcGuns);  // the first of RetroWars's, in the order of g_guns (pc_guns.cpp)
constexpr int kConsoles = -1, kOurs = -2;      // one of the console's; a model of ours, there if its picture is
constexpr uint32_t kFirstPicture = 0x3000F80;  // past the game's pictures and our others

struct Weapon {
    uint32_t after;     // the game's row it comes after
    const char* name;   // null for a PC gun's own
    const char* about;
    const char* picture;  // null for that of the row
    int gun;            // of pc_guns.h, or one of the two above
} constexpr kWeapons[] = {
    {kMagnum, "Desert Eagle .50", "Magnum handgun firing .50 rounds. Twice the damage of the .357 model, but only a 7-round clip.",
     "dossier_eagle50", -1},
    {kStorm, nullptr, "Fully automatic machine pistol with a silencer and a 32-round clip.", "dossier_mp9s", 1},
    {kStorm, nullptr, "Compact submachine gun with a 50-round magazine. Fully automatic, with a red dot sight.", "dossier_p90", 0},
    {kAims, nullptr, "Bullpup assault rifle with a 25-round clip. Switch between fully automatic fire and 3-round bursts.",
     "dossier_famas", int(game::kFamas)},
    {kSamurai, nullptr, "Rotary machine gun fed by a 100-round box. Devastating sustained fire, but slow to reload.", "dossier_minigun", 2},
    {kMagnum, nullptr, "Semi-automatic .45 pistol with a 7-round clip. Accurate, and hits harder than most sidearms.", "dossier_rw_colt", kRetro + 7},
    {kStorm, nullptr, "Submachine gun with a 30-round clip. Fully automatic and steady at close and medium range.", "dossier_rw_mp5", kRetro + 3},
    {kStorm, nullptr, "Compact submachine gun with a 40-round clip and a very high rate of fire.", "dossier_rw_mp7", kRetro + 4},
    {kStorm, nullptr, "Small machine pistol with a 30-round clip. Fires very fast, but is best kept to close range.", "dossier_rw_tmp9", kRetro + 5},
    {kAims, nullptr, "Rugged assault rifle with a 30-round clip. The hardest hitting of the automatic rifles, but slower to fire.", "dossier_rw_ak47", kRetro + 0},
    {kAims, nullptr, "Accurate assault rifle with a 30-round clip. Fully automatic and easy to keep on target.", "dossier_rw_m4a1", kRetro + 1},
    {kAims, nullptr, "Short assault rifle with a 30-round clip. A light, fast-firing weapon for tight spaces.", "dossier_rw_g36c", kRetro + 2},
    {kAims, nullptr, "Bullpup assault rifle with a 30-round clip and a 3x scope. Fully automatic.", "dossier_rw_aug", kRetro + 9},
    {kAims, nullptr, "Bullpup assault rifle with a 30-round clip and a 4x scope. The most accurate of the automatic rifles.", "dossier_rw_l85a1", kRetro + 10},
    {kAims, nullptr, "Compact bullpup assault rifle with a 30-round clip and a 2x red dot sight.", "dossier_rw_tar21", kRetro + 11},
    {kAims, nullptr, "Modular assault rifle with a 30-round clip and a 3x scope. Hits softer than most, but is easy to keep on target.", "dossier_rw_xm8", kRetro + 15},
    {kAims, nullptr, "Light machine gun fed by a 100-round box. Heavy sustained fire, but wide spread and slow to reload.", "dossier_rw_m249", kRetro + 8},
    {kShotgun, nullptr, "Pump-action shotgun holding 8 shells, loaded one by one. Devastating up close.", "dossier_rw_winchester", kRetro + 6},
    {kTactical, nullptr, "Semi-automatic sniper rifle with a 10-round clip and a 7x scope. Quick follow-up shots.", "dossier_rw_dragunov", kRetro + 12},
    {kTactical, nullptr, "Heavy .50 sniper rifle with a 5-round clip and a 12x scope. Its explosive rounds burst where they hit.", "dossier_rw_aw50f", kRetro + 13},
    {kScorpion, nullptr, "Shoulder-fired rocket launcher with a 4x scope. One fast rocket, then a slow reload.", "dossier_rw_rpg7", kRetro + 14},
    {kCommando, "SG 552 Silenced", "Arctic assault rifle with a built-in silencer and a 30-round clip. Quiet, but without a scope.", "dossier_sg552_arctic", kOurs},
    {kSamurai, "Delta Repeater", "Silent crossbow with a scope and three arrows. Hits hard, but is slow to shoot.", "dossier_delta_repeater", kOurs},
    {kSamurai, "Delta Repeater (EXP)", "The Delta Repeater loaded with exploding arrows. They go off where they hit.", "dossier_exploding_arrow", kOurs},
    {kSamurai, "Knife", "Combat knife for close quarters. Makes no noise.", "dossier_knife", kOurs},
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
    {0x300014F, "dossier_gold_ppk"}, {0x3000150, "dossier_gold_p99"},
    // and of ours that has another shape than the game's: the satchel charge, the remote mine, the decryptor, the grapple gun
    {0x30000F4, "dossier_30000f4"}, {0x3000100, "dossier_3000100"}, {0x30000E1, "dossier_30000e1"}, {0x30000E2, "dossier_30000e2"},
};
constexpr uint32_t kFirstRedrawn = kGlockPicture + 1;

// of the weapons drawn as RetroWars's while the setting has them so (LookFor, pc_guns.cpp)
struct Look {
    uint32_t picture;  // the row's own: the game's, or one of ours by its place in kWeapons
    const char* file;
} constexpr kLooks[] = {
    {kFirstPicture + 0, "dossier_rw_deagle"}, {kFirstPicture + 2, "dossier_rw_p90"}, {kFirstPicture + 3, "dossier_rw_famas"},
    {0x30000FA, "dossier_rw_aiaw"}, {0x30000EB, "dossier_rw_k400"}, {0x30000EA, "dossier_rw_flash"}, {0x30000F7, "dossier_rw_smoke"},
};
static_assert(kWeapons[0].gun == -1 && kWeapons[2].gun == 0 && kWeapons[3].gun == int(game::kFamas));
constexpr uint32_t kFirstLook = kFirstRedrawn + uint32_t(std::size(kRedrawn));

// the picture a row shows: the game's own, or ours of the same gun
uint32_t Shown(uint32_t picture) {
    if (game::RetroLooksWanted()) {
        static int looks = 0;  // as there below
        if (!looks) looks = std::ranges::all_of(kLooks, [](const Look& l) { return game::HasXrayFile((std::string(l.file) + ".xrp").c_str()); }) ? 1 : -1;
        for (uint32_t i = 0; i < std::size(kLooks); i++)
            if (looks > 0 && kLooks[i].picture == picture) return kFirstLook + i;
    }
    static int there[std::size(kRedrawn)] = {};  // 0 not looked for yet, 1 there, -1 not
    for (uint32_t i = 0; i < std::size(kRedrawn); i++) {
        if (kRedrawn[i].picture != picture) continue;
        if (!there[i]) there[i] = game::HasXrayFile((std::string(kRedrawn[i].file) + ".xrp").c_str()) ? 1 : -1;
        return there[i] > 0 ? kFirstRedrawn + i : picture;
    }
    return picture;
}

bool HasPicture(const char* picture) { return game::HasXrayFile((std::string(picture) + ".xrp").c_str()); }

bool Here(const Weapon& weapon) {
    if (weapon.gun == kConsoles) return true;
    if (weapon.gun == kOurs) return HasPicture(weapon.picture);
    if (weapon.gun == int(game::kSilencedMp9Gun) && game::Mp9Here()) return false;  // one with the console's
    if (game::IsRetroGun(weapon.gun)) return game::RetroGunsHere();
    return weapon.gun == int(game::kFamas) ? game::FamasHere() : game::PcGunsHere();
}

struct Rows {
    uint32_t at, count;
};

// the game's rows as they are now, with the other pistol and ours among them
Rows Ready() {
    static const uint32_t rows = mem::AllocSystem((kGameRows + std::size(kPistols) - 1 + kCount) * kRowSize);
    uint32_t count = 0;
    for (uint32_t own = 0; own < kGameRows; own++) {
        uint32_t from = kRows + own * kRowSize;
        auto add = [&] {
            uint32_t to = rows + count++ * kRowSize;
            std::memcpy(&G<uint8_t>(to), &G<uint8_t>(from), kRowSize);
            return to;
        };
        if (own == 0) {
            size_t earned = 0;  // the game's row's, the PPK if it is none of them
            for (size_t i = 0; i < std::size(kPistols); i++)
                if (kPistols[i].name == R32(from + 4)) earned = i;
            for (size_t i = 0; i < std::size(kPistols); i++) {
                if (kGoldPistol[i] && i > earned) continue;
                uint32_t row = add();
                W32(row, Shown(kPistols[i].picture));
                if (i == earned) continue;
                W32(row + 4, kPistols[i].name);
                W32(row + 8, kPistols[i].about);
                W32(row + 12, kNever);
            }
            continue;
        }
        uint32_t shown = add();
        W32(shown, own == kGlock ? kGlockPicture : Shown(R32(shown)));
        for (uint32_t i = 0; i < kCount; i++) {
            if (kWeapons[i].after != own || !Here(kWeapons[i])) continue;
            uint32_t row = add();
            if (kWeapons[i].picture) W32(row, Shown(kFirstPicture + i));
            W32(row + 4, kFirstText + i * 2);
            W32(row + 8, kFirstText + i * 2 + 1);
            W32(row + 12, kNever);
        }
    }
    return {rows, count};
}

// The gadgets page's list, the game's rows with ours after the last that Bond carries (the car's come after it)
constexpr uint32_t kGadgetRows = 0x17D3F0, kGameGadgets = 14, kLastCarried = 9;
struct Gadget {
    const char *name, *about, *picture;
} constexpr kGadgets[] = {
    {"Phone", "Shows your objectives and a map, and takes calls from MI6.", "dossier_phone"},
};
constexpr uint32_t kGadgetCount = uint32_t(std::size(kGadgets));
constexpr uint32_t kGadgetText = 0x10009C0;  // a name and a description each, past the weapons'
constexpr uint32_t kGadgetPicture = kFirstLook + uint32_t(std::size(kLooks));
static_assert(kFirstText + kCount * 2 <= kGadgetText && kGadgetText + kGadgetCount * 2 <= 0x10009F0);

Rows ReadyGadgets() {
    static const uint32_t rows = mem::AllocSystem((kGameGadgets + kGadgetCount) * kRowSize);
    uint32_t count = 0;
    for (uint32_t own = 0; own < kGameGadgets; own++) {
        const uint32_t from = kGadgetRows + own * kRowSize, to = rows + count++ * kRowSize;
        std::memcpy(&G<uint8_t>(to), &G<uint8_t>(from), kRowSize);
        W32(to, Shown(R32(from)));
        for (uint32_t i = 0; own == kLastCarried && i < kGadgetCount; i++) {
            if (!HasPicture(kGadgets[i].picture)) continue;
            const uint32_t row = rows + count++ * kRowSize;
            std::memcpy(&G<uint8_t>(row), &G<uint8_t>(from), kRowSize);
            W32(row, kGadgetPicture + i);
            W32(row + 4, kGadgetText + i * 2);
            W32(row + 8, kGadgetText + i * 2 + 1);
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
constexpr uint32_t kDossierName = 0x10009F0;  // past the weapons' texts; then its description
static_assert(kFirstText + kCount * 2 <= kDossierName);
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
    if (id >= kGadgetText && id < kGadgetText + kGadgetCount * 2) {
        static uint32_t texts[kGadgetCount * 2] = {};
        uint32_t& text = texts[id - kGadgetText];
        if (!text) {
            const Gadget& gadget = kGadgets[(id - kGadgetText) / 2];
            const std::string words = GameText((id - kGadgetText) % 2 ? gadget.about : gadget.name);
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
        std::string words = about ? GameText(weapon.about) : weapon.gun == kOurs ? GameText(weapon.name) : weapon.name;
        text = mem::AllocSystem(uint32_t(words.size()) + 1);
        std::memcpy(&G<char>(text), words.c_str(), words.size() + 1);
    }
    return text;
}

const char* game::DossierPicture(uint32_t id) {
    if (id >= kGadgetPicture && id < kGadgetPicture + kGadgetCount) return kGadgets[id - kGadgetPicture].picture;
    if (id == kGlockPicture) return "dossier_glock";
    if (id >= kFirstRedrawn && id < kFirstRedrawn + std::size(kRedrawn)) return kRedrawn[id - kFirstRedrawn].file;
    if (id >= kFirstLook && id < kFirstLook + std::size(kLooks)) return kLooks[id - kFirstLook].file;
    return id >= kFirstPicture && id < kFirstPicture + kCount ? kWeapons[id - kFirstPicture].picture : nullptr;
}

uint32_t game::DossierHostPicture(uint32_t id) {
    if (id >= kGadgetPicture && id < kGadgetPicture + kGadgetCount) return R32(kGadgetRows + kLastCarried * kRowSize);
    if (id >= kFirstLook && id < kFirstLook + std::size(kLooks)) id = kLooks[id - kFirstLook].picture;
    if (id < kFirstPicture) return id;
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

// the same of the list of gadgets, whose upgrades add a line each to the description
X86_EXTERN_FUNC(__imp__sub_00086CA0);
X86_FUNC(sub_00086CA0) {
    constexpr uint32_t kOpened = 0x49, kAsked = 0x51, kMoved = 0x54;
    constexpr uint32_t kShowRows = 0x7F680, kTellWidget = 0x72630, kTellPage = 0x72820, kImprovement = 0x7CED0, kText = 0x6D460;
    constexpr uint32_t kSetLast = 0x27, kRefresh = 0x2E, kGetRow = 0x40, kSetText = 0x18;
    constexpr uint32_t kDial = 0x1000016A, kPicture = 0x1000016C, kAbout = 0x1000016B, kRing = 0x1000016D;
    struct {
        uint32_t improves, text;
    } constexpr kImproved[] = {{0x03, 0x3B3}, {0x06, 0x3B4}, {0x0C, 0x3B5}, {0x0F, 0x3B6}, {0x12, 0x3B7}, {0x15, 0x3B8}};
    const uint32_t page = R32(ctx.esp + 4), list = R32(ctx.esp + 8), event = R32(ctx.esp + 16);
    if (event != kOpened && event != kAsked && event != kMoved) {
        __imp__sub_00086CA0(ctx, base);
        return;
    }
    const X86Context before = ctx;
    const Rows rows = ReadyGadgets();
    if (event == kAsked) {
        kernel::CallGuest(ctx, kTellWidget, {list, kSetLast, 0, rows.count - 1});
        kernel::CallGuest(ctx, kTellWidget, {list, kRefresh, 0, 0});
    } else {
        kernel::CallGuest(ctx, kShowRows, {page, list, rows.at, kDial, kPicture, kAbout, kRing, event == kOpened});
        const uint32_t row = rows.at + kernel::CallGuest(ctx, kTellWidget, {list, kGetRow, 0, 0}) * kRowSize, improves = R32(row + 12);
        std::string about = &G<char>(kernel::CallGuest(ctx, kText, {R32(row + 8), 0}));
        if (kernel::CallGuest(ctx, kImprovement, {improves, 0}))
            for (const auto& i : kImproved)
                if (i.improves == improves) about += std::string("\n") + &G<char>(kernel::CallGuest(ctx, kText, {i.text, 0}));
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

constexpr uint32_t kRecordsPage = 0x4000003A, kRewardsPage = 0x4000003B, kLastOwnPage = 0x4000003D;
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
// its out: +0 the reward's kind (4 an upgrade), +8 how many of that upgrade are had, +0xC a byte, had
constexpr uint32_t kUpgradeOut = 0x10, kUpgradeHad = 0xC;
// each mission's rewards by medal from +8 of its row: a bit's number, then its kind. The pistol's upgrade is three rows'
// gold, one tier each in the order of the rows: a gold PPK, the P99, a gold P99
constexpr uint32_t kRewardBits = 8, kPistolUpgrade = 0x40000;
constexpr const char* kPistolPictures[] = {"dossier_gold_ppk", "dossier_30000f2", "dossier_gold_p99"};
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
constexpr int kRowTop = kBoxTop + 30, kRowStep = 27, kBestStep = 23, kLineAt = 51, kTextTall = 17, kInset = 12;
constexpr int kGoalsTop = 362, kGoalsWide = 505, kGoalsTall = 54, kGoal = 32, kGoalStep = 42, kGoalsX = kLeftBox + 138;
// Rewards
constexpr int kRewardsTop = 124, kRewardsTall = 284;
constexpr int kCardX = 84, kCardY = 141, kCardW = 170, kCardH = 250;
constexpr int kOtherX = 272, kOtherTop = 136, kOtherStep = 90, kOtherPicture = 60, kOtherMedal = 24, kOtherText = 344;

constexpr int kMissionRows = 6, kBestRows = 7, kGoals = 6, kOthers = 3;
constexpr int kShown = kOthers + 1, kSkinTop = 126, kSkinStep = 71;  // the last mission has one more, for completing it
constexpr int kTokenRow = 3, kToken = 15;  // the 007 Tokens row and its token's side, units
constexpr uint32_t kMaxText = 96;
constexpr int kSlots = 139;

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

// Pictures drawn before they are first shown, by threads of ours while the Dossier's or the results' pages are up: a
// card's words take long to draw, and the menus stood still for each. One asked for that no thread has begun is drawn
// at once.
class Ahead {
public:
    using Draw = std::function<game::ReadyPicture()>;

    void Ask(const std::string& key, Draw draw) {
        std::lock_guard lock(mutex_);
        if (jobs_.contains(key)) return;
        jobs_[key] = std::make_shared<Job>(Job{std::move(draw)});
        order_.push_back(key);
        constexpr int kThreads = 3;
        if (threads_ < kThreads) {
            threads_++;
            std::thread([this] { Work(); }).detach();
        }
    }

    game::ReadyPicture Take(const std::string& key, const Draw& draw) {
        std::unique_lock lock(mutex_);
        auto it = jobs_.find(key);
        if (it == jobs_.end() || it->second->step == kWaiting) {
            jobs_.erase(key);
            lock.unlock();
            return draw();
        }
        std::shared_ptr<Job> job = it->second;
        done_.wait(lock, [&] { return job->step == kDone; });
        jobs_.erase(key);
        return std::move(job->made);
    }

    void Drop() {  // what was not shown after all
        std::lock_guard lock(mutex_);
        jobs_.clear();
        order_.clear();
    }

private:
    enum Step { kWaiting, kDrawing, kDone };
    struct Job {
        Draw draw;
        Step step = kWaiting;
        game::ReadyPicture made;
    };

    void Work() {
        std::unique_lock lock(mutex_);
        while (!order_.empty()) {
            auto it = jobs_.find(order_.front());
            order_.pop_front();
            if (it == jobs_.end() || it->second->step != kWaiting) continue;
            std::shared_ptr<Job> job = it->second;
            job->step = kDrawing;
            lock.unlock();
            game::ReadyPicture made = job->draw();
            lock.lock();
            job->made = std::move(made);
            job->step = kDone;
            done_.notify_all();
        }
        threads_--;
    }

    std::mutex mutex_;
    std::condition_variable done_;
    std::map<std::string, std::shared_ptr<Job>> jobs_;
    std::deque<std::string> order_;
    int threads_ = 0;
};
Ahead& Early() {
    static Ahead& early = *new Ahead;  // its threads may outlast the statics
    return early;
}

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

// over the picture: REWARD CARD along the top, the name on a dark plate at the foot, LOCKED and how to earn it; with the
// bronze medal's badge
game::ReadyPicture DrawPlate(const std::string& name, bool locked, const std::string& earn,
                             const std::optional<std::vector<uint32_t>>& badge) {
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
    if (badge) {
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
    return game::PreparePicture(kCardSide, kCardSide, std::move(bgra));
}

std::map<std::string, game::KeyPicture> g_plates;

std::string PlateKey(const std::string& name, bool locked, const std::string& earn) { return name + (locked ? "\1" + earn : ""); }

Ahead::Draw PlateDrawing(const std::string& name, bool locked, const std::string& earn) {
    return [=, badge = game::MedalBadgePixels(0, kBadge * kTwice, locked)] { return DrawPlate(name, locked, earn, badge); };
}

void AskPlate(const std::string& name, bool locked, const std::string& earn) {
    const std::string key = PlateKey(name, locked, earn);
    if (!g_plates.contains(key)) Early().Ask(key, PlateDrawing(name, locked, earn));
}

const game::KeyPicture* PlatePicture(const std::string& name, bool locked, const std::string& earn) {
    const std::string key = PlateKey(name, locked, earn);
    if (auto it = g_plates.find(key); it != g_plates.end()) return &it->second;
    return &g_plates.emplace(key, game::PlacePicture(Early().Take(key, PlateDrawing(name, locked, earn)))).first->second;
}

// a 007 token as the levels have them: a gold coin with the medals' gold 007 on it. Four texels a unit.
const game::KeyPicture* TokenPicture() {
    static game::KeyPicture made{};
    if (made.texture) return &made;
    auto word = game::MenuImagePixels(game::kMedalImages[2]);
    if (!word || !word->width || !word->height) return nullptr;
    constexpr int kSide = 64;
    Paint coin(kSide);
    float c = kSide / 2.0f;
    for (int y = 0; y < kSide; y++) {
        for (int x = 0; x < kSide; x++) {
            float d = std::hypot(x + 0.5f - c, y + 0.5f - c);
            coin.Over(x, y, 0.48f, 0.31f, 0.09f, Cover(d - c + 0.5f));            // its dark rim
            coin.Over(x, y, 0.91f, 0.75f, 0.38f, Cover(d - c * 0.88f));           // the lit ring
            float shade = 0.85f + 0.15f * (1 - (x + y) / float(2 * kSide));
            coin.Over(x, y, 0.77f * shade, 0.55f * shade, 0.2f * shade, Cover(d - c * 0.74f));  // its face
        }
    }
    // the 007 across 72% of it, its own picture's shape kept
    float w = kSide * 0.72f, h = w * float(word->height) / float(word->width);
    for (int y = 0; y < kSide; y++) {
        for (int x = 0; x < kSide; x++) {
            float u = (x + 0.5f - (kSide - w) / 2) / w, v = (y + 0.5f - (kSide - h) / 2) / h;
            if (u < 0 || v < 0 || u >= 1 || v >= 1) continue;
            uint32_t p = word->bgra[size_t(v * float(word->height)) * word->width + size_t(u * float(word->width))];
            float a = float(p >> 24) / 255;
            coin.Over(x, y, float(p >> 16 & 0xFF) / 255, float(p >> 8 & 0xFF) / 255, float(p & 0xFF) / 255, a);
        }
    }
    made = Upload(coin);
    return &made;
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

// --- the Rewards page after a mission (0x40000038), over the game's: what the run unlocked, each in its row, and the
// mission's reward card big beside them. A new card comes up out of the box's foot face down, fading in, turns one and
// a half times to its face, settles with a wobble and its foil shimmers once; the rows come in one after another, each
// picture with a pop and a glint.

constexpr uint32_t kWonPage = 0x40000038;
// page units, as the mockup has them
// the mission's name in a bar on top as on Records, then the box: the card at its left, the rewards in rows at its right
constexpr int kWonBarY = 86, kWonBarH = 30;
constexpr int kWonBoxX = 60, kWonBoxY = 122, kWonBoxW = 520, kWonBoxH = 289;
constexpr int kWonCardX = 88, kWonCardY = 141;
constexpr int kWonLineGap = 17, kWonTextMiddle = 12, kWonBadge = 12;  // the rows' three lines, the medal's badge
constexpr int kWonHeadY = 122;  // UNLOCKED over the rows
constexpr int kWonX = 300, kWonRowsTop = 158, kWonStep = 80, kWonPicture = 62, kWonText = 375, kWonLineW = 260;
// seconds from the page's first frame
constexpr float kRise = 0.6f, kFadeIn = 0.5f, kRiseFrom = 130;  // units below its place
constexpr float kSpinFrom = 0.5f, kSpinTakes = 0.9f, kTurns = 1.5f, kWobble = 0.45f, kWobbleDegrees = 8;
constexpr float kSweepFrom = kSpinFrom + kSpinTakes + 0.3f, kSweepTakes = 0.8f, kShadowIn = 0.25f;
constexpr float kRowFrom = 0.35f, kRowEvery = 0.3f, kRowTakes = 0.45f, kRowSlide = 20, kGlintAfter = 0.25f, kGlintTakes = 0.35f;
constexpr float kRevealEnd = kSweepFrom + kSweepTakes;

// what 0x7CBF0 gave last: a mission's rewards newly unlocked, 0 bronze (the reward card) to 3 platinum. They are for
// the Rewards page of the menus they were given in only: back in the menus after the next mission, a Rewards page is
// in front for a frame before that mission's results are given, and the page made then from the last mission's stayed
// under the next one's, its pictures showing through and its texts the new ones (they share the text slots): Jaws's
// picture by Oddjob's name after Paris Prelude and The Exchange
struct WonRewards {
    uint32_t level = 0;
    std::vector<int> medals;
    int best = -1;        // the medal won, 0 bronze to 3 platinum
    bool skin = false;    // Drake in his spacesuit too, for completing the last mission
    uint32_t levels = 0;  // LevelStarts() when given
};
WonRewards g_won;

struct WonPage {
    uint32_t page = 0, card = 0;
    float age = -1;  // seconds since it came
    std::chrono::steady_clock::time_point last{};
    bool reveal = false;  // the card is new
    int rows = 0, step = kWonStep, side = kWonPicture, top = kWonRowsTop;
    int over = 14;  // how far over a row's top its letters may be
    std::array<uint32_t, 5> textures{};  // the rows' pictures'
    std::vector<std::pair<uint32_t, uint32_t>> colours;  // its texts': the page sets them its own as it comes in
};
WonPage g_wonpage;

// The Rewards page after a mission is in front. Its age stands still once it is not, at 0 when the menus pass it on the
// way back from a mission quit: gone by alone, it kept the letters of every other page unseen where its rows come in.
bool WonInFront() {
    constexpr uint32_t kPageInFront = 0x25F1D0 + 0x1BC;  // of player 1's menus
    uint32_t page = R32(kPageInFront);
    return page && page == g_wonpage.page && R32(page + kId) == kWonPage;
}

float EaseOut(float t, float p) {
    t = std::clamp(t, 0.0f, 1.0f);
    return 1 - std::pow(1 - t, p);
}

// the card's back: dark red with a fine lattice, two gold lines round it and the medals' gold 007 in the middle; the
// size of the plate, inside the frame
game::ReadyPicture DrawBack(const std::optional<game::MenuPixels>& word) {
    namespace s = gpu::strokes;
    s::Canvas c{1, kCardSide, std::vector<std::array<float, 4>>(size_t(kCardSide) * kCardSide, {0, 0, 0, 0})};
    float w = (kCardW - 2 * kFrame) * kTwice, h = (kCardH - 2 * kFrame) * kTwice;
    auto over = [&](int x, int y, float cr, float cg, float cb, float a) {
        if (x < 0 || y < 0 || x >= kCardSide || y >= kCardSide || a <= 0) return;
        auto& p = c.px[size_t(y) * kCardSide + size_t(x)];
        p = {cr * a + p[0] * (1 - a), cg * a + p[1] * (1 - a), cb * a + p[2] * (1 - a), a + p[3] * (1 - a)};
    };
    constexpr float kLattice = 7 * kTwice, kLine = 0.6f * kTwice;
    for (int y = 0; y < int(h); y++) {
        for (int x = 0; x < int(w); x++) {
            float in = Cover(Inside(x + 0.5f, y + 0.5f, 0, 0, w, h, 7.5f * kTwice));
            if (!in) continue;
            float glow = 1 - std::hypot(x / w - 0.5f, y / h - 0.5f) * 1.6f;
            float r = (58 + 30 * glow) / 255, g = (14 + 8 * glow) / 255, b = (10 + 4 * glow) / 255;
            float a1 = std::fmod(float(x + y), kLattice), a2 = std::fmod(float(x - y) + 4096 * kLattice, kLattice);
            if (a1 < kLine || a2 < kLine) r = r * 1.35f + 8 / 255.0f, g = g * 1.35f + 8 / 255.0f, b = b * 1.35f + 8 / 255.0f;
            over(x, y, r, g, b, in);
            for (auto [inset, cr, cg, cb] : {std::tuple{7.0f, 214, 170, 92}, std::tuple{10.0f, 120, 80, 30}}) {
                float k = inset * kTwice;
                float d = std::abs(Inside(x + 0.5f, y + 0.5f, k, k, w - k, h - k, 5 * kTwice));
                if (d < kTwice / 2.0f + 0.5f) over(x, y, cr / 255.0f, cg / 255.0f, cb / 255.0f, Cover(d - kTwice / 2.0f) * in);
            }
        }
    }
    float ww = 100 * kTwice, wh = ww * float(word->height) / float(word->width);
    for (int y = 0; y < int(wh); y++) {
        for (int x = 0; x < int(ww); x++) {
            uint32_t p = word->bgra[size_t((y + 0.5f) / wh * float(word->height)) * word->width + size_t((x + 0.5f) / ww * float(word->width))];
            over(int((w - ww) / 2) + x, int((h - wh) / 2) + y, float(p >> 16 & 0xFF) / 255, float(p >> 8 & 0xFF) / 255,
                 float(p & 0xFF) / 255, float(p >> 24) / 255);
        }
    }
    constexpr s::Colour kGoldText = {214, 170, 92, 255};
    // small and fine as the concept has them: REWARD CARD at its top, MI6 · CLASSIFIED at its foot
    constexpr float kLetters = 5.5f * kTwice, kStroke = 0.8f * kTwice, kGap = 4 * kTwice;
    s::Text(c, "REWARD CARD", w / 2, 23 * kTwice, kLetters, kStroke, kGoldText);
    float left = s::TextWidth("MI6", kLetters), right = s::TextWidth("CLASSIFIED", kLetters);
    float start = w / 2 - (left + right + 2 * kGap) / 2, foot = h - 23 * kTwice;
    s::Text(c, "MI6", start + left / 2, foot, kLetters, kStroke, kGoldText);
    s::Text(c, "CLASSIFIED", start + left + 2 * kGap + right / 2, foot, kLetters, kStroke, kGoldText);
    float dot_x = start + left + kGap, dot_r = 0.75f * kTwice;
    for (int y = int(foot - 2 * dot_r); y <= int(foot + 2 * dot_r); y++)
        for (int x = int(dot_x - 2 * dot_r); x <= int(dot_x + 2 * dot_r); x++)
            over(x, y, 214 / 255.0f, 170 / 255.0f, 92 / 255.0f, Cover(std::hypot(x + 0.5f - dot_x, y + 0.5f - foot) - dot_r));
    std::vector<uint32_t> bgra(c.px.size());
    for (size_t i = 0; i < c.px.size(); i++) {
        float a = c.px[i][3];
        auto ch = [&](int k) { return uint32_t(std::clamp(a > 0 ? c.px[i][size_t(k)] / a : 0.0f, 0.0f, 1.0f) * 255 + 0.5f); };
        bgra[i] = uint32_t(std::clamp(a, 0.0f, 1.0f) * 255 + 0.5f) << 24 | ch(0) << 16 | ch(1) << 8 | ch(2);
    }
    return game::PreparePicture(kCardSide, kCardSide, std::move(bgra));
}

game::KeyPicture g_back{};
constexpr char kBackKey[] = "\2back";

void AskBack() {
    auto word = game::MenuImagePixels(game::kMedalImages[2]);
    if (!g_back.texture && word && word->width) Early().Ask(kBackKey, [word] { return DrawBack(word); });
}

const game::KeyPicture* BackPicture() {
    if (g_back.texture) return &g_back;
    auto word = game::MenuImagePixels(game::kMedalImages[2]);
    if (!word || !word->width) return nullptr;
    g_back = game::PlacePicture(Early().Take(kBackKey, [&] { return DrawBack(word); }));
    return &g_back;
}

// the card small for its row: its picture in a gold rim, in the middle of a square
const game::KeyPicture* ThumbPicture(uint32_t hash) {
    static std::map<uint32_t, game::KeyPicture> made;
    if (auto it = made.find(hash); it != made.end()) return &it->second;
    auto pixels = game::MenuImagePixels(hash);
    if (!pixels || pixels->width < kArtW + 1 || pixels->height < kArtH + 1) return nullptr;
    constexpr int kSide = 256;
    constexpr float kTall = kSide, kWide = kTall * kCardW / kCardH, kRim = 4 * kTall / kCardH;
    float left = (kSide - kWide) / 2;
    Paint p(kSide);
    for (int y = 0; y < kSide; y++) {
        for (int x = 0; x < kSide; x++) {
            float px = x + 0.5f - left, py = y + 0.5f;
            float in = Cover(Inside(px, py, 0, 0, kWide, kTall, 11 * kTall / kCardH));
            if (!in) continue;
            float t = std::clamp((px / kWide + py / kTall) / 2, 0.0f, 1.0f);
            p.Over(x, y, 0.91f - 0.3f * t, 0.75f - 0.3f * t, 0.44f - 0.25f * t, in);
            float inner = Inside(px, py, kRim, kRim, kWide - kRim, kTall - kRim, 7.5f * kTall / kCardH);
            float a = Cover(inner);
            if (!a) continue;
            float u = (px - kRim) / (kWide - 2 * kRim), v = (py - kRim) / (kTall - 2 * kRim);
            uint32_t c = pixels->bgra[size_t(1 + std::clamp(v, 0.0f, 0.999f) * kArtH) * pixels->width + size_t(1 + std::clamp(u, 0.0f, 0.999f) * kArtW)];
            p.Over(x, y, float(c >> 16 & 0xFF) / 255, float(c >> 8 & 0xFF) / 255, float(c & 0xFF) / 255, a);
        }
    }
    return &made.emplace(hash, Upload(p)).first->second;
}

const game::KeyPicture* LinePicture() {
    static game::KeyPicture made{};
    if (made.texture) return &made;
    Paint p(4);
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) p.Over(x, y, 0x6B / 255.0f, 0x3A / 255.0f, 0x1C / 255.0f, 0.63f);
    made = Upload(p);
    return &made;
}

// a picture of xray\<name>.xrp cut round as the game's reward pictures are, darker when locked; null without it
const game::KeyPicture* RoundXray(const std::string& name, bool dark) {
    static std::map<std::pair<std::string, bool>, game::KeyPicture> made;
    if (auto it = made.find({name, dark}); it != made.end()) return it->second.texture ? &it->second : nullptr;
    game::KeyPicture& shown = made[{name, dark}];
    uint32_t w = 0, h = 0;
    std::vector<uint32_t> px = game::ReadXrayPixels(name.c_str(), w, h);
    if (px.empty() || w != h) return nullptr;
    float c = w / 2.0f, r = c - 0.5f;
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            uint32_t& p = px[size_t(y) * w + x];
            float in = std::clamp(r - std::hypot(x + 0.5f - c, y + 0.5f - c) + 0.5f, 0.0f, 1.0f);
            uint32_t rgb = p & 0xFFFFFF;
            if (dark) {
                auto d = [&](int shift) { return uint32_t(float(rgb >> shift & 0xFF) * 0.35f) << shift; };
                rgb = d(16) | d(8) | d(0);
            }
            p = uint32_t(in * 255 + 0.5f) << 24 | rgb;
        }
    shown = game::MakePicture(int(w), int(h), std::move(px));
    return shown.texture ? &shown : nullptr;
}

// a reward's picture: the game's, or the Dossier's sharper one of the same gun (tools/dossier draws them); the pistol's
// upgrade the gun of its tier
const game::KeyPicture* RewardPicture(uint32_t row, int medal, bool dark) {
    uint32_t picture = R32(row + kRewardPictures + uint32_t(medal) * 4);
    uint32_t bits = R32(row + kRewardBits + uint32_t(medal) * 4);
    std::string file;
    if (bits == kPistolUpgrade) {
        int tier = 0;
        for (uint32_t other = kRewards; other < row; other += kRewardsSize)
            for (uint32_t k = 0; k < 4; k++)
                if (R32(other + kRewardBits + k * 4) == bits) tier++;
        file = kPistolPictures[std::min(tier, int(std::size(kPistolPictures)) - 1)];
    } else {
        for (const Redrawn& r : kRedrawn)
            if (r.picture == picture) file = r.file;
    }
    const game::KeyPicture* shown = file.empty() ? nullptr : RoundXray(file, dark);
    return shown ? shown : game::MenuImage(picture, dark);
}

// Drake in his spacesuit, whom the last mission unlocks for matches once completed, whatever the medal: what it gave
// was the automatic Glock, in all missions from then on (pc_guns.cpp). His picture, or Drake's of the game's own
constexpr uint32_t kDrakePicture = 0x03000148;
const game::KeyPicture* DrakePicture(bool dark) {
    const game::KeyPicture* shown = RoundXray(game::kSpaceDrakePicture, dark);
    return shown ? shown : game::MenuImage(kDrakePicture, dark);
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
    // on the Rewards page after a mission a new card comes in turning: where it is in that, and the box's foot below
    // which it is hidden
    constexpr float kPi = std::numbers::pi_v<float>;
    bool coming = WonInFront() && g_card.page == g_wonpage.page && g_wonpage.reveal && g_wonpage.age < kRevealEnd;
    float age = coming ? std::max(g_wonpage.age, 0.0f) : 99;
    float unit = H / kCardH;
    float show = 1, turn = 0, sweep = -1, boost = 0, shadow = 1, foot = 1e9f;
    if (coming) {
        show = EaseOut(age / kFadeIn, 2);
        foot = Y + float(kWonBoxY + kWonBoxH - kWonCardY) * unit;
        Y += kRiseFrom * (1 - EaseOut(age / kRise, 2)) * unit;
        turn = kTurns * 2 * kPi * (1 - EaseOut((age - kSpinFrom) / kSpinTakes, 2.4f));
        float end = kSpinFrom + kSpinTakes;
        if (age >= end && age < end + kWobble) {
            float u = (age - end) / kWobble;
            turn += kWobbleDegrees * kPi / 180 * std::sin(u * 2 * kPi) * (1 - u);
        }
        shadow = std::clamp((age - kRise) / kShadowIn, 0.0f, 1.0f);
        if (float u = age - kSweepFrom; u >= 0 && u < kSweepTakes) {
            sweep = -0.2f + 1.8f * u / kSweepTakes;
            boost = 0.12f * std::sin(kPi * u / kSweepTakes);
        }
    }
    if (coming && age < kSweepFrom) {  // it leans only once it has settled
        g_tilt = {.px = g_tilt.px, .py = g_tilt.py};
    } else {
        UpdateTilt();
    }
    float ry = (g_tilt.x - 0.5f) * 36 * kPi / 180 + turn;
    float rx = -(g_tilt.y - 0.5f) * 30 * kPi / 180;
    bool facing = std::cos(ry) >= 0;
    float fade = float(alpha) / 255 * show;
    tint = (tint & 0xFFFFFF) | uint32_t(std::lround(float(alpha) * show)) << 24;
    float below = std::clamp((foot - Y) / H, 0.0f, 1.0f);  // the share of the card above the foot
    if (below <= 0) {  // still under the box's foot
        kernel::Return(ctx, ctx.eax, 0);
        return true;
    }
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
    // a piece of the card, what of it is below the foot left out
    auto piece = [&](float s0, float t0, float s1, float t1, float u0, float v0, float u1, float v1, int cols, int rows,
                     const std::function<uint32_t(float, float)>& colour) {
        if (t0 >= below) return;
        if (t1 > below) {
            float k = (below - t0) / (t1 - t0);
            v1 = v0 + (v1 - v0) * k;
            rows = std::max(1, int(std::ceil(float(rows) * k)));
            t1 = below;
        }
        // turned away its triangles would face from us and not be drawn: laid the other way along, they still are
        if (!facing) std::swap(s0, s1), std::swap(u0, u1);
        Queue(ctx, X, Y, W, H, ry, rx, s0, t0, s1, t1, u0, v0, u1, v1, cols, rows, colour);
        kernel::CallGuest(ctx, kFlush, {});
    };
    // its shadow, flat on the page under it
    if (shadow > 0) {
        float m = kShadowMargin * W / kCardW;
        uint32_t dark = (tint & 0xFFFFFF) | uint32_t(std::lround(float(tint >> 24) * shadow)) << 24;
        layer(card.shadow);
        Queue(ctx, X - m, Y - m + 12 * H / kCardH, W + 2 * m, H + 2 * m, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 1,
              [&](float, float) { return dark; }, true);
        kernel::CallGuest(ctx, kFlush, {});
    }
    float fs = kFrame / kCardW, ft = kFrame / kCardH;
    float plate_u = (kCardW - 2 * kFrame) * kTwice / kCardSide, plate_v = (kCardH - 2 * kFrame) * kTwice / kCardSide;
    layer(card.frame);
    piece(0, 0, 1, 1, 0, 0, float(kCardW * kTwice) / kCardSide, float(kCardH * kTwice) / kCardSide, 8, 12, plain);
    if (!facing) {
        // its back, read the right way round from behind
        if (const game::KeyPicture* back = BackPicture()) {
            layer(*back);
            piece(fs, ft, 1 - fs, 1 - ft, plate_u, 0, 0, plate_v, 8, 12, plain);  // read the right way from behind
        }
    } else {
        layer(*g_card.art);
        piece(fs, ft, 1 - fs, 1 - ft, 0, 0, float(kArtW) / kArtSide, float(kArtH) / kArtSide, 8, 12, plain);
        layer(*g_card.plate);
        piece(fs, ft, 1 - fs, 1 - ft, 0, 0, plate_u, plate_v, 8, 12, plain);
    }
    if (!g_card.locked && facing) {
        // the foil: a light rainbow that shifts as the card leans, a glare where the mouse is and a sheen across; once
        // as a new card settles, a brighter sheen sweeps over it
        float tx = g_tilt.x, ty = g_tilt.y;
        float strength = 0.05f + 0.22f * std::hypot(tx - 0.5f, ty - 0.5f) + boost;
        auto foil = [&](float s, float t) {
            float r, g, b;
            Rainbow(0.9f * s + 0.6f * t + 1.5f * tx + 1.0f * ty, r, g, b);
            float glare = std::max(0.0f, 1 - std::hypot(s - tx, t - ty) / 0.6f);
            glare = 0.26f * glare * glare;
            float band = std::abs(0.8f * s + 0.6f * t - (0.7f + (tx - 0.5f) * 0.8f + (ty - 0.5f) * 0.4f));
            float sheen = 0.09f * std::max(0.0f, 1 - band / 0.12f);
            if (sweep > -1) sheen += 2.5f * boost * std::max(0.0f, 1 - std::abs(0.8f * s + 0.6f * t - sweep) / 0.15f);
            float white = glare + sheen;
            float half = 0.5f * fade;
            return Argb((r * strength + white) * half, (g * strength + white) * half, (b * strength + white) * half, 1);
        };
        uint32_t blend = R32(kBlendNow);
        kernel::CallGuest(ctx, kBlend, {kAdd});
        layer(card.mask);
        piece(0, 0, 1, 1, 0, 0, float(kCardW) / kMaskSide, float(kCardH) / kMaskSide, 12, 18, foil);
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
    uint32_t token = 0;  // a 007 token, before the best count of them
    uint32_t goals[kGoals] = {}, goals_text = 0;
};

struct Rewards {
    uint32_t page = 0, mission = 0, level = ~0u;
    uint32_t card = 0;
    uint32_t pictures[kShown] = {}, medals[kShown] = {}, titles[kShown] = {}, kinds[kShown] = {}, states[kShown] = {};
};

Records g_records;
Rewards g_rewards;

// the slots of the texts: Records' rows' labels 0.., values 13.., small parts 26..; its achievements' text, its titles;
// Rewards' from 43, the Rewards page after a mission's from 52
constexpr int kValueSlots = 13, kMoreSlots = 26, kGoalsSlot = 39, kTitleSlots = 40, kRewardSlots = 43, kWonSlots = 52;
constexpr int kSkinSlots = 136;  // Drake's row on either page, after Mission Stats'
constexpr int kStatsSlots = 72;  // Mission Stats': its titles, then four a row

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

// A widget is first drawn where it was made, before it is measured and put in its place, so ours are made out of sight:
// a page's first frame had texts over each other and the new card already open.
constexpr int kUnseen = 4000;
uint32_t InSight(uint32_t widget) {
    if (widget) G<int16_t>(widget + kRect) += int16_t(kUnseen);
    return widget;
}

uint32_t Text(X86Context& ctx, uint32_t record, int slot, int x, int y, int w, const std::string& text, uint32_t colour,
              const char* font = kSmallFont) {
    uint32_t widget = InSight(MakeText(ctx, record, kOurId, {x - kUnseen, y, w, kTextTall, 24}, PutText(slot, text), false));
    Post(ctx, widget, kSetStyle, Style(font));
    Colour(ctx, widget, colour);
    return widget;
}

uint32_t Image(X86Context& ctx, uint32_t record, int x, int y, int w, int h, const game::KeyPicture* picture, int z = 25) {
    return InSight(MakeImage(ctx, record, kOurId, {x - kUnseen, y, w, h, z}, picture));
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
    game::FixRewardPictures();  // before their pictures are loaded, whatever comes first
    std::vector<uint32_t> hashes(std::begin(game::kMedalImages), std::end(game::kMedalImages));
    for (uint32_t m = 0; m < kMissionCount; m++)
        for (uint32_t k = 0; k < 4; k++) hashes.push_back(R32(kRewards + m * kRewardsSize + kRewardPictures + k * 4));
    for (const game::Achievement& a : game::Achievements())
        if (a.played_in) hashes.push_back(a.image);
    hashes.push_back(kDrakePicture);
    return hashes;
}

std::vector<int> Lines(int rows, int step = kRowStep) {
    std::vector<int> lines;
    for (int i = 0; i + 1 < rows; i++) lines.push_back(kLineAt - (kRowStep - step) / 2 + i * step);
    return lines;
}

void BuildRecords(X86Context& ctx, uint32_t record, uint32_t page) {
    Records r;
    r.page = page;
    r.mission = WidgetOf(page, kRecordsMission);
    Image(ctx, record, kLeftBox, kBoxTop, kLeftWide, kBoxTall, BoxPicture(kLeftWide, kBoxTall, Lines(kMissionRows)), 30);
    Image(ctx, record, kRightBox, kBoxTop, kRightWide, kBoxTall, BoxPicture(kRightWide, kBoxTall, Lines(kBestRows, kBestStep)), 30);
    Image(ctx, record, kLeftBox, kGoalsTop, kGoalsWide, kGoalsTall, BoxPicture(kGoalsWide, kGoalsTall, {}), 30);
    Text(ctx, record, kTitleSlots, kLeftBox + 11, kBoxTop + 6, 200, game::GameText("MISSION"), kOrange);
    Text(ctx, record, kTitleSlots + 1, kRightBox + 11, kBoxTop + 6, 200, game::GameText("YOUR BEST"), kOrange);
    Text(ctx, record, kTitleSlots + 2, kLeftBox + 11, kGoalsTop + (kGoalsTall - kTextTall) / 2, 110, game::GameText("ACHIEVEMENTS"), kOrange);
    for (int t = 0; t < 3; t++) SetTextScale(Slot(kTitleSlots + t), kHeadingSize);
    for (int t = 0; t < kMissionRows + kBestRows; t++) SetTextScale(Slot(kMoreSlots + t), kSmallSize);
    SetTextScale(Slot(kGoalsSlot), kCountSize);
    for (int i = 0; i < kMissionRows + kBestRows; i++) {
        bool left = i < kMissionRows;
        int box = left ? kLeftBox : kRightBox, wide = left ? kLeftWide : kRightWide;
        int y = kRowTop + (left ? i * kRowStep : (i - kMissionRows) * kBestStep);
        Row& row = r.rows[i];
        row.label_slot = i;
        row.value_slot = kValueSlots + i;
        row.more_slot = kMoreSlots + i;
        row.right = box + wide - kInset;
        row.y = y;
        row.label = Text(ctx, record, row.label_slot, box + kInset, y, 160, " ", kLabel, kBigFont);
        row.value = Text(ctx, record, row.value_slot, row.right - 40, y, 40, " ", kBright, kBigFont);
        row.more = Text(ctx, record, row.more_slot, row.right - 20, y, 20, " ", kSmallText);
    }
    r.medal = Image(ctx, record, 0, kRowTop + kRowStep, 44, 22, nullptr, 24);
    r.token = Image(ctx, record, 0, kRowTop + kTokenRow * kRowStep + 1, kToken, kToken, nullptr, 24);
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
    for (int i = 0; i < kShown; i++) {
        int y = kOtherTop + i * kOtherStep;  // ShowRewards puts them in their places
        r.pictures[i] = Image(ctx, record, kOtherX, y + 6, kOtherPicture, kOtherPicture, nullptr, 26);
        r.medals[i] = Image(ctx, record, kOtherX + kOtherPicture - 17, y + 6 + kOtherPicture - 20, kOtherMedal, kOtherMedal, nullptr, 25);
        int slot = i < kOthers ? kRewardSlots + i * 3 : kSkinSlots;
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

}  // namespace pages
}  // namespace

void game::FixRewardPictures() {
    using namespace pages;
    // a mission's first level, the medal (0 bronze), the picture it has and the one it should
    struct Fix {
        uint32_t level, medal, was, picture;
    } constexpr kFixes[] = {
        {0x09000003, 3, 0x0300010A, 0x03000147},  // Bond Tux: the MP characters' list (0x17C8E0) has 147 for it
        {0x07000014, 1, 0x030000C4, 0x030000F4},  // Explosive Scenery: no picture of its own; the satchel charge's
    };
    for (const Fix& f : kFixes) {
        uint32_t row = RewardsRow(f.level), at = row + kRewardPictures + f.medal * 4;
        if (row && R32(at) == f.was) W32(at, f.picture);
    }
}

namespace {
namespace pages {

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
    // the most 007 tokens found in a run, a token before the count
    uint32_t tokens = game::MissionTokens(level);
    bool counted = tokens && runs.completed;
    if (counted) row(kTokenRow, game::GameText("007 Tokens"), std::to_string(runs.tokens), false, of_text + std::to_string(tokens));
    else row(kTokenRow, game::GameText("007 Tokens"), "-", true);
    if (counted) MoveTo(r.token, G<int16_t>(r.rows[kTokenRow].value + kRect) - kToken - 4, r.rows[kTokenRow].y + 1);
    ShowPicture(ctx, r.token, counted ? TokenPicture() : nullptr);
    row(4, game::GameText("Upgrades Unlocked"), std::to_string(upgrades));
    row(5, game::GameText("Rewards"), std::to_string(medals.count), false, of_text + "4");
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
        row(i++, " ", " ");
    } else {
        row(i++, game::GameText("Best Accuracy"), done ? std::to_string(runs.accuracy) + "%" : none, !done);
        row(i++, game::GameText("Enemies Down"), done ? std::to_string(runs.kills) : none, !done);
        row(i++, game::GameText("Headshots"), done ? std::to_string(runs.Headshots()) : none, !done);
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

std::string CardName(X86Context& ctx, uint32_t row) {
    std::string name = TextOf(ctx, R32(row + kRewardTexts));
    if (size_t at = name.find('\n'); at != std::string::npos) name = name.substr(at + 1);
    return name;
}

std::string EarnText(X86Context& ctx) {
    std::string earn = "EARN THE " + TextOf(ctx, kMedalNames[0]);
    for (char& ch : earn) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    return earn;
}

// every mission's card, for the Rewards page
void AskCards(X86Context& ctx) {
    const std::string earn = EarnText(ctx);
    for (uint32_t m = 0; m < kMissionCount; m++) {
        const uint32_t row = kRewards + m * kRewardsSize;
        AskPlate(CardName(ctx, row), !MedalsOf(ctx, R32(row)).won[0], earn);
    }
}

// the last mission's card may still be locked where the page is there for Drake alone
bool HasWonCard(X86Context& ctx) {
    return !g_won.skin || std::find(g_won.medals.begin(), g_won.medals.end(), 0) != g_won.medals.end() || MedalsOf(ctx, g_won.level).won[0];
}

// the mission's just done
void AskWonCard(X86Context& ctx) {
    if (const uint32_t row = RewardsRow(g_won.level)) {
        const bool had = HasWonCard(ctx);
        AskPlate(CardName(ctx, row), !had, had ? "" : EarnText(ctx));
    }
    AskBack();
}

void ShowRewards(X86Context& ctx, Rewards& r, uint32_t level) {
    uint32_t row = RewardsRow(level);
    Medals medals = MedalsOf(ctx, level);
    g_card = {};
    if (!row) return;
    const std::string name = CardName(ctx, row), earn = EarnText(ctx);
    g_card.page = r.page;
    g_card.locked = !medals.won[0];
    g_card.art = ArtPicture(R32(row + kRewardPictures), g_card.locked);
    g_card.plate = PlatePicture(name, g_card.locked, earn);
    const bool skin = level == game::kSpaceDrakeMission;
    for (int i = 0; i < kShown; i++) {
        const int y = i < kOthers || skin ? skin ? kSkinTop + i * kSkinStep : kOtherTop + i * kOtherStep : -kUnseen;
        MoveTo(r.pictures[i], kOtherX, y + 6);
        MoveTo(r.medals[i], kOtherX + kOtherPicture - 17, i < kOthers ? y + 6 + kOtherPicture - 20 : -kUnseen);
        MoveTo(r.titles[i], kOtherText, y + 12);
        MoveTo(r.kinds[i], kOtherText, y + 33);
        MoveTo(r.states[i], kOtherText, y + 49);
    }
    if (skin) {
        const bool won = game::SpaceDrakeUnlocked();
        ShowPicture(ctx, r.pictures[kOthers], DrakePicture(!won));
        SetText(ctx, r.titles[kOthers], kSkinSlots, game::GameText(game::kSpaceDrake), won ? kBright : kDimText);
        SetText(ctx, r.kinds[kOthers], kSkinSlots + 1, game::GameText("Complete the mission"), kOrange);
        SetText(ctx, r.states[kOthers], kSkinSlots + 2, game::GameText(won ? "UNLOCKED" : "LOCKED"), won ? kLabel : kLockedText);
    }
    for (int i = 0; i < kOthers; i++) {
        int medal = i + 1;
        bool won = medals.won[medal];
        uint32_t picture = R32(row + kRewardPictures + uint32_t(medal) * 4);
        ShowPicture(ctx, r.pictures[i], RewardPicture(row, medal, !won));
        ShowPicture(ctx, r.medals[i], game::MedalBadge(medal, !won));
        int slot = kRewardSlots + i * 3;
        SetText(ctx, r.titles[i], slot, TextOf(ctx, R32(row + kRewardTexts + uint32_t(medal) * 4)), won ? kBright : kDimText);
        SetText(ctx, r.kinds[i], slot + 1, TextOf(ctx, kMedalNames[medal]), kOrange);
        SetText(ctx, r.states[i], slot + 2, game::GameText(won ? "UNLOCKED" : "LOCKED"), won ? kLabel : kLockedText);
    }
}


// a bar as Records' with a name in its middle
void NameBar(X86Context& ctx, uint32_t record, int slot, int x, int y, int w, int h, const std::string& name) {
    constexpr float kNameSize = 1.15f;
    Image(ctx, record, x, y, w, h, BarPicture(w, h), 30);
    uint32_t text = Text(ctx, record, slot, x, y, w, name, kBright, kBigFont);
    SetTextScale(Slot(slot), kNameSize);
    int wide = int(Measure(ctx, Slot(slot), false) * kNameSize + 0.5f);
    MoveTo(text, x + (w - wide) / 2, y + (h - int(kTextTall * kNameSize)) / 2, int(Measure(ctx, Slot(slot), false)) + 2);
}

// the Rewards page after a mission, laid over the game's: the box, the card big at its left, the rewards unlocked in
// rows at its right under YOU'VE UNLOCKED: and the mission's name
void BuildWon(X86Context& ctx, uint32_t record, uint32_t page) {
    int seen = 0;  // come back to from another page: those made before out of sight, or both lie over each other
    for (uint32_t old = FirstWidget(page); old && seen < kMostWidgets; old = R32(old), seen++)
        if (R32(old + kId) == kOurId) G<int16_t>(old + kRect) = int16_t(-4000);
    WonPage w;
    auto Text = [&](X86Context& c, uint32_t rec, int slot, int x, int y, int wd, const std::string& t, uint32_t colour,
                    const char* font = kSmallFont) {
        uint32_t widget = pages::Text(c, rec, slot, x, y, wd, t, colour, font);
        w.colours.push_back({widget, colour});
        return widget;
    };
    w.page = page;
    uint32_t row = RewardsRow(g_won.level);
    Image(ctx, record, kWonBoxX, kWonBoxY, kWonBoxW, kWonBoxH, BoxPicture(kWonBoxW, kWonBoxH, {}, kWideShade), 30);
    w.card = Image(ctx, record, kWonCardX, kWonCardY, kCardW, kCardH, &Card().frame, 26);
    std::string mission;
    for (const game::Achievement& a : game::Achievements())
        if (a.mission == g_won.level && mission.empty()) mission = a.title;
    NameBar(ctx, record, kWonSlots, kWonBoxX, kWonBarY, kWonBoxW, kWonBarH, mission);
    if (g_won.best >= 0) {  // and the medal won at its right: its badge, its name
        static constexpr uint32_t kBarMedal[] = {0x6B4628FF, 0x64666BFF, 0x786228FF, 0x6E7075FF};
        std::string won = TextOf(ctx, kMedalNames[g_won.best]);
        for (char& ch : won) ch = char(std::toupper(static_cast<unsigned char>(ch)));
        uint32_t text = Text(ctx, record, kWonSlots + 1, 0, kWonBarY, 200, won, kBarMedal[g_won.best], kBigFont);
        SetTextScale(Slot(kWonSlots + 1), 0.85f);
        int wide = int(Measure(ctx, Slot(kWonSlots + 1), false) * 0.85f + 0.5f), right = kWonBoxX + kWonBoxW - 14;
        MoveTo(text, right - wide, kWonBarY + (kWonBarH - 15) / 2, int(Measure(ctx, Slot(kWonSlots + 1), false)) + 2);
        constexpr int kSide = 20;
        Image(ctx, record, right - wide - kSide - 5, kWonBarY + (kWonBarH - kSide) / 2, kSide, kSide, game::MedalBadge(g_won.best), 24);
    }
    Text(ctx, record, kWonSlots + 15, kWonX, kWonHeadY, 200, game::GameText("UNLOCKED"), kOrange, kBigFont);
    SetTextScale(Slot(kWonSlots + 15), kHeadingSize);
    Image(ctx, record, kWonX, kWonHeadY + 20, kWonLineW, 1, LinePicture(), 27);  // above the rows' animated band
    g_card = {};
    if (row) {
        const std::string name = CardName(ctx, row);
        g_card.page = page;
        g_card.locked = !HasWonCard(ctx);
        g_card.art = ArtPicture(R32(row + kRewardPictures), g_card.locked);
        g_card.plate = PlatePicture(name, g_card.locked, g_card.locked ? EarnText(ctx) : "");
    }
    const int medals = row ? int(std::min<size_t>(g_won.medals.size(), 4)) : 0;
    w.rows = medals + (row && g_won.skin);
    w.step = w.rows > 4 ? 50 : w.rows > 3 ? 62 : kWonStep;
    if (w.rows > 4) w.top = 148, w.over = 4;
    const int gap = w.rows > 4 ? 15 : kWonLineGap;
    w.side = std::min(kWonPicture, w.step - 8);
    w.reveal = std::find(g_won.medals.begin(), g_won.medals.end(), 0) != g_won.medals.end();
    static constexpr uint32_t kMedalColours[] = {0x6B4628FF, 0x64666BFF, 0x786228FF, 0x6E7075FF};  // halves of full
    for (int i = 0; i < w.rows; i++) {
        const bool skin = i >= medals;  // Drake's row, the last
        int medal = skin ? -1 : g_won.medals[size_t(i)];
        int y = w.top + i * w.step;
        const game::KeyPicture* shown = skin ? DrakePicture(false)
                                        : medal == 0 ? ThumbPicture(R32(row + kRewardPictures))
                                                     : RewardPicture(row, medal, false);
        if (shown) w.textures[size_t(i)] = shown->texture;
        Image(ctx, record, kWonX, y + (kWonPicture - w.side) / 2, w.side, w.side, shown, 26);
        if (i) Image(ctx, record, kWonX, y + kWonPicture / 2 - w.step / 2, kWonLineW, 1, LinePicture(), 27);  // between rows
        std::string text = skin ? game::GameText(game::kSpaceDrake) : TextOf(ctx, R32(row + kRewardTexts + uint32_t(medal) * 4));
        std::string kind, name = text;
        if (size_t at = text.find('\n'); at != std::string::npos) {
            kind = text.substr(0, at), name = text.substr(at + 1);
            if (!kind.empty() && kind.back() == ':') kind.pop_back();
        } else if (size_t dash = text.find(" - "); dash != std::string::npos) {  // "Upgrade - Pistol"
            kind = text.substr(0, dash), name = text.substr(dash + 3);
        }
        for (char& ch : name) ch = char(std::toupper(static_cast<unsigned char>(ch)));
        std::string medal_name = skin ? game::GameText("Mission completed") : TextOf(ctx, kMedalNames[medal]);
        for (char& ch : medal_name) ch = char(std::toupper(static_cast<unsigned char>(ch)));
        // kind, name and medal one under the other, each clear of the next; the medal's badge before its name
        // the three lines' middles kWonLineGap apart, the middle one level with the picture's; a text's letters are
        // centred kWonTextMiddle below its widget's top at any size
        int middle = y + kWonPicture / 2, slot = skin ? kSkinSlots : kWonSlots + 2 + i * 3;
        int kind_y = middle - gap - kWonTextMiddle, name_y = middle - kWonTextMiddle, medal_y = middle + gap + 1 - kWonTextMiddle;
        Text(ctx, record, slot, kWonText, kind_y, 200, kind, kSmallText, kBigFont);
        Text(ctx, record, slot + 1, kWonText, name_y, 200, name, kBright, kBigFont);
        if (!skin) Image(ctx, record, kWonText, medal_y + kWonTextMiddle - kWonBadge / 2, kWonBadge, kWonBadge, game::MedalBadge(medal), 24);
        Text(ctx, record, slot + 2, kWonText + (skin ? 0 : kWonBadge + 4), medal_y, 200, medal_name, skin ? kOrange : kMedalColours[medal], kBigFont);
        SetTextScale(Slot(slot), 0.74f);
        SetTextScale(Slot(slot + 1), 1.0f);
        SetTextScale(Slot(slot + 2), 0.72f);
    }
    HideTheGames(page, kOurId, 70, 418);
    LOGR("rewards: %zu unlocked in %08X, the card %s", g_won.medals.size(), g_won.level, w.reveal ? "new" : "had");
    g_wonpage = w;
    g_wonpage.age = 0;
}

// --- Mission Stats after a mission (0x40000037), laid over the game's list as the mockup has it: the mission's name in
// a bar, then a box of its rows, RESULT and POINTS, and under a gold line the totals. The rows are the game's own
// (mission_tally.cpp keeps them as it makes them), with ours of Headshots.
constexpr uint32_t kStatsPage = 0x40000037, kStatsList = 0x10000022;  // and the game's list of its rows
constexpr uint32_t kMissionNow = 0x25D7D0;  // the mission's record the tally gave, +0 its first level
constexpr int kStatsBoxY = 122, kStatsBoxH = 289, kStatsLabel = 76, kResultRight = 430, kPointsRight = 564;
constexpr int kStatsHeadY = 129, kStatsTop = 146, kStatsStep = 19, kTotalsGap = 8, kMostStatsRows = 15, kIndent = 16;
constexpr float kCountFrom = 0.3f, kCountTakes = 1.2f;  // the total counted up, seconds from the page's first frame
constexpr uint32_t kGold = 0x7F6A3BFF;
constexpr float kTotalSize = 1.15f;
constexpr uint32_t kStatsOf = 0x5A5040FF;  // "of 30" after a result
constexpr int kTotalGap = 6;  // TOTAL a little apart from the totals above it
constexpr int kStatsFoot = 24;  // from TOTAL's top to the box's foot at least

struct StatsPage {
    uint32_t page = 0, first = 0;  // its first widget of ours, to know ours are still there
    size_t made = ~size_t(0);      // how many rows it shows
    Row rows[kMostStatsRows], points[kMostStatsRows];
    uint32_t token = 0;
    uint32_t total = 0;  // its widget
    int total_slot = 0;
    std::vector<std::pair<uint32_t, uint32_t>> colours;  // its texts': the page sets them its own as it comes in
    uint64_t total_value = 0;
    float age = 0;
    std::chrono::steady_clock::time_point last{};
};
StatsPage g_stats;

uint64_t Number(const std::string& text) {
    uint64_t n = 0;
    for (char c : text)
        if (c >= '0' && c <= '9') n = n * 10 + uint64_t(c - '0');
    return n;
}

std::string Grouped(uint64_t n) {  // 4,207,144
    std::string digits = std::to_string(n), out;
    for (size_t i = 0; i < digits.size(); i++) {
        if (i && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return out;
}

// the total as counted so far, at the right of its column
void ShowTotal(X86Context& ctx, StatsPage& st) {
    if (!st.total) return;
    float u = std::clamp((st.age - kCountFrom) / kCountTakes, 0.0f, 1.0f);
    float eased = 1 - (1 - u) * (1 - u) * (1 - u);
    uint64_t shown = u >= 1 ? st.total_value : uint64_t(double(st.total_value) * eased);
    SetText(ctx, st.total, st.total_slot, Grouped(shown), kGold);
    int wide = int(Measure(ctx, Slot(st.total_slot), false) * kTotalSize + 0.5f);
    MoveTo(st.total, kPointsRight - wide, G<int16_t>(st.total + kRect + 2), int(Measure(ctx, Slot(st.total_slot), false)) + 2);
}

std::string Trimmed(const std::string& text) {
    size_t from = text.find_first_not_of(' '), to = text.find_last_not_of(' ');
    return from == std::string::npos ? std::string() : text.substr(from, to - from + 1);
}

bool Whole(const std::string& text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
}

const game::KeyPicture* GoldLinePicture() {
    static game::KeyPicture made{};
    if (made.texture) return &made;
    Paint p(4);
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) p.Over(x, y, 0xD9 / 255.0f, 0x8A / 255.0f, 0x2E / 255.0f, 0.9f);
    made = Upload(p);
    return &made;
}

// the rows as shown: label, result, the small part after it, points; which are the totals, which the 007 Bonus
struct StatsLine {
    std::string label, result, more, points;
    bool total = false, bonus = false, indented = false, heading = false;
};

std::vector<StatsLine> StatsShown() {
    const std::vector<game::StatsRow>& rows = game::MissionStatsRows();
    std::vector<StatsLine> out;
    bool totals = false;
    const std::string of = game::GameText("of") + " ";
    for (size_t i = 1; i < rows.size(); i++) {  // the first is the game's column titles
        const game::StatsRow& r = rows[i];
        std::string label = Trimmed(r.cells[0]), current = Trimmed(r.cells[1]), target = Trimmed(r.cells[2]),
                    points = Trimmed(r.cells[3]);
        bool indented = !r.cells[0].empty() && r.cells[0][0] == ' ';
        if (label.empty() && current.empty() && points.empty()) {  // the gap before the totals
            totals = true;
            continue;
        }
        StatsLine s{label};
        s.indented = indented;
        s.heading = !totals && current.empty() && points.empty();  // over the rows after it, Opponents
        s.total = totals;
        s.bonus = r.label == game::kBonusRow;
        if (!totals) {
            s.result = current;
            if (Whole(target) && Whole(current)) s.more = of + target;
        }
        s.points = points;
        out.push_back(std::move(s));
    }
    return out;
}

void BuildStats(X86Context& ctx, uint32_t record, uint32_t page, const std::vector<StatsLine>& shown) {
    // made again as the game tells its list more rows: the first ones made out of sight, or both lie over each other
    int seen = 0;
    for (uint32_t w = FirstWidget(page); w && seen < kMostWidgets; w = R32(w), seen++)
        if (R32(w + kId) == kOurId) G<int16_t>(w + kRect) = int16_t(-4000);
    StatsPage st;
    st.page = page;
    int body = int(std::count_if(shown.begin(), shown.end(), [](const StatsLine& s) { return !s.total; }));
    // on foot there are three more rows than in a vehicle: as close as it takes for TOTAL to stay in the box
    int steps = std::min<int>(int(shown.size()), kMostStatsRows) - 1, room = kStatsBoxY + kStatsBoxH - kStatsFoot - kStatsTop - kTotalsGap - kTotalGap;
    const int step = steps > 0 ? std::min(kStatsStep, room / steps) : kStatsStep;
    std::vector<int> lines;
    // halfway between a row's letters and the next's: the big letters stand from about 4 to 17 below a row's top
    constexpr int kLettersTop = 4, kLettersBottom = 17;
    for (int i = 0; i + 1 < body; i++)
        lines.push_back(kStatsTop - kStatsBoxY + i * step + (kLettersBottom + step + kLettersTop) / 2);
    std::string mission;
    uint32_t level = R32(kMissionNow) ? R32(R32(kMissionNow)) : 0;
    for (const game::Achievement& a : game::Achievements())
        if (a.mission == level && mission.empty()) mission = a.title;
    st.first = Image(ctx, record, kWonBoxX, kStatsBoxY, kWonBoxW, kStatsBoxH, BoxPicture(kWonBoxW, kStatsBoxH, lines, kWideShade), 30);
    NameBar(ctx, record, kStatsSlots, kWonBoxX, kWonBarY, kWonBoxW, kWonBarH, mission);
    auto heading = [&](int slot, const std::string& text, int right) {
        uint32_t t = Text(ctx, record, slot, right - 80, kStatsHeadY, 80, text, kOrange);
        st.colours.push_back({t, kOrange});
        SetTextScale(Slot(slot), kHeadingSize);
        int wide = int(Measure(ctx, Slot(slot), true) * kHeadingSize + 0.5f);
        MoveTo(t, right - wide, kStatsHeadY);
    };
    heading(kStatsSlots + 1, game::GameText("RESULT"), kResultRight);
    heading(kStatsSlots + 2, game::GameText("POINTS"), kPointsRight);
    int y = kStatsTop, n = std::min<int>(int(shown.size()), kMostStatsRows);
    bool past = false;
    for (int i = 0; i < n; i++) {
        const StatsLine& s = shown[size_t(i)];
        if (s.total && !past) {
            past = true;
            y += kTotalsGap;
            Image(ctx, record, kStatsLabel - 4, y - 2, kPointsRight - kStatsLabel + 8, 1, GoldLinePicture(), 27);
        }
        bool last = i + 1 == n && s.total;
        if (last) y += kTotalGap;
        int slot = kStatsSlots + 3 + i * 4;
        Row& r = st.rows[i];
        r.label_slot = slot, r.value_slot = slot + 1, r.more_slot = slot + 2, r.right = kResultRight, r.y = y;
        r.label = Text(ctx, record, slot, kStatsLabel + (s.indented ? kIndent : 0), y, 250, s.label,
                       last ? kGold : s.heading ? kOrange : kLabel, kBigFont);
        st.colours.push_back({r.label, last ? kGold : s.heading ? kOrange : kLabel});
        if (last) SetTextScale(Slot(slot), kTotalSize);
        r.value = Text(ctx, record, slot + 1, kResultRight - 40, y, 40, " ", kBright, kBigFont);
        r.more = Text(ctx, record, slot + 2, kResultRight - 20, y, 20, " ", kStatsOf, kBigFont);
        if (!s.result.empty()) {  // "0 of 30": the value bright, what it is of the same size but darker
            SetText(ctx, r.more, r.more_slot, s.more.empty() ? " " : " " + s.more, kStatsOf);
            int more_wide = s.more.empty() ? 0 : int(Measure(ctx, Slot(r.more_slot), false) + 0.5f);
            MoveTo(r.more, kResultRight - more_wide, y, more_wide + 2);
            SetText(ctx, r.value, r.value_slot, s.result, kBright);
            int wide = int(Measure(ctx, Slot(r.value_slot), false) + 0.5f);
            MoveTo(r.value, kResultRight - more_wide - wide, y, wide + 2);
            st.colours.push_back({r.more, kStatsOf});
            st.colours.push_back({r.value, kBright});
        }
        Row& p = st.points[i];
        p.value_slot = slot + 3, p.more_slot = slot + 2, p.right = kPointsRight, p.y = y;
        p.value = Text(ctx, record, slot + 3, kPointsRight - 60, y, 60, " ", last ? kGold : kBright, kBigFont);
        if (last) {
            SetTextScale(Slot(slot + 3), kTotalSize);
            st.total = p.value, st.total_slot = slot + 3, st.total_value = Number(s.points);
        } else if (!s.points.empty()) {
            SetText(ctx, p.value, p.value_slot, s.points, kBright);
            int wide = int(Measure(ctx, Slot(p.value_slot), false) + 0.5f);
            MoveTo(p.value, kPointsRight - wide, y, wide + 2);
        }
        if (s.bonus && r.value) {
            int left = G<int16_t>(r.value + kRect);
            st.token = Image(ctx, record, left - kToken - 5, y + 1, kToken, kToken, TokenPicture(), 24);
        }
        y += step;
    }
    st.made = shown.size();
    HideTheGames(page, kOurId, 70, 418);
    LOGR("stats: %zu rows for %08X", shown.size(), level);
    st.last = std::chrono::steady_clock::now();
    ShowTotal(ctx, st);
    g_stats = st;
}

// a sprite of the rewards' rows on its way to the queue: faded in and slid from the right as its row comes, a picture
// grown a little past its size and back, then a glint across it. False where it goes on as it is.
bool g_won_own = false;

void QueueSprite(X86Context& ctx, const float s[8], uint32_t colour) {
    g_won_own = true;
    kernel::CallGuest(ctx, kSprite, {game::Bits(s[0]), game::Bits(s[1]), game::Bits(s[2]), game::Bits(s[3]), game::Bits(s[4]),
                                     game::Bits(s[5]), game::Bits(s[6]), game::Bits(s[7]), colour});
    g_won_own = false;
}

uint32_t Faded(uint32_t colour, float by) {
    return (colour & 0xFFFFFF) | uint32_t(std::lround(float(colour >> 24) * std::clamp(by, 0.0f, 1.0f))) << 24;
}

}  // namespace pages
}  // namespace

bool game::AnimateWonRewards(X86Context& ctx) {
    using namespace pages;
    const WonPage& w = g_wonpage;
    if (g_won_own || w.age < 0 || w.age > kRowFrom + 5 * kRowEvery + kRowTakes + 1 || !WonInFront()) return false;
    float* s = &G<float>(ctx.esp + 4);  // x, y, w, h, u, v, uw, vh, then the colour
    const float from = float(w.top - w.over);
    if (s[0] < kWonX - 8 || s[1] < from) return false;
    int i = int(std::floor((s[1] - from) / float(w.step)));
    if (i < 0 || i >= w.rows) return false;
    float u = (w.age - kRowFrom - float(i) * kRowEvery) / kRowTakes;
    float a = EaseOut(u, 2);
    uint32_t colour = R32(ctx.esp + 36);
    uint32_t number = R32(kTextureSet);
    bool picture = number < kMostTextures && w.textures[size_t(i)] && R32(kTextures + number * kTextureSize) == w.textures[size_t(i)];
    if (!picture) {
        s[0] += kRowSlide * (1 - a);
        W32(ctx.esp + 36, Faded(colour, a));
        return false;
    }
    if (u <= 0) {
        kernel::Return(ctx, ctx.eax, 0);
        return true;
    }
    float pop = u < 0.85f ? 1 + 0.12f * std::sin(std::numbers::pi_v<float> * std::min(1.0f, u * 1.2f)) : 1;
    float grow = (0.6f + 0.4f * a) * pop;
    float sprite[8] = {s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7]};
    float cx = s[0] + s[2] / 2 + kRowSlide * (1 - a), cy = s[1] + s[3] / 2;
    sprite[2] = s[2] * grow, sprite[3] = s[3] * grow;
    sprite[0] = cx - sprite[2] / 2, sprite[1] = cy - sprite[3] / 2;
    X86Context before = ctx;
    QueueSprite(ctx, sprite, Faded(colour, a));
    // a slanted band of light across it once: its own picture added to itself in thin strips
    float g = (w.age - kRowFrom - float(i) * kRowEvery - kGlintAfter) / kGlintTakes;
    if (g > 0 && g < 1) {
        constexpr int kStrips = 20, kBands = 24;
        constexpr float kWide = 0.17f, kSlant = 0.5f, kBright = 0.6f;
        uint32_t blend = R32(kBlendNow);
        kernel::CallGuest(ctx, kFlush, {});
        kernel::CallGuest(ctx, kBlend, {kAdd});
        for (int band = 0; band < kBands; band++) {
            float top = float(band) / kBands;
            float middle = -kWide + (1 + kSlant + 2 * kWide) * g - kSlant * top;
            for (int k = 0; k < kStrips; k++) {
                float from = std::max(middle + (float(k) / kStrips * 2 - 1) * kWide, 0.0f);
                float to = std::min(middle + (float(k + 1) / kStrips * 2 - 1) * kWide, 1.0f);
                if (to <= from) continue;
                float off = (float(k) + 0.5f) / kStrips * 2 - 1;
                float piece[8] = {sprite[0] + from * sprite[2], sprite[1] + top * sprite[3], (to - from) * sprite[2], sprite[3] / kBands,
                                  sprite[4] + from * sprite[6], sprite[5] + top * sprite[7], (to - from) * sprite[6], sprite[7] / kBands};
                float t = 1 - std::fabs(off);
                QueueSprite(ctx, piece, Faded(colour, kBright * t * t * (3 - 2 * t)));
            }
            kernel::CallGuest(ctx, kFlush, {});
        }
        kernel::CallGuest(ctx, kBlend, {blend});
    }
    ctx = before;
    kernel::Return(ctx, ctx.eax, 0);
    return true;
}

// the rewards of a mission are given, cdecl (its first level, its best medal 1 to 4, ...): those new now are kept for the
// Rewards page that follows
X86_EXTERN_FUNC(__imp__sub_0007CBF0);
X86_FUNC(sub_0007CBF0) {
    using namespace pages;
    uint32_t level = R32(ctx.esp + 4);
    static const uint32_t out = mem::AllocSystem(kUpgradeOut);
    auto had = [&](uint32_t which) {
        std::memset(kernel::HostPtr(out), 0, kUpgradeOut);
        kernel::CallGuest(ctx, kUpgrade, {kUpgrades, level, which, 0, out});
        return G<uint8_t>(out + kUpgradeHad) != 0;
    };
    X86Context before = ctx;
    std::array<bool, 4> was{};
    for (uint32_t which = 1; which <= 4; which++) was[which - 1] = had(which);
    const bool completed = game::SpaceDrakeEarned();
    ctx = before;
    __imp__sub_0007CBF0(ctx, base);
    X86Context after = ctx;
    const uint32_t best = R32(before.esp + 8);  // 0 where the last mission was completed without a medal
    g_won = {level, {}, best ? int(std::clamp<uint32_t>(best, 1, 4)) - 1 : -1, !completed && game::SpaceDrakeEarned(), game::LevelStarts()};
    constexpr uint32_t kShowsRewards = 0x25D78C;  // byte: something new, so the Rewards page comes
    if (g_won.skin) G<uint8_t>(kShowsRewards) = 1;
    for (uint32_t which = 1; which <= 4; which++)
        if (!was[which - 1] && had(which)) g_won.medals.push_back(int(which) - 1);
    ctx = after;
}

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
    // the Rewards card comes in again, and the Stats total counts up again, each time the player comes back to them
    if (again && id == kWonPage) g_wonpage.age = 0, g_wonpage.last = std::chrono::steady_clock::now();
    if (again && id == kStatsPage) g_stats.age = 0, g_stats.last = std::chrono::steady_clock::now();
    constexpr uint32_t kResultsPage = 0x40000036;
    if (again && page) {
        const bool dossier = id >= kRecordsPage && id <= kLastOwnPage || id == kDossierPage, results = id >= kResultsPage && id <= kWonPage;
        const X86Context before = ctx;
        if (dossier || results) game::LoadMenuImages(ctx, Pictures());
        if (dossier) AskCards(ctx);
        else if (results && g_won.level && g_won.levels == game::LevelStarts()) AskWonCard(ctx);
        else if (!results) Early().Drop();
        ctx = before;
    }
    if (id == kStatsPage) {
        std::vector<StatsLine> shown = StatsShown();
        // once the game has told its list all the rows, the totals' last
        static uint32_t told = 0;
        static size_t told_rows = ~size_t(0);
        if (told != page || told_rows != game::MissionStatsRows().size()) {
            told = page, told_rows = game::MissionStatsRows().size();
            const auto& rows = game::MissionStatsRows();
            LOGR("stats: page %08X, %zu rows kept, %zu shown, last %s|%s, widget %d", page, rows.size(), shown.size(),
                 rows.empty() ? "" : rows.back().cells[0].c_str(), rows.empty() ? "" : rows.back().cells[3].c_str(),
                 int(WidgetOf(page, kStatsList) != 0));
            for (const StatsLine& l : shown) LOGR("stats:   %s | %s %s | %s%s", l.label.c_str(), l.result.c_str(), l.more.c_str(), l.points.c_str(), l.total ? " (total)" : "");
        }
        if (!WidgetOf(page, kStatsList) || shown.empty() || !shown.back().total || shown.back().points.empty()) return;
        const X86Context before = ctx;
        if (g_stats.page != page || g_stats.made != shown.size() || !OnPage(page, g_stats.first)) {
            BuildStats(ctx, record, page, shown);
        } else if (g_stats.age < kCountFrom + kCountTakes + 0.1f) {
            auto now = std::chrono::steady_clock::now();
            g_stats.age += std::min(std::chrono::duration<float>(now - g_stats.last).count(), 0.05f);
            g_stats.last = now;
            ShowTotal(ctx, g_stats);
            for (auto [widget, colour] : g_stats.colours) Colour(ctx, widget, colour);
        }
        HideTheGames(page, kOurId, 70, 418);
        ctx = before;
        return;
    }
    if (id == kWonPage) {
        if (!WidgetOf(page, id) || !g_won.level || g_won.levels != game::LevelStarts()) return;
        const X86Context before = ctx;
        static bool loaded = false;
        if (!loaded) game::LoadMenuImages(ctx, Pictures());
        loaded = true;
        auto now = std::chrono::steady_clock::now();
        if (g_wonpage.page != page || !OnPage(page, g_wonpage.card)) BuildWon(ctx, record, page);
        else g_wonpage.age += std::min(std::chrono::duration<float>(now - g_wonpage.last).count(), 0.05f);
        g_wonpage.last = now;
        if (g_wonpage.age < 2.5f)
            for (auto [widget, colour] : g_wonpage.colours) Colour(ctx, widget, colour);
        HideTheGames(page, kOurId, 70, 418);  // and what the game puts there after
        ctx = before;
        return;
    }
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
    if (id == kWonPage && g_wonpage.page == page && !(g_wonpage.reveal && g_wonpage.age < kSweepFrom)) {
        float sx = float(x - kWonCardX) / kCardW, sy = float(y - kWonCardY) / kCardH;
        g_tilt.pointed = sx > -0.25f && sx < 1.25f && sy > -0.15f && sy < 1.15f;
        g_tilt.px = std::clamp(sx, 0.0f, 1.0f);
        g_tilt.py = std::clamp(sy, 0.0f, 1.0f);
        return 0;
    }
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

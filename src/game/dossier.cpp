#include "game/dossier.h"

#include <cstring>
#include <iterator>
#include <string>

#include "common/guest_call.h"
#include "common/translations.h"
#include "game/pc_guns.h"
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
        if (own == kGlock) W32(shown, kGlockPicture);
        if (own == 0) {
            uint32_t name = R32(from + 4), row = add();
            const Pistol& other = name == kP99.name || name == kGoldP99 ? kPpk : kP99;
            W32(row, other.picture);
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

}  // namespace

uint32_t game::DossierText(uint32_t id) {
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
    return id >= kFirstPicture && id < kFirstPicture + kCount ? kWeapons[id - kFirstPicture].picture : nullptr;
}

uint32_t game::DossierHostPicture(uint32_t id) {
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

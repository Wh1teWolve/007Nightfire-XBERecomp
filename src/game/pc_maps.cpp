// Levels of the PC version in place of an Xbox one. A level is one package: its sounds, models and animations, and as
// its last entry the map. tools/pc_maps/convert.py makes a map in the game's own format from a PC level, for the
// package of the Xbox level it borrows the rest from. The package's loader (0xE04A0) reads the file whole into one
// block of the game's heap, sized by the file's length (0xE2D50): the block is asked for larger here, and the map
// written over the package's own once it is read.
//
// The multiplayer menu offers the ones there after its own eight maps. Their level is the one they borrow from, and
// which map it gets is kept aside.
//
// maps\<name>.bin: "NFPM", version, the replaced map's id and size, then the map.

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "core/log.h"
#include "game/pc_maps.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

#include <windows.h>

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kPackage = 0x2ADF74;  // the package read last
constexpr uint32_t kEntries = 0x20;      // u32 size, u8 type, the id as text
constexpr uint32_t kEntrySize = 14;
constexpr uint8_t kMapEntry = 1;

struct Header {
    char magic[4];
    uint32_t version, replaced_id, replaced_size;
};

struct Map {
    const char* file;
    const char* name;
    const char* about;
};
constexpr Map kMaps[] = {
    {"casino", "Casino", "Raise the stakes in the halls and galleries of a grand casino."},
    {"caviar", "Caviar Factory", "Fight between the tanks and catwalks of Zukovsky's caviar factory."},
    {"romania", "Romania", "Cross a snowbound village to reach the enemy's base."},
    {"power", "Power Station", "Keep clear of the machinery in this island power station."},
    {"japan", "Japanese Estate", "Paper walls give little cover in the gardens and halls of this estate."},
    {"jungle", "Jungle", "Hunt your enemies through the ruins on Drake's island."},
    {"tower", "Tower", "Two teams, one skyscraper."},
    {"office", "Offices", "Turn the offices of Phoenix International into a battlefield."},
    {"island", "Island Base", "Storm the concrete base on Drake's island."},
    {"maint", "Maintenance", "Tight corridors and deep shafts below the tower."},
};
constexpr uint32_t kMapCount = uint32_t(std::size(kMaps));
constexpr uint32_t kBorrowed = 0x07000026;  // Phoenix Base: one room, so it asks for no portals

constexpr uint32_t kRows = 0x17C6A0;  // the map menu's: picture, name, description, level, unlocked, text while locked
constexpr uint32_t kRowSize = 24;
constexpr uint32_t kRowLevel = 12;
constexpr uint32_t kOwnRows = 8;
constexpr uint32_t kBorrowedRow = 3;
constexpr uint32_t kFirstText = 0x1000900;  // past the game's texts: a name and a description each
constexpr uint32_t kFirstPicture = 0x3000F00;  // past the game's pictures too
constexpr uint32_t kTextSize = 0x60;
constexpr uint32_t kGetRow = 0x40;  // a list's messages
constexpr uint32_t kSetRange = 0x27;
constexpr uint32_t kListMade = 0x51;  // the map page's
constexpr uint32_t kRowPicked = 0x4B;

// a thing in the level
constexpr uint32_t kFirstThing = 0x1DF34C;
constexpr uint32_t kNextThing = 0x14;
constexpr uint32_t kMiddle = 0x60;
constexpr uint32_t kOwn = 0xBC;     // what its kind keeps
constexpr uint32_t kRemoved = 0xCC;  // a bit, 0x10
constexpr uint32_t kDoorState = 0xD0;
constexpr uint32_t kThingKind = 0xDB;
constexpr uint16_t kShut = 2, kOpen = 4;
// a door's own
constexpr uint32_t kDoorFlags = 0x6C;
constexpr uint32_t kOpenFor = 0x6E;  // frames
// The converted maps' doors have one of these, the game's own have neither
constexpr uint16_t kOpensNear = 0x40;  // for whoever comes near
constexpr uint16_t kOpensNearBot = 0x80;  // for the computer's players, who never use a door; others open it by hand
constexpr float kNear = 1.5f, kNearHeight = 1.4f;  // metres
constexpr uint32_t kBots = 0x262814, kBotSize = 48, kBotCount = 0x260048;

std::string g_name;
std::vector<uint8_t> g_file;
uint32_t g_extra = 0;  // bytes the package being read is to grow by

std::wstring Path(const std::string& name) {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring s = path;
    return s.substr(0, s.find_last_of(L"\\/") + 1) + L"maps\\" + std::wstring(name.begin(), name.end()) + L".bin";
}

const Header& Head() { return *reinterpret_cast<const Header*>(g_file.data()); }
uint32_t MapSize() { return uint32_t(g_file.size() - sizeof(Header)); }

bool Read(const std::string& name) {
    std::ifstream in(Path(name), std::ios::binary);
    g_file.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    if (g_file.size() > sizeof(Header) && !std::memcmp(Head().magic, "NFPM", 4) && Head().version == 1) return true;
    LOGR("pc maps: maps\\%s.bin is missing or not a converted map", name.c_str());
    g_file.clear();
    return false;
}

// the package's own map makes way
void Replace() {
    uint32_t package = R32(kPackage), count = package ? R32(package + 4) : 0;
    if (!count) return;
    uint32_t at = kEntries + R32(package);  // its first word leaves out the 32 bytes before the entries
    for (uint32_t i = 0; i + 1 < count; i++) at += R32(package + kEntries + i * kEntrySize);
    uint32_t last = package + kEntries + (count - 1) * kEntrySize;
    if (G<uint8_t>(last + 4) != kMapEntry || R32(last) != Head().replaced_size) {
        LOGR("pc maps: %s is not made for this level", g_name.c_str());
        return;
    }
    std::memcpy(&G<uint8_t>(package + at), g_file.data() + sizeof(Header), MapSize());
    W32(last, MapSize());
    LOGR("pc maps: %s, %u bytes for the level's own %u", g_name.c_str(), MapSize(), Head().replaced_size);
}

// the maps whose files are there
const std::vector<uint32_t>& Offered() {
    static const std::vector<uint32_t> maps = [] {
        std::vector<uint32_t> v;
        for (uint32_t i = 0; i < kMapCount; i++)
            if (GetFileAttributesW(Path(kMaps[i].file).c_str()) != INVALID_FILE_ATTRIBUTES) v.push_back(i);
        return v;
    }();
    return maps;
}

uint32_t RowCount() { return kOwnRows + uint32_t(Offered().size()); }

// the game's rows and ours after them, then our texts
uint32_t Rows() {
    static uint32_t at = 0;
    if (at) return at;
    at = mem::AllocSystem((kOwnRows + kMapCount) * kRowSize + kMapCount * 2 * kTextSize);
    if (!at) return 0;
    std::memcpy(&G<uint8_t>(at), &G<uint8_t>(kRows), kOwnRows * kRowSize);
    for (uint32_t i = 0; i < Offered().size(); i++) {
        uint32_t row = at + (kOwnRows + i) * kRowSize, map = Offered()[i];
        std::memcpy(&G<uint8_t>(row), &G<uint8_t>(kRows + kBorrowedRow * kRowSize), kRowSize);
        W32(row, kFirstPicture + map);
        W32(row + 4, kFirstText + map * 2);
        W32(row + 8, kFirstText + map * 2 + 1);
        W32(row + kRowLevel, kBorrowed);
        W32(row + 16, 1);
    }
    uint32_t texts = at + (kOwnRows + kMapCount) * kRowSize;
    for (uint32_t i = 0; i < kMapCount; i++) {
        strcpy_s(&G<char>(texts + i * 2 * kTextSize), kTextSize, kMaps[i].name);
        strcpy_s(&G<char>(texts + (i * 2 + 1) * kTextSize), kTextSize, kMaps[i].about);
    }
    return at;
}

bool IsBot(uint32_t thing) {
    for (uint32_t i = 0; i < R32(kBotCount) && i < 8; i++)
        if (R32(kBots + i * kBotSize) == thing) return true;
    return false;
}

// who stands at a door that opens for them, 0 for nobody
uint32_t AtDoor(uint32_t door, uint16_t flags) {
    for (uint32_t t = R32(kFirstThing); t; t = R32(t + kNextThing)) {
        uint8_t kind = G<uint8_t>(t + kThingKind);
        if ((kind != 2 && kind != 3) || (R32(t + kRemoved) & 0x10)) continue;
        float x = G<float>(t + kMiddle) - G<float>(door + kMiddle), y = G<float>(t + kMiddle + 4) - G<float>(door + kMiddle + 4),
              z = G<float>(t + kMiddle + 8) - G<float>(door + kMiddle + 8);
        if (x * x + z * z > kNear * kNear || y > kNearHeight || y < -kNearHeight) continue;
        if ((flags & kOpensNear) || IsBot(t)) return t;
    }
    return 0;
}

// the picked one's row number, 0 for none of ours
uint32_t Picked() {
    for (uint32_t i = 0; i < Offered().size(); i++)
        if (g_name == kMaps[Offered()[i]].file) return kOwnRows + i;
    return 0;
}

}  // namespace

void game::SetPcMap(const std::string& name) { g_name = name; }

uint32_t game::PcMapText(uint32_t id) {
    if (id < kFirstText || id >= kFirstText + kMapCount * 2 || !Rows()) return 0;
    return Rows() + (kOwnRows + kMapCount) * kRowSize + (id - kFirstText) * kTextSize;
}

uint32_t game::PcMapRow(uint32_t rows, uint32_t level) {
    uint32_t row = rows == kRows && level == kBorrowed ? Picked() : 0;
    return row && Rows() ? Rows() + row * kRowSize : 0;
}

std::string game::PcMapPicture(uint32_t id) {
    return id >= kFirstPicture && id < kFirstPicture + kMapCount ? std::string("..\\maps\\") + kMaps[id - kFirstPicture].file : "";
}

uint32_t game::PcMapHostPicture() { return R32(kRows + kBorrowedRow * kRowSize); }

// the match menu's messages, cdecl (page, list, ..., message): its first row starts a match at once, on one of the game's
// maps
X86_EXTERN_FUNC(__imp__sub_00087460);
X86_FUNC(sub_00087460) {
    if (R32(ctx.esp + 16) == kRowPicked && !g_name.empty()) {
        const X86Context before = ctx;
        if (!(kernel::CallGuest(ctx, 0x72630, {R32(ctx.esp + 8), kGetRow, 0, 0}) & 0xFF)) g_name.clear();
        ctx = before;
    }
    __imp__sub_00087460(ctx, base);
}

// the map page's messages, cdecl (page, list, ..., message): it reads the rows by number, so ours lie after the game's
// meanwhile, where another table starts
X86_EXTERN_FUNC(__imp__sub_00087790);
X86_FUNC(sub_00087790) {
    uint32_t list = R32(ctx.esp + 8), message = R32(ctx.esp + 16);
    if (Offered().empty() || !Rows()) {
        __imp__sub_00087790(ctx, base);
        return;
    }
    if (message == kRowPicked) {
        const X86Context before = ctx;
        uint32_t row = kernel::CallGuest(ctx, 0x72630, {list, kGetRow, 0, 0}) & 0xFF;
        ctx = before;
        g_name = row >= kOwnRows && row < RowCount() ? kMaps[Offered()[row - kOwnRows]].file : "";
    }
    uint8_t saved[kMapCount * kRowSize];
    std::memcpy(saved, &G<uint8_t>(kRows + kOwnRows * kRowSize), sizeof saved);
    std::memcpy(&G<uint8_t>(kRows + kOwnRows * kRowSize), &G<uint8_t>(Rows() + kOwnRows * kRowSize), Offered().size() * kRowSize);
    __imp__sub_00087790(ctx, base);
    std::memcpy(&G<uint8_t>(kRows + kOwnRows * kRowSize), saved, sizeof saved);
    if (message == kListMade) {
        const X86Context before = ctx;
        kernel::CallGuest(ctx, 0x72630, {list, kSetRange, 0, RowCount() - 1});
        ctx = before;
    }
}

// puts a list on the row of a level, cdecl (list, rows, count, level)
X86_EXTERN_FUNC(__imp__sub_000759D0);
X86_FUNC(sub_000759D0) {
    uint32_t row = R32(ctx.esp + 8) == kRows && R32(ctx.esp + 16) == kBorrowed ? Picked() : 0;
    if (!row || !Rows()) {
        __imp__sub_000759D0(ctx, base);
        return;
    }
    uint32_t level = Rows() + row * kRowSize + kRowLevel;
    W32(ctx.esp + 8, Rows());
    W32(ctx.esp + 12, RowCount());
    W32(ctx.esp + 16, ~0u);  // its own for the search
    W32(level, ~0u);
    __imp__sub_000759D0(ctx, base);
    W32(level, kBorrowed);
}

// (file name), cdecl: the file's length
X86_EXTERN_FUNC(__imp__sub_000E2D50);
X86_FUNC(sub_000E2D50) {
    __imp__sub_000E2D50(ctx, base);
    if (g_extra && int32_t(ctx.eax) > 0) ctx.eax += g_extra;
}

// (file name), cdecl
X86_EXTERN_FUNC(__imp__sub_000E04A0);
X86_FUNC(sub_000E04A0) {
    bool replace = !g_name.empty() && Read(g_name);
    if (replace && MapSize() > Head().replaced_size) g_extra = MapSize() - Head().replaced_size;
    __imp__sub_000E04A0(ctx, base);
    g_extra = 0;
    if (replace) Replace();
    g_file = {};
}

// a door's frame, cdecl (door)
X86_EXTERN_FUNC(__imp__sub_0002F930);
X86_FUNC(sub_0002F930) {
    uint32_t door = R32(ctx.esp + 4), own = R32(door + kOwn);
    uint16_t flags = G<uint16_t>(own + kDoorFlags), state = G<uint16_t>(door + kDoorState);
    if ((flags & (kOpensNear | kOpensNearBot)) && (state & (kShut | kOpen))) {
        uint32_t who = AtDoor(door, flags);
        if (who && (state & kOpen)) G<uint16_t>(own + kOpenFor) = 0;
        if (who && (state & kShut)) {
            const X86Context before = ctx;
            kernel::CallGuest(ctx, 0x2F1F0, {door, who, 0});
            ctx = before;
        }
    }
    __imp__sub_0002F930(ctx, base);
}

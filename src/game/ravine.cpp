#include "game/ravine.h"
#include "common/resources.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "common/match_slots.h"
#include "core/log.h"
#include "game/bomb_mode.h"
#include "game/bot_setup.h"
#include "game/pc_maps.h"
#include "game/round_modes.h"
#include "kernel/memory.h"

#include <windows.h>

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kRavine = 0x0700004B;
constexpr uint32_t kOther = 0x07000023;  // any map that has computer players
constexpr uint32_t kChosen = 0x260040, kNext = 0x1F6588, kLevel = 0x1F658C;  // the menu's, the one to load, the one there is
constexpr uint32_t kMatch = 0x260018;

constexpr uint32_t kEntries = 0x20, kEntrySize = 14;  // a package's: u32 size, u8 type, the id as text
constexpr uint32_t kFirstChunk = 4, kRoutes = 0x05, kRoutesBefore = 0x1C;

constexpr uint32_t kBots = match_slots::kComputerObjects, kBotSize = match_slots::kSize, kBotCount = match_slots::kComputerCount;
constexpr uint32_t kPlace = 0x24, kRoom = 0x20, kOwn = 0xBC, kRemoved = 0xCC, kHealth = 0x90;
constexpr uint32_t kRay = 0x2C4E0, kFreeContacts = 0x294D0, kSolid = 0x725;
constexpr uint32_t kFindRooms = 0x20C30, kWorld = 0x1F6674, kFound = 0x1DC570, kFoundCount = 0x1DC670;
constexpr float kDeep = 2.6f;    // metres below a player's middle, which is 1.1 above the floor
constexpr float kBeside = 0.3f;
constexpr float kMoved = 2.0f;   // further in a frame than that is a new start

constexpr uint32_t kStarts = 0x261D58, kStartSize = 0x1C, kStartUsed = 0x18, kStartCount = 64;
constexpr uint32_t kBotStarts = 0xA27FC;  // a match's first start for a computer's player, who is not there yet
constexpr float kNearRoute = 5.0f, kSameFloor = 1.6f;

struct Header {
    char magic[4];
    uint32_t version, map_size, size;
};
struct Point { float x, y, z; };

const std::vector<uint8_t>& File() {
    static const std::vector<uint8_t> file = [] {
        std::ifstream in(game::Resource("maps") / "ravine.nav", std::ios::binary);
        std::vector<uint8_t> v((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const Header* h = reinterpret_cast<const Header*>(v.data());
        if (v.size() > sizeof(Header) && !std::memcmp(h->magic, "NFRV", 4) && h->version == 1 && h->size == v.size() - sizeof(Header)) return v;
        LOGR("ravine: maps\\ravine.nav is missing or not its routes, so no computer players there");
        return std::vector<uint8_t>();
    }();
    return file;
}

const Header& Head() { return *reinterpret_cast<const Header*>(File().data()); }

// the routes' points, as the file has them
const std::vector<Point>& Points() {
    static const std::vector<Point> points = [] {
        std::vector<Point> v;
        if (File().empty()) return v;
        constexpr uint32_t kCount = 4 + 8 + 0x80 + 4 + 32, kFirst = kCount + 16, kSize = 64;
        const uint8_t* d = File().data() + sizeof(Header);
        uint32_t count;
        std::memcpy(&count, d + kCount, 4);
        for (uint32_t i = 0; i < count && kFirst + (i + 1) * kSize <= Head().size; i++) {
            Point p;
            std::memcpy(&p, d + kFirst + i * kSize + 16, sizeof p);
            v.push_back(p);
        }
        return v;
    }();
    return points;
}

bool g_routes = false;  // the level that is there has them
std::array<Point, match_slots::kComputers> g_kept;
std::array<uint32_t, match_slots::kComputers> g_who;

bool There() { return g_routes && R32(kLevel) == kRavine && R32(kMatch); }

// A ray only meets what is in the room it starts in and those seen from there, and a place at a doorway may be in several.
std::vector<uint32_t> RoomsAt(X86Context& ctx, uint32_t who) {
    std::vector<uint32_t> rooms = {R32(who + kRoom)};
    kernel::CallGuest(ctx, kFindRooms, {who + kPlace, R32(kWorld)});
    for (uint32_t i = 0; i < G<uint16_t>(kFoundCount) && i < 16; i++) {
        uint32_t room = R32(kFound + i * 4);
        if (std::find(rooms.begin(), rooms.end(), room) == rooms.end()) rooms.push_back(room);
    }
    return rooms;
}

bool Below(X86Context& ctx, uint32_t who, uint32_t room, const Point& p, float x, float z) {
    static const uint32_t own = mem::AllocSystem(32);
    const float from[] = {p.x + x, p.y, p.z + z}, to[] = {from[0], p.y - kDeep, from[2]};
    std::memcpy(&G<float>(own), from, 12);
    std::memcpy(&G<float>(own + 12), to, 12);
    W32(own + 24, 0);
    kernel::CallGuest(ctx, kRay, {own, own + 12, room, who, 0, own + 24, 0, kSolid, 0x10});
    if (!R32(own + 24)) return false;
    kernel::CallGuest(ctx, kFreeContacts, {own + 24});
    return true;
}

bool Floor(X86Context& ctx, uint32_t who, const Point& p) {
    if (Below(ctx, who, R32(who + kRoom), p, 0, 0)) return true;
    const float beside[][2] = {{0, 0}, {kBeside, 0}, {-kBeside, 0}, {0, kBeside}, {0, -kBeside}};
    for (uint32_t room : RoomsAt(ctx, who))
        for (auto& b : beside)
            if (Below(ctx, who, room, p, b[0], b[1])) return true;
    return false;
}

bool IsBot(uint32_t who) {
    for (uint32_t i = 0; who && i < R32(kBotCount) && i < match_slots::kComputers; i++)
        if (R32(kBots + i * kBotSize) == who) return true;
    return false;
}

// runs something that asks whether the chosen map is Ravine
template <class F>
void AsAnother(F&& f) {
    bool is = R32(kChosen) == kRavine && !File().empty();
    if (is) W32(kChosen, kOther);
    f();
    if (is && R32(kChosen) == kOther) W32(kChosen, kRavine);
}

}  // namespace

uint32_t game::RavineGrowth() {
    g_routes = false;
    return R32(kNext) == kRavine && !File().empty() ? Head().size : 0;
}

bool game::AddRavineRoutes(uint32_t package) {
    uint32_t count = package ? R32(package + 4) : 0;
    if (!count) return false;
    uint32_t map = kEntries + R32(package) + package, last = package + kEntries + (count - 1) * kEntrySize, size = R32(last);
    for (uint32_t i = 0; i + 1 < count; i++) map += R32(package + kEntries + i * kEntrySize);
    if (size != Head().map_size) {
        LOGR("ravine: its map is not the one the routes are for");
        return false;
    }
    for (uint32_t at = kFirstChunk; at + 4 <= size;) {
        uint32_t head = R32(map + at), length = head & 0xFFFFFF;
        if (!length || head >> 24 == kRoutes) break;
        if (head >> 24 == kRoutesBefore) {
            std::memmove(&G<uint8_t>(map + at + Head().size), &G<uint8_t>(map + at), size - at);
            std::memcpy(&G<uint8_t>(map + at), File().data() + sizeof(Header), Head().size);
            W32(last, size + Head().size);
            g_kept = {};
            g_who = {};
            LOGR("ravine: %u route points for computer players", uint32_t(Points().size()));
            return g_routes = true;
        }
        at += length;
    }
    return false;
}

bool game::OnRavine() { return There(); }

void game::RavineFrame(X86Context& ctx) {
    if (!There()) return;
    for (uint32_t i = 0; i < (std::min)(R32(kBotCount), uint32_t(g_kept.size())); i++) {
        uint32_t t = R32(kBots + i * kBotSize);
        if (!t || (R32(t + kRemoved) & 0x10) || !(G<float>(R32(t + kOwn) + kHealth) > 0)) {
            g_who[i] = 0;
            continue;
        }
        Point p = G<Point>(t + kPlace), &kept = g_kept[i];
        float x = p.x - kept.x, y = p.y - kept.y, z = p.z - kept.z;
        if (g_who[i] == t && x * x + y * y + z * z < 1e-6f) continue;
        bool same = g_who[i] == t && x * x + z * z < kMoved * kMoved;
        const X86Context before = ctx;
        bool floor = Floor(ctx, t, p);
        ctx = before;
        if (floor) {
            kept = p;
            g_who[i] = t;
        } else if (same) {
            static int logged = 0;
            if (logged++ < 20) LOGR("ravine: held at %.2f %.2f %.2f from %.2f %.2f %.2f", kept.x, kept.y, kept.z, p.x, p.y, p.z);
            G<Point>(t + kPlace) = kept;
        }
    }
}

// the menu's players for a match, cdecl (): it leaves out the computer's on Ravine. The mode
// may have changed since the bots were set up, and the people's sides.
X86_EXTERN_FUNC(__imp__sub_00075DD0);
X86_FUNC(sub_00075DD0) {
    const X86Context before = ctx;
    game::bots::Settle(ctx);
    ctx = before;
    AsAnother([&] { __imp__sub_00075DD0(ctx, base); });
}

// the match menu's messages, cdecl (page, list, ..., message): it greys out the computer's players there
X86_EXTERN_FUNC(__imp__sub_00088E00);
X86_FUNC(sub_00088E00) {
    AsAnother([&] { __imp__sub_00088E00(ctx, base); });
}

// A start for a player, cdecl (side, who): its number. Some on Ravine are on roofs and balconies one only leaves by a jump;
// the computer's players get the others.
X86_EXTERN_FUNC(__imp__sub_0009D3D0);
X86_FUNC(sub_0009D3D0) {
    if (game::BombDefusal()) {
        const X86Context before = ctx;
        const int start = game::BombStart(ctx, R32(ctx.esp + 4) & 0xFFFF, R32(ctx.esp + 8));
        ctx = before;
        if (start >= 0) return kernel::Return(ctx, uint32_t(start), 0);
    }
    if (!There() || (R32(ctx.esp) != kBotStarts && !IsBot(R32(ctx.esp + 8)))) {
        __imp__sub_0009D3D0(ctx, base);
        return;
    }
    uint16_t used[kStartCount];
    for (uint32_t i = 0; i < kStartCount; i++) {
        uint32_t start = kStarts + i * kStartSize;
        used[i] = G<uint16_t>(start + kStartUsed);
        Point s = G<Point>(start);
        bool near_route = std::any_of(Points().begin(), Points().end(), [&](const Point& p) {
            float x = p.x - s.x, y = s.y - p.y, z = p.z - s.z;
            return x * x + z * z < kNearRoute * kNearRoute && y > -0.5f && y < kSameFloor;
        });
        if (!near_route) G<uint16_t>(start + kStartUsed) = 0;
    }
    __imp__sub_0009D3D0(ctx, base);
    for (uint32_t i = 0; i < kStartCount; i++) G<uint16_t>(kStarts + i * kStartSize + kStartUsed) = used[i];
}

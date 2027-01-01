// Bomb Defusal: see bomb_mode.h. The host's copy decides everything; a guest's copy tells it what its own players hold
// and shows what it is told. To the game it is Team Arena: the sites are two of its satellite dishes, of a kind it has no
// rules for, and the starts are written over its own list of them (0x261D58) a player at a time.
#include "game/bomb_mode.h"

#include <map>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <optional>
#include <random>
#include <string>
#include <string_view>

#include "common/achievements.h"
#include "common/bomb_ui.h"
#include "common/guest_call.h"
#include "common/lan.h"
#include "common/menu.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "common/pad_binds.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/bomb_hands.h"
#include "game/bomb_places.h"
#include "game/bomb_props.h"
#include "game/bomb_shop.h"
#include "game/bot_routes.h"
#include "game/lan_match.h"
#include "game/overview_camera.h"
#include "game/pc_guns.h"
#include "game/pc_maps.h"
#include "game/round_modes.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;
using game::BombAct;
using game::BombEnd;
using game::BombIs;
using game::Bits;
namespace slots = match_slots;

struct V {
    float x = 0, y = 0, z = 0;
};
V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V Cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Length(V a) { return std::sqrt(Dot(a, a)); }
float Across(V a, V b) { return std::hypot(a.x - b.x, a.z - b.z); }
V Unit(V a) {
    const float l = Length(a);
    return l > 1e-6f ? a * (1 / l) : V{0, 0, 1};
}
V Of(const float (&v)[3]) { return {v[0], v[1], v[2]}; }
constexpr V kUp{0, 1, 0};

constexpr uint32_t kLevel = 0x1F658C, kHumans = 0x260044, kStepTime = 0x17C104, kScene = 0x1F6674;
constexpr uint32_t kPosition = 0x24, kYaw = 0x40, kMiddle = 0xA0, kRoom = 0x20, kOwn = 0xBC;
constexpr uint32_t kState = 0xD0, kType = 0xDB;
constexpr uint32_t kScore = 0x18;  // of a score
constexpr uint8_t kComputer = 2, kPlayer = 3;
constexpr uint32_t kPlayerHealth = 0x824, kPlayerArmour = 0x840, kBotHealth = 0x90, kBotTarget = 0x148;
constexpr float kBotArmour = 0.5f;  // a computer player's is so much more health

constexpr uint32_t kRoomAt = 0x20C30, kRay = 0x2C4E0, kFreeContacts = 0x294D0, kContactPosition = 0x38;
constexpr uint32_t kSolid = 0x725;  // what stops a player; asked for in any other way a converted map has no floor
constexpr uint32_t kIsDown = 0x1A190;

// the players' input and views, as loadouts.cpp has them
constexpr uint32_t kActions = 0x1FE6E4, kPlayerBlock = 0x158, kStart = 30, kAction = 14;
constexpr uint32_t kViews = 0x1F661C, kViewLeft = 0xDC, kViewRight = 0xE0, kViewTop = 0xE4, kViewBottom = 0xE8, kViewWorld = 0x108;

// the list of starts: a place, how one there looks, and a word that is set for one that may be used
constexpr uint32_t kStarts = 0x261D58, kStartSize = 0x1C, kStartTurn = 0x0C, kStartUsed = 0x18, kStartCount = 64;
constexpr float kStartHigh = 1.07f;  // above the floor

constexpr float kPlantReach = 4, kDefuseReach = 2.1f, kPickReach = 1.2f, kBotDefuseReach = 2.6f, kBotFarReach = 5.5f;  // metres
constexpr float kDropWait = 1.5f;  // seconds before the one who dropped it may take it up again
constexpr float kBlast = 13, kBlastDamage = 400;

struct Places {
    game::Overview camera;
    V attack, defend, site[2];
};

struct Bomb {
    std::optional<Places> places;
    int round = 0, rounds = 0;
    bool guest = false;
    std::optional<game::BombShare> heard;  // a guest's: what the host said last
    BombIs is = BombIs::Nowhere;
    int carrier = -1, actor = -1;
    BombAct act = BombAct::None;
    float done = 0;  // seconds of it
    int site = 0, last_carrier = -1;
    bool quick = false;  // the one who defuses it has a kit
    V flies;             // thrown, metres a second
    bool flying = false;
    float flown = 0;
    uint32_t thrower = 0;
    float choosing_for = 0;  // seconds
    float drop_age = 0, left = 0, beep = 0, beeps = 0, turn = 0, blast_age = 0;
    int bursts = 0;
    bool out_of_way = false;  // computer players have no way right to it
    V at;
    int wins[2] = {}, winner = 0;
    int target = 0;  // the site the attackers' computer players go for
    std::array<float, slots::kAll> wish{};  // a guest's player holds the key: seconds that is still believed
    std::array<bool, slots::kAll> out{};
    std::array<V, slots::kAll> held{};      // where a computer player stands while the others choose
    std::array<bool, slots::kAll> has_held{}, armoured{};
    std::array<float, slots::kAll> health{};
    std::array<float, slots::kAll> guard{};  // seconds the carrier has stood at its site
    std::array<int, slots::kAll> post{};     // where a computer player keeps watch, by its number and 1
    std::array<float, slots::kAll> post_for{}, asked_for{}, look_for{};  // seconds until another post, another try, another way to look
    std::array<bool, slots::kAll> stands{}, looks_second{};
    int no_way[slots::kAll] = {};  // the post each found no way to
    int phase = -1;
    bool late = false;  // the round is won, and the bomb may still be planted
    bool Goes() const { return phase == 1 || (phase == 2 && late); }
    std::array<BombAct, slots::kPeople> may{};
    uint32_t dish[2][2] = {};
    // this copy's own players: what they last asked of the host, and when again
    std::array<uint8_t, slots::kPeople> asked{};
    std::array<float, slots::kPeople> again{};
    std::array<bool, slots::kPeople> drop_held{};
    std::array<float, slots::kPeople> drop_presses{};  // seconds a pad's button for it has been down
    std::array<bool, slots::kAll> kit{};  // as a guest's copy says
    struct InHand {
        bool out = false, throws = false, thrown = false, works = false;
        float up = 0, at = 0;  // seconds since it was taken out, and of the throw
        uint8_t weapon = 0;    // in hand as it was taken out
    };
    std::array<InHand, slots::kPeople> hand{};
};
Bomb b;
bool g_ready = false;
std::optional<game::Overview> g_first_view;  // over the map before the first round
bool g_waiting = false;
std::array<float, slots::kAll> g_full{};  // a computer player's health as it first came in, which its settings decide
std::array<uint8_t, slots::kAll> g_own_teams{};  // everyone's as the match began
bool g_swapped = false;     // everyone is on the other team than they chose
bool g_ended_swapped = false;  // the last match was left so: its scores are those teams'
bool g_other_first = false;  // drawn for each match: they are in its first half, and not in the second

// A place to keep watch over a site from: it sees the site, has something at its back and a long way to look.
struct Post {
    V at;
    float look[2] = {};  // the two ways worth watching
    bool usable = true;  // until computer players turn out to have no way to it
};
constexpr int kPostsEach = 8;
std::array<std::vector<Post>, 2> g_posts;
bool g_posts_found = false;
std::vector<V> g_starts;                 // the level's own, and how one there looks
std::vector<V> g_start_turns;
std::array<std::vector<std::pair<V, V>>, 2> g_found_bases;  // as they were found
std::array<std::vector<std::pair<V, V>>, 2> g_bases;  // the attackers' and the defenders' places to come in at
std::array<size_t, 2> g_next{};
std::mt19937 g_random{std::random_device{}()};

uint32_t ObjectIn(uint32_t slot) { return R32(slots::kObjects + slot * slots::kSize); }
uint32_t TeamOf(uint32_t slot) { return R32(slots::kTeams + slot * slots::kSize); }
float g_step = 0;
float Step() { return g_step; }
// The game tells no frame longer than a thirtieth of a second, though the match's own clock goes on by the real one: below
// 30 frames per second the bomb would be late by it.
void TakeStep() {
    using Clock = std::chrono::steady_clock;
    constexpr float kLongest = 0.03f, kStall = 0.25f;
    static Clock::time_point last{};
    const Clock::time_point now = Clock::now();
    const float real = std::chrono::duration<float>(now - std::exchange(last, now)).count(), told = (std::max)(G<float>(kStepTime), 0.0f);
    g_step = told < kLongest ? told : std::clamp(real, told, kStall);
}
bool Attacks(uint32_t slot) { return game::BombAttacks(TeamOf(slot)); }
float Takes() { return b.act != BombAct::Defuse ? game::kPlantFor : b.quick ? game::kDefuseQuick : game::kDefuseFor; }
V At(uint32_t object) { return G<V>(object + kPosition); }
void SetAt(uint32_t object, V at) { G<V>(object + kPosition) = at; }

// Which of its side's places one comes in at. In a network match each copy places its own players alone: they are counted
// in the order every copy has them, or two would stand in one place.
size_t PlaceInLine(uint32_t slot, size_t side) {
    if (!game::LanMatchOn()) return g_next[side]++;
    uint32_t next = slots::kPeople, first = slots::kAll;  // one who has no object yet, as the match starts: they are made in the slots' order
    size_t line[2] = {}, place = 0;
    for (const lan::Player& p : lan::LastMatch().players) {
        const bool mine = p.peer == lan::Me();
        const uint32_t here = mine && p.local < slots::kPeople ? p.local : next++;
        const size_t its = game::BombAttacks((p.team == 1) != g_swapped) ? 0 : 1, at = line[its]++;
        if (here == slot) return at;
        if (slot >= slots::kAll && its == side && here < first && !ObjectIn(here)) first = here, place = at;
    }
    return place;
}

bool Alive(X86Context& ctx, uint32_t slot) {
    const uint32_t who = slot < slots::kAll ? ObjectIn(slot) : 0;
    if (!who || !R32(who + kOwn) || b.out[slot] || game::LanGone(int(slot))) return false;
    const uint8_t type = G<uint8_t>(who + kType);
    if (type == kPlayer) return G<uint16_t>(who + kState) == 1;
    if (type != kComputer) return false;
    if (game::LanPuppet(who)) return true;
    const X86Context before = ctx;
    const bool down = kernel::CallGuest(ctx, kIsDown, {who}) & 0xFF;
    ctx = before;
    return !down;
}
bool IsBot(uint32_t slot) {
    const uint32_t who = ObjectIn(slot);
    return who && G<uint8_t>(who + kType) == kComputer && !game::LanPuppet(who);
}

uint32_t RoomAt(X86Context& ctx, V at) {
    static const uint32_t scratch = mem::AllocSystem(sizeof(V));
    G<V>(scratch) = at;
    const X86Context before = ctx;
    const uint32_t room = kernel::CallGuest(ctx, kRoomAt, {scratch, R32(kScene)});
    ctx = before;
    return room;
}

// Where a way from one point to another meets the level, if it does. A ray only meets what is in the room it starts in and
// those seen from there, and on a converted map a point may be in several: the nearest of all counts.
std::optional<V> Meets(X86Context& ctx, V from, V to, uint32_t pass = 0) {
    static const uint32_t scratch = mem::AllocSystem(sizeof(V) * 2 + 4);
    constexpr uint32_t kTo = sizeof(V), kOut = sizeof(V) * 2, kFound = 0x1DC570, kFoundCount = 0x1DC670, kMost = 8;
    std::array<uint32_t, kMost> rooms{RoomAt(ctx, from)};
    uint32_t count = 1;
    for (uint32_t i = 0; i < G<uint16_t>(kFoundCount) && i < 16 && count < kMost; i++) {
        const uint32_t room = R32(kFound + i * 4);
        if (room && std::find(rooms.begin(), rooms.begin() + count, room) == rooms.begin() + count) rooms[count++] = room;
    }
    std::optional<V> meets;
    const X86Context before = ctx;
    for (uint32_t i = 0; i < count; i++) {
        if (!rooms[i]) continue;
        G<V>(scratch) = from;
        G<V>(scratch + kTo) = to;
        W32(scratch + kOut, 0);
        kernel::CallGuest(ctx, kRay, {scratch, scratch + kTo, rooms[i], pass, 0, scratch + kOut, 0, kSolid, 0x10});
        if (const uint32_t contact = R32(scratch + kOut)) {
            const V at = G<V>(contact + kContactPosition);
            if (!meets || Length(at - from) < Length(*meets - from)) meets = at;
            kernel::CallGuest(ctx, kFreeContacts, {scratch + kOut});
        }
    }
    ctx = before;
    return meets;
}

std::optional<V> Floor(X86Context& ctx, V at, uint32_t pass = 0, float deep = 6) {
    return Meets(ctx, at + kUp * 0.4f, at - kUp * deep, pass);
}

// ---- the map's places ----

std::optional<Places> FromTable() {
    const std::string file = game::PcMapFile();
    const uint32_t level = R32(kLevel);
    for (const bomb_places::Map& m : bomb_places::kMaps) {
        if (file.empty() ? level != m.level : file != m.file) continue;
        Places p;
        std::copy_n(m.camera.at, 3, p.camera.at);
        std::copy_n(m.camera.to, 3, p.camera.to);
        p.camera.angle = bomb_places::kAngle;
        p.attack = Of(m.attack), p.defend = Of(m.defend), p.site[0] = Of(m.a), p.site[1] = Of(m.b);
        return p;
    }
    return {};
}

// A map's own file, NAME.bomb beside it: "camera" with six numbers, where it is and where it looks, then "attack",
// "defend", "a" and "b" with three each, in the game's metres.
std::optional<Places> FromFile() {
    const std::wstring path = game::PcMapBeside(L".bomb");
    if (path.empty()) return {};
    std::ifstream in(path);
    Places p;
    p.camera.angle = bomb_places::kAngle;
    std::string what;
    int found = 0;
    auto read = [&](V& v) { return bool(in >> v.x >> v.y >> v.z); };
    while (in >> what) {
        V v, w;
        if (what == "camera" && read(v) && read(w)) {
            p.camera.at[0] = v.x, p.camera.at[1] = v.y, p.camera.at[2] = v.z;
            p.camera.to[0] = w.x, p.camera.to[1] = w.y, p.camera.to[2] = w.z;
            found |= 1;
        } else if (what == "attack" && read(p.attack)) found |= 2;
        else if (what == "defend" && read(p.defend)) found |= 4;
        else if (what == "a" && read(p.site[0])) found |= 8;
        else if (what == "b" && read(p.site[1])) found |= 16;
        else break;
    }
    if (found != 31) return {};
    return p;
}

// any other map: from its starts alone. The two farthest apart are the bases, the sites two others, nearer to the
// defenders and away from each other; the camera is over the middle, as high as the level is open.
std::optional<Places> FromStarts(X86Context& ctx) {
    if (g_starts.size() < 4) return {};
    Places p;
    float best = -1;
    for (V a : g_starts)
        for (V d : g_starts)
            if (const float far = Length(a - d); far > best) best = far, p.attack = a, p.defend = d;
    auto pick = [&](std::optional<V> other) {
        V chosen = p.defend;
        float top = -1e9f;
        for (V s : g_starts) {
            const float from_attack = Length(s - p.attack), from_defend = Length(s - p.defend);
            if (from_defend < 4) continue;
            float value = (std::min)(from_attack, best) - from_defend * 0.5f;
            if (other) value += (std::min)(Length(s - *other), best) * 1.5f;
            if (value > top) top = value, chosen = s;
        }
        return chosen;
    };
    p.site[0] = pick({});
    p.site[1] = pick(p.site[0]);
    const V middle = (p.site[0] + p.site[1]) * 0.5f;
    V over = g_starts[0];
    for (V s : g_starts)
        if (Length(s - middle) < Length(over - middle)) over = s;
    constexpr float kHigh = 22;
    const std::optional<V> roof = Meets(ctx, over, over + kUp * kHigh);
    const V at = over + kUp * (roof ? (std::max)(roof->y - over.y - 0.6f, 0.8f) : kHigh);
    const V to = at + Unit(p.site[0] - at);
    p.camera.at[0] = at.x, p.camera.at[1] = at.y, p.camera.at[2] = at.z;
    p.camera.to[0] = to.x, p.camera.to[1] = to.y, p.camera.to[2] = to.z;
    p.camera.angle = bomb_places::kAngle;
    return p;
}

uint32_t RecordOf(X86Context& ctx, int goal);

// Whether computer players find a way from there to both sites: some starts are on roofs, others in a part of the level the
// routes leave out. True where nothing is known.
bool LeadsToSites(X86Context& ctx, V at) {
    constexpr uint32_t kRoutes = 0x28, kWayCount = 0x2C, kWays = 0x30, kFirst = 0x34, kPointSize = 0x30, kPointData = 0x04, kPointPlace = 0x10;
    constexpr uint8_t kNoWay = 0xFF;
    constexpr float kNear = 5, kMiddle = 1.1f, kStep = 1.6f;  // a start is a player's middle or a little higher
    for (int site = 0; site < 2; site++) {
        const uint32_t record = RecordOf(ctx, site), routes = R32(record + kRoutes), ways = R32(record + kWays);
        if (!routes || !ways) return true;
        float best = kNear;
        bool leads = false;
        for (uint32_t i = 0; i < R32(record + kWayCount); i++) {
            const V p = G<V>(R32(R32(routes + kFirst) + i * kPointSize + kPointData) + kPointPlace);
            const float far = std::hypot(p.x - at.x, p.z - at.z);
            if (far >= best || std::fabs(p.y + kMiddle - at.y) > kStep) continue;
            best = far, leads = G<uint8_t>(ways + i) != kNoWay;
        }
        if (!leads) return false;
    }
    return true;
}

// where a side comes in: the level's own start nearest to its base, then round it where there is room to stand
std::vector<std::pair<V, V>> BaseOf(X86Context& ctx, V base) {
    constexpr float kNear = 14, kSameFloor = 4, kApart = 1.3f, kFromSite = 2.2f;
    constexpr size_t kEnough = 16;
    std::vector<std::pair<V, V>> all;
    std::vector<size_t> order(g_starts.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = i;
    std::ranges::sort(order, {}, [&](size_t i) { return Length(g_starts[i] - base); });
    // not in a site's antenna: RetroWars has a side start round one on some maps
    auto in_antenna = [&](V at) { return std::ranges::any_of(b.places->site, [&](V site) { return Length(at - site) < kFromSite; }); };
    if (std::ranges::any_of(order, [&](size_t i) { return !in_antenna(g_starts[i]); }))
        std::erase_if(order, [&](size_t i) { return in_antenna(g_starts[i]); });
    std::vector<size_t> leading;
    for (size_t i : order)
        if (LeadsToSites(ctx, g_starts[i])) leading.push_back(i);
    if (leading.size() < order.size()) LOGR("bomb: %zu of %zu starts have ways to both sites", leading.size(), order.size());
    if (!leading.empty()) order = leading;
    auto free = [&](V at) { return std::ranges::none_of(all, [&](const auto& s) { return Length(s.first - at) < kApart; }); };
    // the one nearest to it, those round that, near ones first, so that a side comes in together
    if (!order.empty()) all.push_back({g_starts[order[0]], g_start_turns[order[0]]});
    for (size_t from = 0; from < all.size() && all.size() < kEnough; from++) {
        const auto [middle, turn] = all[from];
        const std::optional<V> under = Floor(ctx, middle, 0, 3);
        if (!under) continue;
        for (int i = 0; i < 16 && all.size() < kEnough; i++) {
            const float angle = float(i % 8) * 0.7853982f + (i < 8 ? 0.0f : 0.39f), away = i < 8 ? 1.5f : 2.8f;
            const V way{std::sin(angle), 0, std::cos(angle)}, at = middle + way * away;
            constexpr float kRoomFor = 0.5f;
            if (!free(at) || in_antenna(at) || Meets(ctx, middle, at + way * kRoomFor) || Meets(ctx, middle - kUp * 0.6f, at - kUp * 0.6f + way * kRoomFor)) continue;
            const std::optional<V> floor = Floor(ctx, at, 0, 2);
            if (!floor || std::fabs(floor->y - under->y) > 0.35f) continue;
            all.push_back({{at.x, floor->y + middle.y - under->y, at.z}, turn});
        }
    }
    for (size_t i : order)  // too narrow for them all there
        if (all.size() < kEnough && Length(g_starts[i] - base) < kNear && std::fabs(g_starts[i].y - base.y) < kSameFloor && free(g_starts[i]))
            all.push_back({g_starts[i], g_start_turns[i]});
    return all;
}

// A site's antenna stands clear of walls and crates: at the site, or at the nearest place round it that has room.
V ClearOf(X86Context& ctx, V site) {
    constexpr float kHalf = 1.0f, kFarthest = 5, kLow = 0.35f, kHigh = 1.5f, kSameFloor = 0.2f;
    auto clear = [&](V at) {
        for (int i = 0; i < 8; i++) {
            const float angle = float(i) * 0.7853982f;
            const V edge = at + V{std::sin(angle), 0, std::cos(angle)} * kHalf;
            for (float up : {kLow, kHigh})
                if (Meets(ctx, at + kUp * up, edge + kUp * up) || Meets(ctx, edge + kUp * up, at + kUp * up)) return false;
            const std::optional<V> floor = Floor(ctx, edge, 0, 1);
            if (!floor || std::fabs(floor->y - at.y) > kSameFloor) return false;
        }
        return true;
    };
    auto open = [&](V at) {  // and not shut in, as inside a big crate: its walls stop a ray from one side only
        constexpr float kWayOut = 3.5f;
        for (int i = 0; i < 16; i++) {
            const float angle = float(i) * 0.3926991f;
            const V from = at + kUp * kHigh, to = from + V{std::sin(angle), 0, std::cos(angle)} * kWayOut;
            if (!Meets(ctx, from, to) && !Meets(ctx, to, from)) return true;
        }
        return false;
    };
    const bool shut = !open(site);  // RetroWars has a bomb on a crate: the way out is through its wall
    if (clear(site) && !shut) return site;
    for (float away = 0.5f; away <= kFarthest; away += 0.5f)
        for (int i = 0; i < 16; i++) {
            const float angle = float(i) * 0.3926991f;
            const V to = site + V{std::sin(angle), 0, std::cos(angle)} * away;
            if (!shut && (Meets(ctx, site + kUp * kHigh, to + kUp * kHigh) || Meets(ctx, to + kUp * kHigh, site + kUp * kHigh))) continue;  // behind a wall
            const std::optional<V> floor = Floor(ctx, to, 0, 1);
            if (!floor || std::fabs(floor->y - site.y) > 2 * kSameFloor || !clear(*floor) || !open(*floor)) continue;
            LOGR("bomb: a site is moved %.1f m, clear of what stands there", away);
            return *floor;
        }
    LOGR("bomb: no clear place for a site at %.1f %.1f %.1f", site.x, site.y, site.z);
    return site;
}

void FindPlaces(X86Context& ctx) {
    if (b.places) return;
    if (g_starts.empty()) {
        for (uint32_t i = 0; i < kStartCount; i++) {
            const uint32_t start = kStarts + i * kStartSize;
            if (!G<uint16_t>(start + kStartUsed)) continue;
            g_starts.push_back(G<V>(start));
            g_start_turns.push_back(G<V>(start + kStartTurn));
        }
    }
    if (g_starts.empty()) return;
    const char* by = "its file";
    b.places = FromFile();
    if (!b.places) b.places = FromTable(), by = "the table";
    if (!b.places) b.places = FromStarts(ctx), by = "its starts";
    if (!b.places) return;
    for (V& site : b.places->site)
        if (const std::optional<V> floor = Floor(ctx, site)) site = ClearOf(ctx, *floor);
    g_bases = g_found_bases = {BaseOf(ctx, b.places->attack), BaseOf(ctx, b.places->defend)};
    g_next = {};
    const V a = b.places->site[0], s = b.places->site[1];
    LOGR("bomb: places by %s: %zu starts, %zu for the attackers, %zu for the defenders, A %.1f %.1f %.1f, B %.1f %.1f %.1f", by,
         g_starts.size(), g_bases[0].size(), g_bases[1].size(), a.x, a.y, a.z, s.x, s.y, s.z);
}

// ---- the dishes ----

// a mesh every match has, by its number, as the objects have it
uint32_t MeshOf(X86Context& ctx, uint32_t number) {
    constexpr uint32_t kMeshOf = 0x6B610;
    const X86Context before = ctx;
    const uint32_t mesh = kernel::CallGuest(ctx, kMeshOf, {number});
    ctx = before;
    return mesh;
}

// Each site has Demolition's antenna, a dish on a block of concrete. The blast leaves a wreck of it (bomb_props.cpp), or without that model
// leaves it leaning, sunk at one side.
enum SitePart { kAntenna, kSiteParts };
constexpr uint32_t kSiteMesh[kSiteParts] = {0x200064E};

// A radio post stands beside it (bomb_props.cpp), on two of its sides: turned by quarters so that it stands free, on the
// floor, and the other two sides, where the bomb is planted, are the open ones.
struct Stand {
    int turn = 0;  // quarters
    bool post = false;
};
std::array<Stand, 2> g_stands{};

// a place as the antenna and its post lie: x, z from its middle
V OfSite(int site, V at) {
    constexpr int kCos[] = {1, 0, -1, 0}, kSin[] = {0, 1, 0, -1};
    const float c = float(kCos[g_stands[size_t(site)].turn & 3]), s = float(kSin[g_stands[size_t(site)].turn & 3]);
    const V d = at - b.places->site[site];
    return {d.x * c - d.z * s, d.y, d.x * s + d.z * c};
}
V FromSite(int site, V in) {
    constexpr int kCos[] = {1, 0, -1, 0}, kSin[] = {0, 1, 0, -1};
    const float c = float(kCos[g_stands[size_t(site)].turn & 3]), s = float(kSin[g_stands[size_t(site)].turn & 3]);
    return b.places->site[site] + V{in.x * c + in.z * s, in.y, in.z * c - in.x * s};
}

void TurnStands(X86Context& ctx) {
    // the block's and the post's outside, and how far the open sides (-x and +z) are clear
    constexpr V kBlock[] = {{0.9f, 0, 0.9f}, {0.9f, 0, -0.9f}, {-0.9f, 0, -0.9f}, {-0.9f, 0, 0.9f}};
    constexpr V kPost[] = {{1.40f, 0, -0.95f}, {1.40f, 0, 0}, {1.20f, 0, 0.88f}, {-0.98f, 0, -1.35f}, {0, 0, -1.45f}, {0.85f, 0, -1.40f}, {1.15f, 0, -0.85f}};
    constexpr V kOpen[] = {{-2.6f, 0, 0}, {0, 0, 2.6f}, {-1.9f, 0, 1.9f}, {-2.4f, 0, -0.6f}, {0.6f, 0, 2.4f}};
    constexpr float kUneven = 0.14f, kHeight = 0.7f, kPerMetre = 1.5f, kMostShut = 2;
    constexpr int kWays = 8;
    g_stands = {};
    if (!game::RadioPostHere()) return;
    for (int site = 0; site < 2; site++) {
        V& middle = b.places->site[site];
        const V first = middle;
        V best = first;
        int turned = -1;
        float least = kMostShut + 0.5f;
        auto level = [&](const V& in) {
            const V at = FromSite(site, in);
            const std::optional<V> floor = Floor(ctx, at + kUp * 0.4f, 0, 1.2f);
            return !Meets(ctx, middle + kUp * kHeight, at + kUp * kHeight) && floor && std::fabs(floor->y - middle.y) < kUneven;
        };
        for (float away : {0.0f, 0.4f, 0.8f, 1.2f}) {  // a little to the side where it does not fit
            if (away * kPerMetre >= least) break;
            for (int way = 0; way < (away > 0 ? kWays : 1); way++) {
                const float a = float(way) * 6.2831853f / kWays;
                middle = first + V{std::sin(a), 0, std::cos(a)} * away;
                g_stands[size_t(site)].turn = 0;
                if (away > 0 && (Meets(ctx, first + kUp * kHeight, middle + kUp * kHeight) || !std::ranges::all_of(kBlock, level))) continue;
                for (int turn = 0; turn < 4; turn++) {
                    g_stands[size_t(site)].turn = turn;
                    if (!std::ranges::all_of(kPost, level)) continue;
                    float shut = away * kPerMetre;
                    for (const V& in : kOpen) shut += Meets(ctx, middle + kUp * kHeight, FromSite(site, in) + kUp * kHeight).has_value();
                    if (shut < least) least = shut, best = middle, turned = turn;
                }
            }
        }
        middle = best;
        g_stands[size_t(site)] = {(std::max)(turned, 0), turned >= 0};
        LOGR("bomb: the radio post at %c %s, turned %d, %.1f m aside, %.1f", "AB"[site], turned >= 0 ? "stands" : "has no room", turned,
             Across(best, first), least);
    }
}

void PlaceDishes(bool wrecked, int only = -1) {
    constexpr uint32_t kMatrix = 0x70, kRadius = 0x6C;
    constexpr float kPostRadius = 2.6f;
    for (int i = 0; i < 2; i++) {
        if (only >= 0 && i != only) continue;
        for (int part = 0; part < kSiteParts; part++) {
            const uint32_t object = b.dish[i][part];
            if (!object || !b.places) continue;
            const bool post = g_stands[size_t(i)].post, leans = !game::ShowSite(object, wrecked, post) && wrecked;
            const float lean = leans ? 0.42f : 0.0f;
            const V site = b.places->site[i], at = site + kUp * (leans ? -0.22f : 0.02f);
            const float c = std::cos(lean), s = std::sin(lean);
            const V x = FromSite(i, {1, 0, 0}) - site, z = FromSite(i, {0, 0, 1}) - site;
            const V rows[4] = {x, kUp * c + z * s, z * c - kUp * s, at};
            for (uint32_t row = 0; row < 4; row++) G<V>(object + kMatrix + row * 16) = rows[row];  // the words between are others'
            if (post) G<float>(object + kRadius) = (std::max)(G<float>(object + kRadius), kPostRadius);  // in view as long as that is
        }
    }
}

// The mesh has no light of its own, all its corners are black: lit from above here, and by the room's light.
void LightMesh(uint32_t mesh, float room) {
    constexpr uint32_t kPictures = 0, kMeshMagic = 0x0645584B, kNumber = 0x04, kCorners = 0x08, kFirst = 0x60, kCornerSize = 28, kNormal = 12, kColour = 16;
    constexpr uint32_t kMost = 0x8000;
    const uint32_t after = R32(mesh + kPictures);  // which come behind the mesh as the level's file has it
    uint32_t raw = after;
    while (raw && after - raw < kMost && !(R32(raw) == kMeshMagic && R32(raw + kNumber) == kSiteMesh[kAntenna])) raw -= 4;
    if (!raw || after - raw >= kMost) return LOGR("bomb: a site's mesh can't be lit");
    auto part = [](uint32_t bits, int low, int size) {
        const int32_t v = int32_t(bits << (32 - low - size)) >> (32 - size);
        return float(v) / float((1 << (size - 1)) - 1);
    };
    for (uint32_t i = 0, n = (std::min)(R32(raw + kCorners), 5000u); i < n; i++) {
        const uint32_t corner = raw + kFirst + i * kCornerSize, normal = R32(corner + kNormal);
        const float lit = 0.62f + 0.3f * part(normal, 11, 11) + 0.08f * part(normal, 0, 11);
        const uint32_t c = uint32_t(std::clamp(lit * room, 0.0f, 1.0f) * 255);
        W32(corner + kColour, 0xFF000000 | c * 0x010101);
    }
}

void MakeDishes(X86Context& ctx) {
    constexpr uint32_t kMake = 0xA1710;  // cdecl (matrix, properties, mesh)
    constexpr uint32_t kNoKind = 10;     // the game's end at 9: it has no rules for this one
    constexpr uint32_t kDrawing = 0xCC, kHidden = 0x10, kLight = 0xDC;
    if (b.dish[0][0] || !b.places) return;
    static const uint32_t scratch = mem::AllocSystem(0x80);
    const X86Context before = ctx;
    float light = 0;
    int lit = 0;
    uint32_t own = 0;  // both have the one mesh
    for (int i = 0; i < 2; i++) {
        for (int part = 0; part < kSiteParts; part++) {
            const uint32_t mesh = MeshOf(ctx, kSiteMesh[part]);
            if (!mesh) {
                LOGR("bomb: the level lacks mesh %X, a site's", kSiteMesh[part]);
                continue;
            }
            std::memset(&G<uint8_t>(scratch), 0, 0x80);
            for (int k = 0; k < 4; k++) G<float>(scratch + uint32_t(k) * 20) = 1;
            G<V>(scratch + 0x30) = b.places->site[i] + kUp * 0.05f;  // in the room over the floor
            W32(scratch + 0x40, kNoKind);
            const uint32_t object = b.dish[i][part] = kernel::CallGuest(ctx, kMake, {scratch, scratch + 0x40, mesh});
            if (object) W32(object + kDrawing, R32(object + kDrawing) & ~kHidden);  // the mesh itself says to hide
            ctx = before;
            if (!object) continue;
            uint32_t most = 0;  // of the light it was given, which this mesh's look leaves out
            for (uint32_t k = 0; k < 3; k++) most = (std::max)(most, uint32_t(G<uint8_t>(object + kLight + k)));
            light += float(most) / 255, lit++, own = mesh;
        }
    }
    if (lit) LightMesh(own, std::clamp(light / float(lit), 0.28f, 0.6f));
}

// The antennas and the posts are things without a collision of their own: whoever is moved here stops at them. The way out
// of them, with this much round it, is the nearest that is not in another of them.
V OutOfSites(V at, float round) {
    struct Box { float x0, x1, z0, z1; };
    constexpr Box kBoxes[] = {{-0.83f, 0.83f, -0.83f, 0.83f}, {0.83f, 1.38f, -0.94f, 0.87f}, {-0.97f, 1.10f, -1.43f, -0.83f}};
    constexpr float kOver = 2.6f, kUnder = 0.5f;
    if (!b.places || !b.dish[0][0]) return at;
    for (int site = 0; site < 2; site++) {
        const V in = OfSite(site, at);
        if (in.y < -kUnder || in.y > kOver) continue;
        const size_t boxes = g_stands[size_t(site)].post ? std::size(kBoxes) : 1;
        auto inside = [&](size_t i, float x, float z) {
            constexpr float kLittle = 0.001f;
            const Box& o = kBoxes[i];
            return x > o.x0 - round + kLittle && x < o.x1 + round - kLittle && z > o.z0 - round + kLittle && z < o.z1 + round - kLittle;
        };
        float least = 1e9f;
        V out = in;
        for (size_t i = 0; i < boxes; i++) {
            if (!inside(i, in.x, in.z)) continue;
            for (size_t k = 0; k < boxes; k++) {  // past the others' edges too, where two meet
                const Box& e = kBoxes[k];
                for (const V& to : {V{e.x0 - round, in.y, in.z}, V{e.x1 + round, in.y, in.z}, V{in.x, in.y, e.z0 - round}, V{in.x, in.y, e.z1 + round}}) {
                    const float far = std::hypot(to.x - in.x, to.z - in.z);
                    bool free = far < least;
                    for (size_t n = 0; free && n < boxes; n++) free = !inside(n, to.x, to.z);
                    if (free) least = far, out = to;
                }
            }
        }
        if (least < 1e9f) return FromSite(site, out);
    }
    return at;
}

void StopAtSites(X86Context& ctx) {
    constexpr float kBody = 0.34f;
    if (!b.places || !b.dish[0][0]) return;
    for (uint32_t slot = 0; slot < slots::kAll; slot++) {
        const uint32_t who = ObjectIn(slot);
        if (!who || game::LanPuppet(who) || !Alive(ctx, slot)) continue;
        const V at = At(who), out = OutOfSites(at, kBody);
        if (out.x != at.x || out.z != at.z) SetAt(who, out);
    }
}

// ---- the bomb ----

void Place(X86Context& ctx, V at, float turn, uint32_t pass, BombIs is) {
    constexpr float kRoundBomb = 0.2f;
    at = OutOfSites(at, kRoundBomb);
    const std::optional<V> floor = Floor(ctx, at, pass, 12);
    if (floor) {
        b.at = *floor;
    } else if (is == BombIs::Planted) {
        b.at = at - kUp * 0.95f;  // at the feet of who plants it
    } else if (b.places) {  // over nothing: back where its side starts
        b.at = b.places->attack - kUp * kStartHigh;
        LOGR("bomb: it fell out of the map, and is back at the attackers' base");
    }
    b.turn = turn;
    b.is = is;
    b.carrier = -1;
}

// Where one who stands there lays it: a little ahead, or aside where that is taken, but always on the floor they stand on
// with nothing between, or else at their feet. Half a step ahead may be over a ledge, behind a railing or in a crate.
V PlantSpot(X86Context& ctx, V at, float yaw, uint32_t pass) {
    constexpr float kAhead = 0.55f, kRoundBomb = 0.2f, kLow = 0.25f, kLevel = 0.3f, kDeep = 1.8f, kMoved = 0.35f;
    const std::optional<V> under = Floor(ctx, at, pass, kDeep);
    const V feet = under ? *under : at - kUp * 0.95f;
    for (const float aside : {0.0f, 0.7f, -0.7f, 1.4f, -1.4f}) {
        const V way{std::sin(yaw + aside), 0, std::cos(yaw + aside)}, wanted = at + way * kAhead, to = OutOfSites(wanted, kRoundBomb);
        const V on = V{to.x, 0, to.z} - V{at.x, 0, at.z};
        if (Across(wanted, to) > kMoved || Length(on) < 0.1f) continue;
        const V past = on + Unit(on) * kRoundBomb;
        const V low{at.x, feet.y + kLow, at.z};
        if (Meets(ctx, at, at + past, pass) || Meets(ctx, low, low + past, pass)) continue;
        const std::optional<V> floor = Floor(ctx, V{to.x, at.y, to.z}, pass, kDeep);
        if (floor && std::fabs(floor->y - feet.y) < kLevel) return *floor;
    }
    return feet;
}

// it falls with who dies
void Drop(X86Context& ctx) {
    if (b.is != BombIs::Carried || b.carrier < 0) return;
    const uint32_t who = ObjectIn(uint32_t(b.carrier));
    LOGR("bomb: slot %d dies with it", b.carrier);
    b.last_carrier = -1;
    b.drop_age = 0;
    Place(ctx, who ? At(who) : b.at, who ? G<float>(who + kYaw) : 0, who, BombIs::Dropped);
}

// pushed off from the chest, to come down some three steps ahead
void Throw(uint32_t slot, std::optional<V> from = {}) {
    constexpr float kAhead = 4.4f, kUpward = 1.4f;
    const uint32_t who = ObjectIn(slot);
    if (b.is != BombIs::Carried || b.carrier != int(slot) || !who) return;
    const float yaw = G<float>(who + kYaw);
    const V way{std::sin(yaw), 0, std::cos(yaw)};
    b.at = from ? *from : At(who) + kUp * 0.55f + way * 0.45f;
    b.flies = way * kAhead + kUp * kUpward;
    b.flying = true, b.flown = 0, b.thrower = who, b.turn = yaw + 3.1415927f;  // as it was held
    b.last_carrier = int(slot), b.drop_age = 0;
    b.is = BombIs::Dropped, b.carrier = -1;
    LOGR("bomb: slot %u throws it", slot);
}

void AskBotsAgain(X86Context& ctx);

void Fly(X86Context& ctx) {
    constexpr float kFalls = 11, kStop = 0.16f, kLongest = 4, kTurns = 2.2f;
    if (!b.flying) return;
    if (b.is != BombIs::Dropped) return void(b.flying = false);
    const float seconds = Step();
    b.flown += seconds;
    b.flies.y -= kFalls * seconds;
    V next = b.at + b.flies * seconds;
    if (const V along{b.flies.x, 0, b.flies.z}; Length(along) > 0.1f) {
        const V way = Unit(along);
        if (const std::optional<V> wall = Meets(ctx, b.at, V{next.x, b.at.y, next.z} + way * kStop, b.thrower)) {
            next.x = b.at.x, next.z = b.at.z;  // off it, slower
            b.flies.x *= -0.2f, b.flies.z *= -0.2f;
        }
    }
    b.turn += kTurns * seconds;
    const std::optional<V> under = b.flies.y < 0 ? Meets(ctx, b.at + kUp * 0.1f, next - kUp * 0.02f, b.thrower) : std::nullopt;
    if (!under && b.flown < kLongest) return void(b.at = next);
    if (under && b.flies.y < -2.2f) {  // one small bounce
        b.at = *under + kUp * 0.02f;
        b.flies = {b.flies.x * 0.35f, b.flies.y * -0.22f, b.flies.z * 0.35f};
        return;
    }
    b.flying = false;
    Place(ctx, (under ? *under : b.at) + kUp * 0.1f, b.turn, b.thrower, BombIs::Dropped);
    LOGR("bomb: it lies at %.1f %.1f %.1f, %.2f s after", b.at.x, b.at.y, b.at.z, b.flown);
    AskBotsAgain(ctx);
}

void AskBotsAgain(X86Context& ctx) {
    for (uint32_t slot = 0; slot < slots::kAll; slot++)
        if (IsBot(slot) && Alive(ctx, slot)) game::BotChooseAgain(ctx, ObjectIn(slot));
}

void GiveTo(uint32_t slot) {
    b.is = BombIs::Carried;
    b.carrier = int(slot);
    LOGR("bomb: slot %u has it", slot);
}

// what one standing there could do now
BombAct May(X86Context& ctx, uint32_t slot, bool bot) {
    if (!b.Goes() || !b.places || !Alive(ctx, slot)) return BombAct::None;
    const uint32_t who = ObjectIn(slot);
    const V at = At(who);
    if (Attacks(slot) && b.is == BombIs::Carried && b.carrier == int(slot)) {
        for (const V& site : b.places->site)
            if (Across(site, at) < kPlantReach && std::fabs(site.y + 0.6f - at.y) < 2) return BombAct::Plant;
    } else if (!Attacks(slot) && b.is == BombIs::Planted) {
        if (Across(b.at, at) < (!bot ? kDefuseReach : b.out_of_way ? kBotFarReach : kBotDefuseReach) && std::fabs(b.at.y + 0.6f - at.y) < 1.6f) return BombAct::Defuse;
    }
    return BombAct::None;
}

int SiteNear(V at) { return Length(b.places->site[0] - at) <= Length(b.places->site[1] - at) ? 0 : 1; }

int SecondsShown(float left) { return int((std::max)(left, 0.0f) + 0.5f); }  // to the nearest, as the match clock

// 007 on the bomb's screen as player 1 of this copy defuses it
void SeeOnTime(uint32_t slot, float left) {
    constexpr uint32_t kPlayerOne = 0x1F6654;
    if (SecondsShown(left) == 7 && ObjectIn(slot) && ObjectIn(slot) == R32(kPlayerOne)) game::Achieve("right_on_time");
}

BombEnd Finish(X86Context& ctx, uint32_t slot) {
    const uint32_t who = ObjectIn(slot);
    G<float>(slots::kScores + slot * slots::kSize + kScore) += 2;
    game::BombShopPays(slot, b.act == BombAct::Defuse ? game::kDefusePays : game::kPlantPays);
    b.actor = -1;
    if (b.act == BombAct::Defuse) {
        b.is = BombIs::Defused;
        LOGR("bomb: slot %u has defused it, %.1f s left", slot, b.left);
        SeeOnTime(slot, b.left);
        return BombEnd::Defused;
    }
    const V at = At(who);
    const float yaw = G<float>(who + kYaw);
    b.site = SiteNear(at);
    b.at = PlantSpot(ctx, at, yaw, who);
    b.turn = yaw, b.is = BombIs::Planted, b.carrier = -1;
    b.left = game::kBombFuse;
    b.out_of_way = false;
    b.beep = 0;
    LOGR("bomb: slot %u has planted it at %c, %.1f %.1f %.1f", slot, "AB"[b.site], b.at.x, b.at.y, b.at.z);
    AskBotsAgain(ctx);
    return BombEnd::None;
}

// who holds the key goes on with it, one at a time
BombEnd Work(X86Context& ctx, const std::array<bool, slots::kAll>& holds) {
    if (b.actor >= 0) {
        const uint32_t slot = uint32_t(b.actor);
        if (!holds[slot] || May(ctx, slot, IsBot(slot)) != b.act) b.actor = -1, b.act = BombAct::None, b.done = 0;
    }
    if (b.actor < 0) {
        for (uint32_t slot = 0; slot < slots::kAll && b.actor < 0; slot++) {
            const BombAct may = holds[slot] ? May(ctx, slot, IsBot(slot)) : BombAct::None;
            if (may != BombAct::None) b.actor = int(slot), b.act = may, b.done = 0, b.quick = b.kit[slot];
        }
        if (b.actor >= 0) LOGR("bomb: slot %d begins to %s", b.actor, b.act == BombAct::Plant ? "plant" : "defuse");
    }
    if (b.actor < 0) return BombEnd::None;
    b.done += Step();
    if (b.done < Takes()) return BombEnd::None;
    const BombEnd end = Finish(ctx, uint32_t(b.actor));
    b.act = BombAct::None;
    b.done = 0;
    return end;
}

void Burst(X86Context& ctx, V at, float radius, float damage) {
    // cdecl (what, place, facing, scale, radius, kind, damage, red, green, blue, by, surface), as a grenade that is shot
    constexpr uint32_t kBurst = 0x690A0, kFacing = 0x29D71C, kKind = 0x6000052;
    static const uint32_t place = mem::AllocSystem(16);
    const uint32_t what = b.dish[b.site][0] ? b.dish[b.site][0] : ObjectIn(0);
    if (!what) return;
    G<V>(place) = at;
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kBurst, {what, place, kFacing, Bits(radius), Bits(radius), kKind, Bits(damage), 0xFF, 0xFF, 0x64, 0, 0});
    ctx = before;
}

// it goes off: one great burst, others round it after
void Blast(X86Context& ctx) {
    constexpr int kBursts = 7;
    if (b.is != BombIs::Exploded || b.bursts >= kBursts) return;
    b.blast_age += Step();
    while (b.bursts < kBursts && b.blast_age >= float(b.bursts) * 0.13f) {
        if (!b.bursts) {
            Burst(ctx, b.at + kUp * 0.5f, kBlast, kBlastDamage);
            PlaceDishes(true, b.site);
        } else {
            std::uniform_real_distribution<float> away(-3.5f, 3.5f), up(0.6f, 3);
            Burst(ctx, b.at + V{away(g_random), up(g_random), away(g_random)}, 6, 60);
        }
        b.bursts++;
    }
}

// ---- computer players ----

constexpr int kFirstPost = 3;  // of what a computer player can be after
constexpr float kAtPost = 1.1f, kOffPost = 2.2f;  // metres

void FindPosts(X86Context& ctx) {
    if (!b.places || std::exchange(g_posts_found, true)) return;
    constexpr float kEyes = 1.5f, kBody = 1.0f, kSee = 30, kApart = 3;
    constexpr int kWays = 16;
    auto way = [](int i) { const float a = float(i) * 6.2831853f / kWays; return V{std::sin(a), 0, std::cos(a)}; };
    for (int site = 0; site < 2; site++) {
        const V middle = b.places->site[site];
        struct Found { Post post; float worth; };
        std::vector<Found> found;
        for (float away : {3.5f, 5.0f, 6.5f, 8.0f, 10.0f, 12.0f}) {
            for (int i = 0; i < kWays; i++) {
                const V over = middle + way(i) * away + kUp * 1.8f;
                const std::optional<V> floor = Floor(ctx, over, 0, 4.5f);
                if (!floor) continue;
                const V at = *floor, eyes = at + kUp * kEyes;
                if (Meets(ctx, eyes, middle + kUp * kBody)) continue;
                int behind = 0;
                bool room = true;
                for (int k = 0; k < kWays; k += 2) {
                    const std::optional<V> wall = Meets(ctx, at + kUp * kBody, at + kUp * kBody + way(k) * 2.2f);
                    if (!wall) continue;
                    behind++;
                    room = room && Across(*wall, at) > 0.45f;
                }
                if (!room) continue;
                const V to = Unit(b.places->attack - at);
                float best[2] = {}, look[2] = {};
                for (int k = 0; k < kWays; k++) {
                    const V d = way(k);
                    const std::optional<V> end = Meets(ctx, eyes, eyes + d * kSee);
                    const float far = (end ? Across(*end, eyes) : kSee) * (1 + 0.6f * (d.x * to.x + d.z * to.z));
                    const float angle = std::atan2(d.x, d.z);
                    if (far > best[0]) {
                        if (std::cos(angle - look[0]) < 0.75f) best[1] = best[0], look[1] = look[0];
                        best[0] = far, look[0] = angle;
                    } else if (far > best[1] && std::cos(angle - look[0]) < 0.75f) {
                        best[1] = far, look[1] = angle;
                    }
                }
                if (best[1] < best[0] * 0.35f) look[1] = look[0];
                found.push_back({{at, {look[0], look[1]}}, float((std::min)(behind, 4)) + best[0] / 15 + (away > 4 && away < 11 ? 1.0f : 0.0f)});
            }
        }
        std::ranges::stable_sort(found, std::greater{}, &Found::worth);
        for (const Found& f : found)
            if (g_posts[site].size() < size_t(kPostsEach) &&
                std::ranges::none_of(g_posts[site], [&](const Post& p) { return Length(p.at - f.post.at) < kApart; }))
                g_posts[site].push_back(f.post);
        LOGR("bomb: %zu places to keep watch over %c from, of %zu", g_posts[site].size(), "AB"[site], found.size());
    }
}

const Post* PostOf(int number) {  // of a computer player's, 0 for none
    if (number <= 0) return nullptr;
    const auto& posts = g_posts[size_t(number - 1) / kPostsEach];
    const size_t which = size_t(number - 1) % kPostsEach;
    return which < posts.size() ? &posts[which] : nullptr;
}

// the site a computer player keeps watch over, -1 for none
int Watches(uint32_t slot) {
    if (!b.places || b.phase != 1) return -1;
    if (b.is == BombIs::Planted) return Attacks(slot) ? b.site : -1;
    if (Attacks(slot)) return b.is == BombIs::Carried && b.carrier == int(slot) ? -1 : slot % 4 == 3 ? 1 - b.target : b.target;
    return int((slot + uint32_t(b.round)) % 2);
}

// whether it can get to the post: somebody can, and it has not itself found that it can't
bool Reaches(uint32_t slot, int number) {
    const Post* post = PostOf(number);
    return post && post->usable && b.no_way[slot] != kFirstPost + number - 1;
}

void TakePost(X86Context& ctx, uint32_t slot, int site) {
    std::vector<int> open;
    for (int i = 0; i < int(g_posts[site].size()); i++) {
        const int number = site * kPostsEach + i + 1;
        if (!Reaches(slot, number) || number == b.post[slot]) continue;
        bool taken = false;
        for (uint32_t other = 0; other < slots::kAll; other++)
            taken = taken || (other != slot && b.post[other] == number && Alive(ctx, other) && TeamOf(other) == TeamOf(slot));
        if (!taken) open.push_back(number);
    }
    if (!open.empty()) b.post[slot] = open[g_random() % open.size()];
    else if (b.post[slot] && (size_t(b.post[slot] - 1) / kPostsEach != size_t(site) || !Reaches(slot, b.post[slot]))) b.post[slot] = 0;
    b.post_for[slot] = std::uniform_real_distribution<float>(25, 45)(g_random);
    b.stands[slot] = false;
}

// Each goes to its post, stands there and looks now one way, now the other, until it sees somebody, whom it fights as
// always. A while later it takes another post.
void KeepWatch(X86Context& ctx) {
    constexpr float kTurn = 2.5f;  // radians a second
    for (uint32_t slot = 0; slot < slots::kAll; slot++) {
        if (!IsBot(slot) || !Alive(ctx, slot)) continue;
        const uint32_t who = ObjectIn(slot);
        const int site = Watches(slot);
        if (site < 0 || g_posts[size_t(site)].empty()) {
            if (std::exchange(b.post[slot], 0)) b.stands[slot] = false, game::BotChooseAgain(ctx, who);
            continue;
        }
        const bool sees = game::BotSeesEnemy(who);
        b.post_for[slot] -= Step();
        const Post* post = PostOf(b.post[slot]);
        if (!post || size_t(b.post[slot] - 1) / kPostsEach != size_t(site) || (b.post_for[slot] <= 0 && !sees) || !Reaches(slot, b.post[slot])) {
            if (!post && b.post_for[slot] > 0) continue;  // none was free
            TakePost(ctx, slot, site);
            if (!b.post[slot]) b.post_for[slot] = 5;
            post = PostOf(b.post[slot]);
            game::BotChooseAgain(ctx, who);
        }
        if (!post) continue;
        const float far = Across(post->at, At(who));
        const bool near = far < (b.stands[slot] ? kOffPost : kAtPost) && std::fabs(At(who).y - post->at.y) < 2.2f;
        b.asked_for[slot] -= Step();
        if (near != b.stands[slot] && !sees && b.asked_for[slot] <= 0) {
            b.stands[slot] = near;
            b.asked_for[slot] = 1;
            game::BotChooseAgain(ctx, who);
        }
        if (!b.stands[slot] || sees) continue;
        if ((b.look_for[slot] -= Step()) <= 0) {
            b.look_for[slot] = std::uniform_real_distribution<float>(2.5f, 6)(g_random);
            b.looks_second[slot] = !b.looks_second[slot];
        }
        float& yaw = G<float>(who + kYaw);
        const float turn = std::remainder(post->look[b.looks_second[slot]] - yaw, 6.2831853f), most = kTurn * Step();
        yaw += std::clamp(turn, -most, most);
    }
}

// what each is after: 0 and 1 the sites, 2 the bomb, then the posts, -1 nothing of the mode's
int BotGoal(X86Context& ctx, uint32_t slot) {
    if (!b.places || b.phase != 1) return -1;
    if (b.is == BombIs::Planted && !Attacks(slot)) return 2;
    if (Attacks(slot)) {
        if (b.is == BombIs::Carried && b.carrier == int(slot)) return b.target;
        if (b.is == BombIs::Dropped) {
            int nearest = -1;
            float far = 1e9f;
            for (uint32_t other = 0; other < slots::kAll; other++) {
                if (!IsBot(other) || !Attacks(other) || !Alive(ctx, other)) continue;
                if (const float to = Length(At(ObjectIn(other)) - b.at); to < far) far = to, nearest = int(other);
            }
            if (nearest == int(slot)) return 2;
        }
    }
    if (b.stands[slot]) return -1;
    return b.post[slot] ? kFirstPost + b.post[slot] - 1 : Watches(slot);
}

bool g_records_old = true;  // of another level

constexpr int kGoals = kFirstPost + 2 * kPostsEach;

// each as the game's own uplink dishes are written down (0x2633D8): the object, its place, its room and the way there
constexpr uint32_t kWayCount = 0x2C, kWays = 0x30, kNoWay = 0xFF;  // how far it is from each part of its ground
int PartsWithWay(uint32_t record) {
    const uint32_t ways = R32(record + kWays), count = R32(record + kWayCount);
    return ways ? int(std::count_if(&G<uint8_t>(ways), &G<uint8_t>(ways) + count, [](uint8_t way) { return way != kNoWay; })) : 0;
}

uint32_t RecordOf(X86Context& ctx, int goal) {
    constexpr uint32_t kFill = 0xA1560, kRecordSize = 0x44, kObjectSize = 0x100;  // eax the object, ecx the record
    static const uint32_t all = mem::AllocSystem(kGoals * (kRecordSize + kObjectSize));
    static V filled[kGoals];
    const uint32_t record = all + uint32_t(goal) * (kRecordSize + kObjectSize), object = record + kRecordSize;
    const Post* post = goal >= kFirstPost ? PostOf(goal - kFirstPost + 1) : nullptr;
    const V at = goal < 2 ? b.places->site[goal] : post ? post->at : b.at;
    if (std::exchange(g_records_old, false)) std::memset(&G<uint8_t>(all), 0, kGoals * (kRecordSize + kObjectSize));
    if (R32(record) && Length(filled[goal] - at) < 0.2f) return record;
    filled[goal] = at;
    // Where the level has no ground marked for them, as behind some crates, or only a patch cut off from the rest, as
    // behind some desks, they go to the nearest that most of the level has a way to.
    constexpr uint32_t kGround = 0x28, kWaysMade = 0x279251, kMakeWays = 0x49D70;
    const V middle = at + kUp * 0.3f;
    auto fill = [&](V to) {
        std::memset(&G<uint8_t>(record), 0, kRecordSize + kObjectSize);
        G<V>(object + kPosition) = G<V>(object + kMiddle) = to;
        W32(object + kRoom, RoomAt(ctx, to));
        G<uint16_t>(object + kState) = 2;  // nobody's
        G<uint8_t>(object + kType) = 0x35;
        const X86Context before = ctx;
        ctx.eax = object;
        ctx.ecx = record;
        kernel::CallGuest(ctx, kFill, {0});
        // once a match goes on the game no longer works out the ways to it, unasked
        if (R32(record + kGround) && !G<uint8_t>(kWaysMade)) kernel::CallGuest(ctx, kMakeWays, {record + 0x14, 0});
        ctx = before;
        return PartsWithWay(record);
    };
    if (post) {
        const int most = (std::max)(PartsWithWay(RecordOf(ctx, 0)), PartsWithWay(RecordOf(ctx, 1)));
        if (const int parts = fill(middle); parts && parts * 2 >= most) return record;
    } else {
        int best = 0;
        V best_at{};
        float best_away = 0;
        for (int i = 0; i <= 32; i++) {
            const float away = i ? 0.8f * float((i + 7) / 8) : 0, angle = float(i) * 0.7853982f;
            const V to = middle + V{std::sin(angle), 0, std::cos(angle)} * away;
            if (i && Meets(ctx, middle + kUp * 0.4f, to + kUp * 0.4f)) continue;
            const int parts = fill(to);
            if (parts > best * 2) best = parts, best_at = to, best_away = away;  // a little more is not worth going farther
            if (parts * 2 >= int(R32(record + kWayCount)) && parts) break;
        }
        if (best) {
            constexpr float kNearEnough = 2;  // from where kBotDefuseReach still does
            fill(best_at);
            if (goal == 2 && b.is == BombIs::Planted && best_away > kNearEnough) b.out_of_way = true;
            if (best_away > 0) LOGR("bomb: the way to %d ends %.1f m from it, from %d of %u parts", goal, best_away, best, R32(record + kWayCount));
            return record;
        }
    }
    LOGR("bomb: no way to %d", goal);
    if (post) g_posts[size_t(goal - kFirstPost) / kPostsEach][size_t(goal - kFirstPost) % kPostsEach].usable = false;
    return record;
}

uint32_t g_goal_record = 0;  // while a computer player chooses

void DriveBots(X86Context& ctx, std::array<bool, slots::kAll>& holds) {
    for (uint32_t slot = 0; slot < slots::kAll; slot++) {
        if (!IsBot(slot) || !Alive(ctx, slot)) continue;
        const uint32_t who = ObjectIn(slot);
        const BombAct may = May(ctx, slot, true);
        bool works = may != BombAct::None && !game::BotSeesEnemy(who);
        // once near the bomb with little time it goes on whoever is there
        if (may == BombAct::Defuse && b.actor == int(slot) && b.left < Takes() + 4) works = true;
        if (may == BombAct::Defuse && b.actor >= 0 && b.actor != int(slot)) works = false;
        if (may == BombAct::Plant && works) {  // on to the site itself first, if it still gets nearer
            const float far = Across(b.places->site[SiteNear(At(who))], At(who));
            b.guard[slot] += Step();
            works = far < 2 || b.guard[slot] > 2.5f || b.actor == int(slot);
        } else if (may != BombAct::Plant) {
            b.guard[slot] = 0;
        }
        holds[slot] = works;
        if (!works) {
            b.has_held[slot] = false;
            continue;
        }
        if (!std::exchange(b.has_held[slot], true)) b.held[slot] = At(who);
        SetAt(who, b.held[slot]);
        if (may != BombAct::Defuse) continue;
        constexpr float kTurn = 0.09f;  // radians a step, round to the bomb
        const V to = b.at - At(who);
        if (to.x * to.x + to.z * to.z < 0.04f) continue;
        float& yaw = G<float>(who + kYaw);
        yaw += std::clamp(std::remainder(std::atan2(to.x, to.z) - yaw, 6.2831853f), -kTurn, kTurn);
    }
}

// ---- a guest's wishes, the host's to grant ----

void Ask(uint32_t player, uint8_t wish) {
    lan::Event event{};
    event.kind = lan::Kind::Bomb;
    event.victim_peer = event.victim_local = lan::kNobody;
    event.by_peer = lan::Me();
    event.by_local = uint8_t(player);
    const uint32_t match = lan::LastMatch().number;
    std::memcpy(event.data, &match, sizeof match);
    event.data[4] = uint8_t(b.round);
    event.data[5] = wish;
    lan::Send(event);
}

// ---- what people press and see ----

std::string Words(std::string_view english) { return game::GameText(english); }

bool PadHolds(uint32_t p, std::string_view id) {
    constexpr uint32_t kBlockPort = 0x142;
    const uint8_t port = G<uint8_t>(kActions + p * kPlayerBlock + kBlockPort);
    const int pad = port < game::kPlayers ? game::Opt().players[port].pad : -1;
    return pad >= 0 && input::PadHeld(id, game::ControllerPad(pad));
}

struct Hands {
    bool holds = false, drops = false;
};
// their action key and the one that drops what is in hand, held for a moment on a pad; while they work at the bomb
// nothing else but looking about
Hands TakeKeys(uint32_t p, BombAct may) {
    constexpr uint32_t kFire = 9;
    constexpr float kHeld = 0.25f;
    Hands h;
    const bool keyboard = int(p) == input::KeyboardPlayer();
    const uint32_t block = kActions + p * kPlayerBlock;
    auto value = [&](uint32_t v) -> float& { return G<float>(block + v * 4); };
    const bool drop_pad = PadHolds(p, "change_loadout");
    b.drop_presses[p] = drop_pad ? b.drop_presses[p] + Step() : 0;
    const bool drop = (keyboard && input::Held("drop_bomb")) || b.drop_presses[p] >= kHeld;
    h.drops = drop && !b.drop_held[p];
    b.drop_held[p] = drop;
    if (drop_pad) value(13) = 0;  // BACK's vision modes
    if (may == BombAct::None) return h;
    h.holds = (keyboard && input::Held("action")) || (value(kAction) > 0.5f && !(keyboard && input::Held("reload")));
    if (b.hand[p].out && may == BombAct::Plant) h.holds |= value(kFire) > 0.5f || (keyboard && input::Held("fire"));
    return h;
}

bomb_ui::Rect ViewOf(uint32_t p) {
    const uint32_t view = R32(kViews + p * 4);
    if (!view) return {};
    return {G<float>(view + kViewLeft) / 640, G<float>(view + kViewTop) / 480, G<float>(view + kViewRight) / 640,
            G<float>(view + kViewBottom) / 480};
}

// where the hands let go of it (bomb_hands.cpp), short of a wall
std::optional<V> FromHands(X86Context& ctx, uint32_t p, uint32_t who) {
    constexpr uint32_t kUpRow = 0x10, kAheadRow = 0x20, kAtRow = 0x30;
    constexpr float kAhead = 0.56f, kDown = 0.055f + 0.0425f, kShort = 0.16f;
    const uint32_t view = R32(kViews + p * 4);
    if (!view) return {};
    const uint32_t m = view + kViewWorld;
    const V eyes = G<V>(m + kAtRow), ahead = G<V>(m + kAheadRow), up = G<V>(m + kUpRow);
    const V at = eyes + ahead * kAhead - up * kDown;
    if (const std::optional<V> wall = Meets(ctx, eyes, at + ahead * kShort, who)) return *wall - ahead * kShort;
    return at;
}

// a player here has the bomb in hand: out of the wheel, or on its way out of their hands
constexpr float kLowers = 0.18f;  // seconds until the weapon before it is down (bomb_props.cpp)
void HandFrame(X86Context& ctx, uint32_t p, bool carries, bool throws) {
    constexpr uint32_t kHandWeapon = 0xB8, kWanted = 0x53;
    Bomb::InHand& h = b.hand[p];
    const uint32_t who = ObjectIn(p), hand = who ? R32(who + kHandWeapon) : 0;
    if (!Alive(ctx, p) || !hand || (!carries && !h.throws)) return void(h = {});
    if (throws && !h.throws) h.throws = true, h.thrown = false, h.at = game::kThrowRaises;
    if (h.throws) {
        h.at += Step();
        if (h.at >= game::kThrowLetsGo && !std::exchange(h.thrown, true)) {
            if (b.guest) Ask(p, 3);
            else Throw(p, FromHands(ctx, p, who));
        }
        if (h.at >= game::kThrowTakes) h = {};
        return;
    }
    if (!h.out) return;
    const float was = std::exchange(h.up, h.up + Step());
    if (was < kLowers && h.up >= kLowers) game::PlayTakenOut(ctx, who + kPosition);
    if (G<uint8_t>(hand + kWanted) != h.weapon) h.out = false;  // another weapon by its button
}

// a place as the camera over the map sees it: across and up, 1 the edge of a square view
bomb_ui::Label LabelAt(V place, std::string text, bool site) {
    const game::Overview& c = b.places->camera;
    const V at = Of(c.at), ahead = Unit(Of(c.to) - at), right = Unit(Cross(kUp, ahead)), up = Cross(ahead, right);
    const V to = place - at;
    const float deep = Dot(to, ahead), half = std::tan(c.angle / 2 / 57.29578f);
    bomb_ui::Label label;
    label.text = std::move(text);
    label.site = site;
    label.seen = site || deep > 0.3f;
    if (deep > 0.3f) label.x = Dot(to, right) / deep / half, label.y = Dot(to, up) / deep / half;
    else label.x = Dot(to, right) * 10, label.y = -100;  // behind: at the lower edge
    return label;
}

void Show(X86Context& ctx, const std::array<BombAct, slots::kPeople>& may) {
    bomb_ui::Shown shown;
    const uint32_t people = (std::min)(R32(kHumans), slots::kPeople);
    for (uint32_t p = 0; p < people; p++) {
        if (!ObjectIn(p)) continue;
        bomb_ui::View v;
        v.rect = ViewOf(p);
        if (!(v.rect.right > v.rect.left && v.rect.bottom > v.rect.top)) continue;
        const bool attacks = Attacks(p), keyboard = int(p) == input::KeyboardPlayer() && input::KeyboardActive();
        v.pad = !keyboard;
        if (b.phase == 0 && b.places) {
            char line[80];
            std::snprintf(line, sizeof line, Words("Round %d of %d").c_str(), b.round, b.rounds);
            v.choosing = true, v.shop = game::BombShopOpen(p);
            if (b.rounds > 1 && b.round == b.rounds / 2 + 1) v.news = Words("Half-time. The sides change");
            v.title = line;
            v.role = (attacks ? "Phoenix: " : "MI6: ") + Words(attacks ? "Attack A or B" : "Defend A and B");
            if (game::BombShopOffered(p)) v.open_key = keyboard ? input::FirstKey("loadout") : input::PadButtonOf("change_loadout");
            v.open_text = Words("Open your loadout");
            v.attacks = attacks;
            v.share = game::BombChoosingShare();
            v.seconds = int(std::ceil((std::max)(b.left, 0.0f)));
            v.wins = b.wins[TeamOf(p) & 1], v.losses = b.wins[~TeamOf(p) & 1];
            v.labels = {LabelAt(b.places->site[0] + kUp * 1.5f, "A", true), LabelAt(b.places->site[1] + kUp * 1.5f, "B", true),
                        LabelAt(attacks ? b.places->attack : b.places->defend, Words("You start here"), false)};
            if (b.carrier == int(p)) v.note = Words("You carry the bomb");
        } else if (b.phase >= 1 && Alive(ctx, p)) {
            const BombAct act = b.actor == int(p) ? b.act : BombAct::None;
            const std::string key = keyboard ? input::FirstKey("action") : input::PadButtonOf("reload_action");
            if (act != BombAct::None) {
                v.part = std::clamp(b.done / Takes(), 0.0f, 1.0f);
                v.prompt = Words(act == BombAct::Plant ? "Planting the bomb" : "Defusing the bomb");
            } else if (b.actor >= 0 && b.act == may[p]) {  // someone else is at it
            } else if (may[p] != BombAct::None) {
                v.key = key;
                v.prompt = Words(may[p] == BombAct::Plant ? "Hold to plant the bomb" : "Hold to defuse the bomb");
            } else if (std::string gun = game::BombGunPrompt(p); !gun.empty()) {
                v.key = key;
                v.prompt = std::move(gun);
            }
            v.carries = b.Goes() && b.carrier == int(p) && b.is == BombIs::Carried;
            if (b.Goes() && b.places && v.part < 0) {
                const V at = At(ObjectIn(p));
                for (int s = 0; s < 2; s++)
                    if (Across(b.places->site[s], at) < 9 && std::fabs(b.places->site[s].y - at.y) < 4) v.site = "AB"[s];
            }
        }
        v.paid = game::BombShopPaid(p);
        shown.views.push_back(std::move(v));
    }
    bomb_ui::Show(std::move(shown));
}

void ShowProps(X86Context& ctx) {
    game::BombPlace place;
    const bool lies = b.is == BombIs::Dropped || b.is == BombIs::Planted;  // who defuses it pockets it
    if (lies) place.at = {b.at.x, b.at.y, b.at.z}, place.turn = b.turn;
    if (lies && b.flying) {  // from its tilt in the hands to level
        constexpr float kLevels = 0.35f, kTilt = 0.445f;  // seconds; of 24 degrees
        const V way{b.flies.x, 0, b.flies.z}, up = kUp - Unit(way) * (kTilt * std::clamp(1 - b.flown / kLevels, 0.0f, 1.0f));
        if (Length(way) > 0.1f) place.up = {up.x, up.y, up.z};
    }
    // dropped, and still for a second: it begins to glow
    static V still_at;
    static float still = 0;
    still = b.is == BombIs::Dropped && still_at.x == b.at.x && still_at.y == b.at.y && still_at.z == b.at.z ? still + Step() : 0;
    still_at = b.at;
    place.glows = std::clamp(still - 1, 0.0f, 1.0f);
    game::ShowBomb(ctx, lies ? &place : nullptr);
    game::CarryBomb(b.is == BombIs::Carried ? b.carrier : -1);
    char text[8] = "-----";
    int lights = 0;
    bool lamp = false;
    if (b.is == BombIs::Planted) {  // the lights are the time left, and the lamp flashes as it beeps
        constexpr float kFlash = 0.14f;
        lights = int(std::ceil((std::max)(b.left, 0.0f) / game::kBombFuse * float(game::kBombLights)));
        lamp = b.beep > 0 && b.beeps - b.beep < (std::min)(kFlash, b.beeps / 2);
    }
    if (b.is == BombIs::Planted || b.is == BombIs::Defused) {
        const int left = SecondsShown(b.left);
        std::snprintf(text, sizeof text, "%02d:%02d", left / 60 % 100, left % 60);
    }
    game::SetBombScreen(text, lights, lamp);
    for (uint32_t slot = 0; slot < slots::kAll; slot++) {
        static std::array<bool, slots::kAll> acted{};
        const bool acts = b.actor == int(slot) && b.act != BombAct::None && b.Goes();
        const Bomb::InHand none, &hand = slot < slots::kPeople && b.Goes() ? b.hand[slot] : none;
        if (acts) game::SetBombAct(int(slot), b.act, std::clamp(b.done / Takes(), 0.0f, 1.0f), b.quick);
        else if (hand.throws) game::SetBombAct(int(slot), BombAct::Throw, (std::min)(hand.at / game::kThrowTakes, 1.0f));
        else if (hand.out) game::SetBombAct(int(slot), BombAct::Hold, std::clamp((hand.up - kLowers) / game::kHoldTakes, 0.0f, 1.0f));
        else if (acted[slot]) game::SetBombAct(int(slot), BombAct::None, 0);
        acted[slot] = acts || hand.throws || hand.out;
    }
}

// the keys pressed and the wires cut, as the hands do (bomb_hands.cpp)
void WorkSounds(X86Context& ctx) {
    static constexpr float kKeys[] = {0.86f, 1.11f, 1.38f, 1.63f, 1.88f, 2.20f};
    static float heard = 0;
    const bool kit = b.act == BombAct::Defuse && b.quick;
    const float now = b.actor >= 0 && b.act != BombAct::None && b.Goes() ? b.done : 0;
    const float before = std::exchange(heard, now);
    if (now <= before) return;
    const uint32_t who = ObjectIn(uint32_t(b.actor));
    const auto passed = [&](float at) { return before < at && at <= now; };
    if (!who || !(b.act == BombAct::Plant ? std::ranges::any_of(kKeys, passed) : kit ? std::ranges::any_of(game::kClipAt, passed) || std::ranges::any_of(game::kFoundAt, passed) : std::ranges::any_of(game::kWireCutAt, passed))) return;
    game::PlayBombSound(ctx, b.act == BombAct::Plant || kit ? game::BombSound::Key : game::BombSound::Cut, who + kPosition);
}

void Beep(X86Context& ctx) {
    if (b.is != BombIs::Planted) return;
    b.beep -= Step();
    if (b.beep > 0 || b.left <= 0.05f) return;
    b.beep = b.beeps = std::clamp(b.left / game::kBombFuse, 0.12f, 1.0f);
    static const uint32_t place = mem::AllocSystem(16);
    G<V>(place) = b.at + kUp * 0.2f;
    game::PlayBombSound(ctx, game::BombSound::Beep, place);
}

// while the others choose: nobody moves, sees or is hurt
void HoldStill(X86Context& ctx) {
    for (uint32_t slot = 0; slot < slots::kAll; slot++) {
        if (!Alive(ctx, slot)) continue;
        const uint32_t who = ObjectIn(slot);
        if (game::LanPuppet(who)) continue;
        const uint32_t own = R32(who + kOwn);
        float& health = G<float>(own + (G<uint8_t>(who + kType) == kPlayer ? kPlayerHealth : kBotHealth));
        if (health > b.health[slot]) b.health[slot] = health;
        health = b.health[slot];
        if (!IsBot(slot)) continue;
        if (!std::exchange(b.has_held[slot], true)) b.held[slot] = At(who);
        // It may come down to the floor: kept over it, it would fall as if from the sky once the round begins.
        SetAt(who, {b.held[slot].x, At(who).y, b.held[slot].z});
        W32(own + kBotTarget, 0);
    }
}

// for those who have bought it, or what is left of it from the round before; a computer player's health is whole again
void GiveArmour(X86Context& ctx) {
    if (b.phase != 0) return;
    for (uint32_t slot = 0; slot < slots::kAll; slot++) {
        if (!Alive(ctx, slot)) continue;
        const uint32_t who = ObjectIn(slot), own = R32(who + kOwn);
        if (game::LanPuppet(who)) continue;
        if (G<uint8_t>(who + kType) == kPlayer) {
            G<float>(own + kPlayerArmour) = game::BombArmour(slot);
            continue;
        }
        if (std::exchange(b.armoured[slot], true)) continue;
        if (b.round < 2) g_full[slot] = (std::max)(g_full[slot], G<float>(own + kBotHealth));
        b.health[slot] = G<float>(own + kBotHealth) = (std::max)(g_full[slot], 1.0f) * (1 + kBotArmour * game::BombArmour(slot) / game::kBombArmour);
    }
}

}  // namespace

bool game::BombAttacks(uint32_t team) { return team == 0; }  // Phoenix always
bool game::BombSwapped() { return g_swapped; }

float game::BombBotArmour(uint32_t slot) {
    const uint32_t who = ObjectIn(slot), own = who ? R32(who + kOwn) : 0;
    if (!own || !(g_full[slot] > 0)) return 0;
    return std::clamp((G<float>(own + kBotHealth) / g_full[slot] - 1) / kBotArmour, 0.0f, 1.0f) * kBombArmour;
}

// Phoenix always attacks and MI6 defends. Who begins as which is drawn, whatever team they chose; after half of the
// rounds everyone goes over to the other team, and takes the rounds won along.
static void SwapTeams() {
    if (g_swapped) {
        game::BombTeamsBack();
        g_ended_swapped = false;  // at half time: the match goes on
    } else {
        g_swapped = true;
        for (uint32_t slot = 0; slot < slots::kAll; slot++) {
            uint32_t& team = G<uint32_t>(slots::kTeams + slot * slots::kSize);
            g_own_teams[slot] = uint8_t(team & 1);
            team = !g_own_teams[slot];
        }
    }
    std::swap(b.wins[0], b.wins[1]);
    if (b.winner) b.winner = 3 - b.winner;
    LOGR("bomb: the players change teams, Phoenix has %d and MI6 %d", b.wins[0], b.wins[1]);
}

// for the next match, as the menus are back or as it starts again
void game::BombTeamsBack() {
    if (!std::exchange(g_swapped, false)) return;
    g_ended_swapped = true;
    for (uint32_t slot = 0; slot < slots::kAll; slot++) W32(slots::kTeams + slot * slots::kSize, g_own_teams[slot]);
    LOGR("bomb: everyone is back on their own team");
}

bool game::BombEndedSwapped() { return g_ended_swapped; }

void game::ReadyBombMatch() {
    BombTeamsBack();
    g_ended_swapped = false;
    g_other_first = g_random() & 1;
    b = {};
    g_starts.clear();
    g_start_turns.clear();
    g_bases = g_found_bases = {};
    g_posts = {};
    g_full = {};
    g_posts_found = false;
    g_first_view.reset();
    g_waiting = false;
    g_ready = true;
    g_records_old = true;
    ReadyBombProps();
}

void game::ForgetBombMatch() {
    if (!std::exchange(g_ready, false)) return;
    g_waiting = false;
    SetOverview(nullptr);
    bomb_ui::Hide();
    ForgetBombProps();
    const int round = b.round, rounds = b.rounds;
    b = {};
    b.round = round, b.rounds = rounds;  // the results still name the sides
    g_starts.clear();
}

// one of the attacking people has it, and a computer player only where there is none
static void DrawCarrier() {
    if (b.is == BombIs::Carried && b.carrier >= 0 && ObjectIn(uint32_t(b.carrier)) && !IsBot(uint32_t(b.carrier))) return;
    std::vector<uint32_t> attackers, people;
    for (uint32_t slot = 0; slot < slots::kAll; slot++) {
        if (!ObjectIn(slot) || game::LanGone(int(slot)) || !Attacks(slot)) continue;
        attackers.push_back(slot);
        if (!IsBot(slot)) people.push_back(slot);
    }
    if (people.empty() && b.is == BombIs::Carried && b.carrier >= 0) return;
    const std::vector<uint32_t>& of = people.empty() ? attackers : people;
    if (!of.empty()) GiveTo(of[g_random() % of.size()]);
}

void game::BombRound(X86Context& ctx, int round, int rounds, bool guest) {
    Bomb last = b;
    b = {};
    b.places = last.places;
    std::copy_n(last.wins, 2, b.wins);
    std::memcpy(b.dish, last.dish, sizeof b.dish);
    b.winner = last.winner;
    b.round = round, b.rounds = rounds, b.guest = guest;
    if (LanMatchOn()) g_other_first = std::mt19937{LanSeed()}() & 1;  // the same on every copy
    if (const bool second = rounds > 1 && round > rounds / 2; g_swapped != (g_other_first != second)) SwapTeams();
    FindPlaces(ctx);
    g_waiting = false;
    SetOverview(b.places ? &b.places->camera : nullptr);  // before anyone is seen where they were put back
    if (!b.dish[0][0] && b.places) TurnStands(ctx);
    MakeDishes(ctx);
    PlaceDishes(false);
    g_next = {};
    for (size_t side = 0; side < g_bases.size(); side++) {  // those nearest to its base, as many as it has
        size_t count = 0;
        for (uint32_t slot = 0; slot < slots::kAll; slot++) count += ObjectIn(slot) && !LanGone(int(slot)) && Attacks(slot) == (side == 0);
        auto& base = g_bases[side] = g_found_bases[side];  // from the same order on every copy, whoever has left since
        std::mt19937 shared{LanSeed() ^ uint32_t(round)};
        std::shuffle(base.begin(), base.begin() + ptrdiff_t((std::min)(count, base.size())), LanMatchOn() ? shared : g_random);
    }
    if (!guest) FindPosts(ctx);
    if (!guest) {
        b.target = int(g_random() % 2);
        DrawCarrier();
    }
    LOGR("bomb: round %d of %d, team %d attacks, the bots go for %c", round, rounds, BombAttacks(0) ? 0 : 1, "AB"[b.target]);
}

// until the first round is set, which waits for everyone: nobody sees their own character before the map
void game::BombWait(X86Context& ctx) {
    if (!g_ready || b.round) return;
    if (!g_first_view) {
        std::optional<Places> places = b.places ? b.places : FromFile();
        if (!places) places = FromTable();
        if (!places) FindPlaces(ctx), places = b.places;  // by the level's starts
        if (!places) return;
        g_first_view = places->camera;
        LOGR("bomb: the camera is over the map before the first round");
    }
    g_waiting = true;
    SetOverview(&*g_first_view);
}

void game::BombWaitsNoMore() {
    if (std::exchange(g_waiting, false)) SetOverview(nullptr);
}

bool game::BombWaiting() { return g_waiting; }

void game::BombPlayed(X86Context& ctx) {
    SetOverview(nullptr);
    b.has_held = {};
    GiveArmour(ctx);  // what was bought in the last moment
    // a button still down from the menu drops nothing until it is let go
    b.drop_held.fill(true);
    b.drop_presses.fill(-1e9f);
    b.phase = 1;
    AskBotsAgain(ctx);
}

BombEnd game::BombFrame(X86Context& ctx, int phase, float left, const std::array<bool, slots::kAll>& out) {
    TakeStep();
    b.out = out;
    b.phase = phase;
    const uint32_t people = (std::min)(R32(kHumans), slots::kPeople);
    std::array<BombAct, slots::kPeople> may{};
    BombEnd end = BombEnd::None;
    if (phase == 0) {
        if (!b.guest) b.left = left, DrawCarrier();  // a person may come in after the round was drawn
        else b.left -= Step();
        b.choosing_for += Step();
        HoldStill(ctx);
        if (b.places) SetOverview(&b.places->camera);
    } else {
        SetOverview(nullptr);
    }
    GiveArmour(ctx);
    if (!b.Goes()) {  // the round ended at its work
        if (phase == 2) b.actor = -1, b.act = BombAct::None;
        b.hand = {};
    }
    if (b.Goes()) {
        std::array<bool, slots::kAll> holds{};
        for (float& wish : b.wish) wish -= Step();
        for (uint32_t slot = 0; slot < slots::kAll; slot++) {
            holds[slot] = b.wish[slot] > 0;
            if (slot < people || IsBot(slot)) b.kit[slot] = HasDefuseKit(slot);
        }
        for (uint32_t p = 0; p < people; p++) {
            may[p] = May(ctx, p, false);
            const bool carries = b.is == BombIs::Carried && b.carrier == int(p) && Alive(ctx, p);
            const Hands hands = TakeKeys(p, may[p]);
            const bool in_hand = b.hand[p].out || b.hand[p].throws, busy = b.actor == int(p) || app::MenuOpen() || input::InMenu();
            if (hands.drops && !in_hand && !busy && Alive(ctx, p)) DropBombGun(ctx, p);
            HandFrame(ctx, p, carries, hands.drops && in_hand && !busy);
            const bool works = hands.holds && !b.hand[p].throws;
            b.hand[p].works = works;
            if (!b.guest) {
                holds[p] = works;
                continue;
            }
            constexpr float kEvery = 0.4f;  // seconds
            b.again[p] -= Step();
            const uint8_t wish = !works ? 2 : b.kit[p] ? 4 : 1;
            if (wish != b.asked[p] ? wish != 2 || (b.asked[p] && b.asked[p] != 2) : wish != 2 && b.again[p] <= 0) Ask(p, wish), b.again[p] = kEvery;
            b.asked[p] = wish;
        }
        if (!b.guest) {
            KeepWatch(ctx);
            DriveBots(ctx, holds);
            if (b.is == BombIs::Carried && (b.carrier < 0 || !Alive(ctx, uint32_t(b.carrier)))) Drop(ctx), AskBotsAgain(ctx);
            if (b.is == BombIs::Dropped && !b.flying) {
                b.drop_age += Step();
                for (uint32_t slot = 0; slot < slots::kAll; slot++) {
                    if (!ObjectIn(slot) || !Attacks(slot) || !Alive(ctx, slot)) continue;
                    if (int(slot) == b.last_carrier && b.drop_age < kDropWait) continue;
                    const V at = At(ObjectIn(slot));
                    if (Across(at, b.at) > kPickReach || std::fabs(at.y - b.at.y - 0.6f) > 1.4f) continue;
                    GiveTo(slot);
                    AskBotsAgain(ctx);
                    break;
                }
            }
            end = Work(ctx, holds);
        } else if (b.actor >= 0) {
            b.done += Step();
        }
        // once the round is over it goes on beeping but never off
        constexpr float kStays = 1;
        if (b.is == BombIs::Planted && end == BombEnd::None) b.left = (std::max)(b.left - Step(), phase == 2 ? (std::min)(b.left, kStays) : -kStays);
        WorkSounds(ctx);
        Beep(ctx);
        if (phase != 1) end = BombEnd::None;
        else if (!b.guest && end == BombEnd::None) {
            if (b.is == BombIs::Planted && b.left <= 0) end = BombTimeUp(ctx);
            int standing[2] = {}, all[2] = {};
            for (uint32_t slot = 0; slot < slots::kAll; slot++) {
                if (!ObjectIn(slot) || LanGone(int(slot)) || TeamOf(slot) > 1) continue;
                all[TeamOf(slot)]++;
                standing[TeamOf(slot)] += !out[slot];
            }
            const uint32_t attackers = BombAttacks(0) ? 0 : 1;
            if (end != BombEnd::None) {
            } else if (all[1 - attackers] && !standing[1 - attackers]) end = BombEnd::DefendersOut;
            else if (all[attackers] && !standing[attackers] && b.is != BombIs::Planted) end = BombEnd::AttackersOut;
        }
    }
    if (phase >= 1 && !b.guest) Fly(ctx);
    if (phase >= 1) StopAtSites(ctx);
    b.may = may;
    Blast(ctx);
    ShowProps(ctx);
    Show(ctx, may);
    return end;
}

BombEnd game::BombTimeUp(X86Context& ctx) {
    if (b.is != BombIs::Planted) return BombEnd::TimeUp;
    b.is = BombIs::Exploded;
    b.actor = -1, b.act = BombAct::None;
    LOGR("bomb: it goes off");
    Blast(ctx);
    return BombEnd::Exploded;
}

int game::BombRoundNow() { return b.round; }
bool game::BombWantsKey(uint32_t player) {
    if (!g_ready || player >= slots::kPeople) return false;
    if (b.may[player] != BombAct::None || b.actor == int(player)) return true;
    // a gun lying by the bomb is not offered from a step away either
    const uint32_t who = ObjectIn(player);
    return who && b.is == BombIs::Planted && b.Goes() && !Attacks(player) && Across(b.at, At(who)) < kDefuseReach + 1 && std::fabs(b.at.y + 0.6f - At(who).y) < 1.6f;
}

void game::BombWon(uint32_t team, bool may_plant) {
    if (team > 1) return;
    b.late = may_plant;
    b.wins[team]++;
    b.winner = int(team) + 1;
}

float game::BombLasts() {
    constexpr float kAfter = 0.5f;
    return b.late && b.act == BombAct::Plant && b.actor >= 0 ? Takes() - b.done + kAfter : 0;
}

bool game::BombPlanted() { return b.is == BombIs::Planted; }
float game::BombTimeLeft() { return b.left; }
int game::BombWins(uint32_t team) { return team < 2 ? b.wins[team] : 0; }

game::BombShare game::HostBombShare() {
    BombShare s;
    s.is = b.is;
    s.carrier = int8_t(b.carrier), s.actor = int8_t(b.actor);
    s.act = uint8_t(b.act);
    s.part = uint8_t(std::clamp(b.done / Takes(), 0.0f, 1.0f) * 255);
    s.quick = b.quick;
    s.site = uint8_t(b.site);
    s.winner = uint8_t(b.winner);
    s.left = b.left, s.turn = b.turn;
    s.at = {b.at.x, b.at.y, b.at.z};
    return s;
}

void game::TakeBombShare(const BombShare& s) {
    if (!b.guest) return;
    // the host says it a few times a second and this is asked each frame, so the times count on here in between; what was
    // said before must not put them back
    const bool news = !b.heard || s.left != b.heard->left || s.part != b.heard->part || s.is != b.heard->is || s.actor != b.heard->actor;
    const bool changes = s.is != b.is, begins = s.actor != b.actor || BombAct(s.act) != b.act;
    b.heard = s;
    if (s.is != b.is && (s.is == BombIs::Planted || s.is == BombIs::Defused)) {  // this copy keeps its own players' credits
        const int by = b.actor >= 0 ? b.actor : s.actor >= 0 ? s.actor : s.is == BombIs::Planted ? b.carrier : -1;
        if (by >= 0) BombShopPays(uint32_t(by), s.is == BombIs::Planted ? kPlantPays : kDefusePays);
        if (by >= 0 && s.is == BombIs::Defused) SeeOnTime(uint32_t(by), s.left);
    }
    b.is = s.is;
    b.carrier = s.carrier, b.actor = s.actor;
    b.quick = s.quick;
    b.act = BombAct(s.act);
    const float done = float(s.part) / 255 * Takes();
    if (begins || b.act == BombAct::None || (news && std::fabs(done - b.done) > 0.25f)) b.done = done;
    b.site = s.site & 1;
    b.winner = s.winner;
    if (changes || (news && std::fabs(s.left - b.left) > 0.3f)) b.left = s.left;
    b.turn = s.turn;
    b.at = {s.at[0], s.at[1], s.at[2]};
}

void game::TakeBombWish(uint32_t slot, uint8_t wish) {
    constexpr float kBelieved = 3;  // seconds: it is said again while it is held, and when it is let go
    if (b.guest || slot >= slots::kAll) return;
    if (wish == 1 || wish == 4) b.wish[slot] = kBelieved, b.kit[slot] = wish == 4;
    if (wish == 2) b.wish[slot] = 0;
    if (wish == 3) Throw(slot);
}

bool game::BombChoosing() { return g_ready && b.phase == 0; }
float game::BombChoosingFor() { return b.phase == 0 ? b.choosing_for : 0; }
float game::BombChoosingShare() { return std::clamp(b.left / kBombChoosing, 0.0f, 1.0f); }
int game::BombChoosingLeft() { return int(std::ceil((std::max)(b.left, 0.0f))); }
bool game::BombCarriedBy(uint32_t slot) { return g_ready && b.is == BombIs::Carried && b.carrier == int(slot); }
bool game::BombInHand(uint32_t player) { return g_ready && player < slots::kPeople && b.hand[player].out; }

void game::TakeBombInHand(uint32_t player, bool take) {
    constexpr uint32_t kHandWeapon = 0xB8, kWanted = 0x53;
    const uint32_t who = player < slots::kPeople ? ObjectIn(player) : 0, hand = who ? R32(who + kHandWeapon) : 0;
    if (!hand || (take && (!b.Goes() || !BombCarriedBy(player)))) return;
    Bomb::InHand& h = b.hand[player];
    if (h.throws || h.out == take) return;
    h = {};
    h.out = take, h.weapon = G<uint8_t>(hand + kWanted);
}

void game::BombKeys(bool choosing) {
    constexpr uint32_t kTurns = 0, kPitch = 5, kFire = 9, kAltFire = 12, kAim = 19;
    for (uint32_t p = 0; g_ready && p < (std::min)(R32(kHumans), slots::kPeople); p++) {
        const Bomb::InHand& h = b.hand[p];
        // the trigger that planted it fires nothing until it is let go
        static std::array<bool, slots::kPeople> held{};
        const float fire = G<float>(kActions + p * kPlayerBlock + kFire * 4), other = G<float>(kActions + p * kPlayerBlock + kAltFire * 4);
        const bool pulls = fire > 0.1f || other > 0.1f || (int(p) == input::KeyboardPlayer() && (input::Held("fire") || input::Held("alt_fire")));
        held[p] = h.out || h.throws || h.works || b.actor == int(p) || (held[p] && pulls);
        if (held[p]) G<float>(kActions + p * kPlayerBlock + kFire * 4) = G<float>(kActions + p * kPlayerBlock + kAltFire * 4) = 0;
        for (uint32_t v = 0; v < input::kActionValues; v++) {
            const bool stays = v == kStart || (!choosing && (v == kTurns || v == kPitch || (!h.works && v != kFire && v != kAltFire && v != kAim)));
            if (!stays && (choosing || h.works || h.out || h.throws)) G<float>(kActions + p * kPlayerBlock + v * 4) = 0;
        }
    }
}

// ---- the game asks ----

int game::BombStart(X86Context& ctx, uint32_t team, uint32_t object) {
    if (!g_ready) return -1;
    FindPlaces(ctx);
    if (!b.places) return -1;
    // as the match starts there are none in it yet, only their teams
    uint32_t slot = 0;
    while (slot < slots::kAll && (!object || ObjectIn(slot) != object)) slot++;
    if (slot < slots::kAll) team = TeamOf(slot);
    const size_t side = BombAttacks(team) ? 0 : 1;
    const auto& base = g_bases[side];
    if (base.empty()) return -1;
    const auto [at, turn] = base[PlaceInLine(slot, side) % base.size()];
    // written over one of the game's own, a different one each time: they are read at once
    static uint32_t next = 0;
    const uint32_t which = next++ % kStartCount, start = kStarts + which * kStartSize;
    G<V>(start) = at;
    G<V>(start + kStartTurn) = turn;
    G<uint16_t>(start + kStartUsed) = 1;
    LOGR("bomb: team %u comes in at %.1f %.1f %.1f", team, at.x, at.y, at.z);
    return int(which);
}

bool game::BombBotBusy(uint32_t slot) {
    if (!g_ready || slot >= slots::kAll) return false;
    if (b.phase != 1) return true;
    if (b.is == BombIs::Carried && b.carrier == int(slot)) return true;
    return true;
}

bool game::BombWayFrom(X86Context& ctx, uint32_t net, uint32_t point) {
    constexpr uint32_t kGround = 0x28;
    if (!g_ready || !b.places || b.phase != 1) return true;
    const uint32_t record = RecordOf(ctx, 0);
    return R32(record + kGround) != net || !R32(record + kWays) || point >= R32(record + kWayCount) || G<uint8_t>(R32(record + kWays) + point) != kNoWay;
}

bool game::BombBotGuards(uint32_t slot) { return g_ready && slot < slots::kAll && (b.phase != 1 || b.stands[slot]); }

void game::BombRadar(X86Context& ctx, uint32_t seen_by) {
    if (!g_ready || !b.places || b.phase != 1) return;
    uint32_t count = ctx.eax & 0xFFFF, slot = 0;
    while (slot < slots::kAll && ObjectIn(slot) != seen_by) slot++;
    constexpr uint32_t kColour = 0x0C, kIcon = 0x10, kDish = 2, kTarget = 3, kGold = 0xF0C040FF, kRed = 0xFF4030FF;
    auto add = [&](V at, uint32_t icon, uint32_t colour) {
        if (count >= slots::kRadarEntries) return;
        const uint32_t entry = slots::kRadarList + count++ * slots::kRadarEntry;
        G<V>(entry) = at;
        W32(entry + kColour, colour);
        G<uint16_t>(entry + kIcon) = uint16_t(icon);
    };
    for (V site : b.places->site) add(site, kDish, kGold);
    const bool known = b.is == BombIs::Planted || (b.is == BombIs::Dropped && slot < slots::kAll && Attacks(slot));
    if (known) add(b.at, kTarget, kRed);
    ctx.eax = (ctx.eax & ~0xFFFFu) | count;
}

game::BombMark game::BombRadarMark(uint32_t entry) {
    if (!g_ready || !b.places || b.phase != 1) return BombMark::None;
    const V at = G<V>(entry);
    const uint16_t icon = G<uint16_t>(entry + 0x10);
    auto is = [&](V what) { return at.x == what.x && at.y == what.y && at.z == what.z; };
    if (icon == 2) return is(b.places->site[0]) ? BombMark::SiteA : is(b.places->site[1]) ? BombMark::SiteB : BombMark::None;
    return icon == 3 && is(b.at) ? BombMark::Bomb : BombMark::None;
}

// a computer player chooses what to go for, cdecl (what it is made of, goal): the second of its goals is the mode's,
// which the game knows how to reach as one of Uplink's dishes
X86_EXTERN_FUNC(__imp__sub_0001CB20);
X86_FUNC(sub_0001CB20) {
    constexpr uint32_t kMode = 0x26003C, kUplink = 0x60000008, kModesGoal = 1;
    const uint32_t who = R32(R32(ctx.esp + 4));
    uint32_t slot = 0;
    while (g_ready && slot < slots::kAll && ObjectIn(slot) != who) slot++;
    if (!g_ready || slot >= slots::kAll || !game::BombDefusal()) return __imp__sub_0001CB20(ctx, base);
    constexpr uint32_t kBrain = 0x974, kGoalSize = 0x3C;
    if (b.phase == 1 && b.stands[slot] && !game::BotSeesEnemy(who)) {
        // On watch it wants nothing: the other goal would send it off to whatever lies about. As the game's own ends
        // without a way.
        constexpr uint32_t kForgetGoal = 0x1BB50, kCurrentGoal = 0x759, kGoalWay = 0x10, kGoalKind = 0x34;
        const uint32_t brain = R32(R32(who + kOwn) + kBrain), which = R32(ctx.esp + 8), of = brain + which * kGoalSize;
        const X86Context before = ctx;
        kernel::CallGuest(ctx, kForgetGoal, {brain, which});
        ctx = before;
        if (G<uint8_t>(brain + kCurrentGoal) == which) G<uint8_t>(brain + kCurrentGoal) = 0xFF;
        for (uint32_t i : {0u, 1u, 4u, 6u}) G<uint8_t>(of + kGoalKind + i) = 0;
        W32(of + kGoalWay, 0);
        return kernel::Return(ctx, 0, 0);
    }
    if (R32(ctx.esp + 8) != kModesGoal) return __imp__sub_0001CB20(ctx, base);
    int goal = BotGoal(ctx, slot);
    if (goal < 0) return __imp__sub_0001CB20(ctx, base);
    if (goal >= kFirstPost) {
        RecordOf(ctx, goal);
        if (!Reaches(slot, goal - kFirstPost + 1)) goal = (goal - kFirstPost) / kPostsEach;
    }
    // a try that fails takes away what its caller set for the goal
    const uint32_t choice = R32(R32(who + kOwn) + kBrain) + kModesGoal * kGoalSize;
    const auto wanted = G<std::array<uint8_t, kGoalSize>>(choice);
    const X86Context asked = ctx;
    auto go = [&](int to) {
        g_goal_record = RecordOf(ctx, to);
        const uint32_t mode = R32(kMode);
        W32(kMode, kUplink);
        __imp__sub_0001CB20(ctx, base);
        W32(kMode, mode);
        g_goal_record = 0;
        return (ctx.eax & 0xFF) != 0;  // a way was found
    };
    if (go(goal)) return;
    if (goal >= kFirstPost) b.no_way[slot] = goal;  // asked again next, a second try at once fails as well
    if (goal == 2 && b.is == BombIs::Planted) {  // no way to the bomb: to its site then, from where they reach for it
        ctx = asked;
        G<std::array<uint8_t, kGoalSize>>(choice) = wanted;
        if (go(b.site) && !std::exchange(b.out_of_way, true)) LOGR("bomb: computer players can't get to it, they go to the site");
        if (ctx.eax & 0xFF) return;
    }
    ctx = asked;
    G<std::array<uint8_t, kGoalSize>>(choice) = wanted;
    __imp__sub_0001CB20(ctx, base);
}

// one of Uplink's dishes, cdecl (which, or the first from it that is not the team's, team)
X86_EXTERN_FUNC(__imp__sub_0009E230);
X86_FUNC(sub_0009E230) {
    if (g_goal_record) return kernel::Return(ctx, R32(ctx.esp + 4) == ~0u ? g_goal_record : 0, 0);
    __imp__sub_0009E230(ctx, base);
}

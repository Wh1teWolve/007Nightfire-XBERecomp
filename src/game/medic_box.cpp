#include "game/medic_box.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#include "app/app.h"
#include "common/match_slots.h"
#include "common/options.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/round_modes.h"
#include "game/bones.h"
#include "game/gadget_body.h"
#include "game/gun_look.h"
#include "game/lan_match.h"
#include "game/random_weapons.h"
#include "kernel/memory.h"

namespace {

using bones::V;
using game::Supplies;
using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kMultiplayer = 0x260018, kFrame = 0x1F65B4;
// a level's things: records one after the other
constexpr uint32_t kThingMesh = 0x00, kThingMeshNumber = 0x04, kThingKind = 0x08, kThingAt = 0x0C, kThingTraits = 0x48, kThingSize = 0x4C;
constexpr uint32_t kPickup = 0xF0, kStart = 0x25, kHill = 0xDA;
constexpr uint32_t kArmor = 3;  // what a pickup is
// a pickup's object, and what it has of its own
constexpr uint8_t kPickupType = 0x2F;
constexpr uint32_t kMiddle = 0xA0, kTakenAt = 0xC8, kFlags = 0xCC, kAway = 0x10;
constexpr uint32_t kState = 0x18, kSound = 0x22, kMark = 0x2C;  // the mark a text's number, which only another kind has
constexpr uint16_t kLies = 1, kTaken = 2;
constexpr uint32_t kOurs = 0x4D454449;  // "MEDI"
constexpr uint32_t kArmorSound = 0x141, kArmorItem = 71, kArmorRounds = 50;
constexpr uint32_t kSeconds = 4;  // of ten each, till it comes back, as armor on most maps

constexpr float kPart = 0.5f;  // of full health
constexpr size_t kMostBoxes = 2;

game::GadgetBody::Part constexpr kParts[] = {{"box"}};
game::GadgetBody g_body("medic box", L"medic_box.pcg", 0x3344454D /* "MED3" */, nullptr, kParts);

std::optional<Supplies> g_given;

enum class Lies : uint8_t { Nothing, Armor, Box };
struct Place {
    V at;
    Lies lies;
};
std::vector<Place> g_places;    // the map's for armor
std::optional<V> g_own_place;   // and ours on a map without
bool g_laying = false;
std::vector<uint32_t> g_boxes;  // their objects
struct Floor {
    V under;
    float height;
    bool met;
};
std::unordered_map<uint32_t, Floor> g_floors;

float Apart(const V& a, const V& b) { return bones::Length(a - b); }

const Place* PlaceAt(const V& at) {
    for (const Place& p : g_places)
        if (Apart(p.at, at) < 0.01f) return &p;
    return nullptr;
}

uint32_t MeshOf(X86Context& ctx, uint32_t number) {
    constexpr uint32_t kMeshOf = 0x6B610;
    const X86Context before = ctx;
    const uint32_t mesh = kernel::CallGuest(ctx, kMeshOf, {number});
    ctx = before;
    return mesh;
}

// any gun's lying mesh that the match has: the game lays no pickup without one of its own
uint32_t AnyMesh(X86Context& ctx) {
    constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C, kWorldMesh = 0x80, kLastRecord = 0x60;
    for (uint32_t w = 1; w <= kLastRecord; w++) {
        const uint32_t number = R32(kRecords + w * kRecordSize + kWorldMesh);
        if (number && number != ~0u && MeshOf(ctx, number)) return number;
    }
    return 0;
}

// The maps tools/pc_maps/convert.py makes name no mesh for their armor, so the game leaves it out. Here it gets the one it
// has on the game's own maps, or where that is not loaded a box any other, as ours is drawn in its place.
void NameMeshes(X86Context& ctx, uint32_t list, uint32_t size) {
    constexpr uint32_t kArmorMesh = 0x2000675, kNone = 0xFFFF;
    const bool loaded = MeshOf(ctx, kArmorMesh) != 0;
    uint32_t named = 0, without = 0;
    for (uint32_t r = list, end = list + size; r + kThingSize <= end; r += kThingSize + R32(r + kThingTraits) * 8) {
        if (G<uint16_t>(r + kThingKind) != kPickup || G<uint16_t>(r + kThingMesh) != kNone || R32(r + kThingMeshNumber) != ~0u) continue;
        const Place* place = PlaceAt(G<V>(r + kThingAt));
        if (!place) continue;
        const uint32_t mesh = loaded ? kArmorMesh : place->lies == Lies::Box ? AnyMesh(ctx) : 0;
        if (mesh) W32(r + kThingMeshNumber, mesh), named++;
        else without++;
    }
    if (named || without) LOGR("medic box: %u places given a mesh, %u without", named, without);
}

// What lies on each: with Health the boxes alone, the second well away from the first; with both, a box on one or two
// places and armor on the rest, or either where there is but one.
void Draw(Supplies supplies) {
    const uint32_t shared = game::LanSeed();
    std::mt19937 random{(shared ? shared : game::NewRandomSeed()) ^ 0x4D45u};
    const size_t count = g_places.size();
    size_t boxes = supplies == Supplies::Health ? kMostBoxes : count == 1 ? random() % 2 : count == 2 ? 1 : 1 + random() % kMostBoxes;
    boxes = std::min(boxes, count);
    for (Place& p : g_places) p.lies = supplies == Supplies::Health ? Lies::Nothing : Lies::Armor;
    if (!boxes) return;
    std::vector<Place*> others;
    for (Place& p : g_places) others.push_back(&p);
    Place* const first = others[random() % count];
    first->lies = Lies::Box;
    if (boxes < 2) return;
    std::erase(others, first);
    std::ranges::stable_sort(others, [&](const Place* a, const Place* b) { return Apart(a->at, first->at) > Apart(b->at, first->at); });
    others[random() % ((others.size() + 1) / 2)]->lies = Lies::Box;
}

// where players start or hold a hill, so on ground they can reach: the one nearest the middle of all, clear of what lies there
std::optional<V> NearMiddle(const std::vector<V>& stands, const std::vector<V>& lying) {
    constexpr float kClear = 1.2f;
    if (stands.empty()) return std::nullopt;
    V middle{};
    for (const V& v : stands) middle = middle + v;
    for (const V& v : lying) middle = middle + v;
    middle = middle * (1.0f / float(stands.size() + lying.size()));
    std::optional<V> best;
    for (const V& v : stands) {
        if (std::ranges::any_of(lying, [&](const V& l) { return Apart(l, v) < kClear; })) continue;
        if (!best || Apart(v, middle) < Apart(*best, middle)) best = v;
    }
    return best;
}

// Whoever it is, as they stand: their health, and how much is full. The game has 100 and the handicap.
struct Health {
    float* left;
    float full;
};
Health HealthOf(uint32_t who) {
    constexpr uint32_t kPlayer = 0x8DE, kBrain = 0x974, kMost = 0x7C;
    const uint32_t own = R32(who + bones::kObjectData);
    if (G<uint8_t>(who + bones::kObjectType) == bones::kPlayer) {
        const int player = G<int8_t>(own + kPlayer);
        const float handicap = player >= 0 ? float(G<int32_t>(match_slots::kHandicaps + uint32_t(player) * match_slots::kSize)) : 0;
        return {&G<float>(own + bones::kPlayerHealth), std::max(100 + handicap, 1.0f)};
    }
    const uint32_t brain = R32(own + kBrain);
    return {&G<float>(own + bones::kHealth), brain ? float(G<uint16_t>(brain + kMost)) : 0};
}

uint32_t Notice() {
    static std::unordered_map<std::string, uint32_t> kept;  // by language
    const std::string text = game::GameText("+50 Health");
    uint32_t& at = kept[text];
    if (!at) {
        at = mem::AllocSystem(uint32_t(text.size()) + 1);
        std::memcpy(&G<char>(at), text.c_str(), text.size() + 1);
    }
    return at;
}

// it is away until it comes back, as the game has one taken
void Away(X86Context& ctx, uint32_t pickup, uint32_t own) {
    constexpr uint32_t kPlaySound = 0xCB8C0;
    constexpr uint32_t kLoud = 0x42C80000, kDefault = 0xBF800000;  // 100 and -1
    kernel::CallGuest(ctx, kPlaySound, {G<uint16_t>(own + kSound), pickup + kMiddle, kLoud, kDefault, kDefault, 0, 0, 0});
    W32(pickup + kFlags, R32(pickup + kFlags) | kAway);
    G<uint16_t>(own + kState) = kTaken;
    W32(pickup + kTakenAt, R32(kFrame));
}

void Tell(uint32_t pickup, uint32_t who) {
    if (!game::LanPlaying()) return;
    lan::Event event{};
    event.kind = lan::Kind::Medic;
    event.by_peer = lan::Me();
    if (!game::LanWho(who, event.victim_peer, event.victim_local)) return;
    const uint32_t match = lan::LastMatch().number;
    std::memcpy(event.data, &match, sizeof match);
    std::memcpy(event.data + 4, &G<V>(pickup + kMiddle), sizeof(V));
    lan::Send(event);
}

}  // namespace

Supplies game::OwnMatchSupplies() { return Opt().match_supplies <= uint32_t(Supplies::Both) ? Supplies(Opt().match_supplies) : Supplies::Armor; }
void game::SetOwnMatchSupplies(Supplies supplies) {
    if (supplies > Supplies::Both || Opt().match_supplies == uint32_t(supplies)) return;
    Opt().match_supplies = uint32_t(supplies);
    app::Save();
}
void game::SetMatchSupplies(std::optional<Supplies> supplies) { g_given = supplies; }
Supplies game::MatchSupplies() { return g_given.value_or(OwnMatchSupplies()); }

void game::PlanMedicBoxes(X86Context& ctx, uint32_t list, uint32_t size) {
    g_places.clear();
    g_boxes.clear();
    g_floors.clear();
    g_own_place.reset();
    if (!R32(kMultiplayer) || BombDefusal() || (MatchSupplies() != Supplies::Armor && !g_body.Here())) return;
    const bool boxes = MatchSupplies() != Supplies::Armor;
    std::vector<V> stands, lying;
    for (uint32_t r = list, end = list + size; r + kThingSize <= end; r += kThingSize + R32(r + kThingTraits) * 8) {
        const uint32_t kind = G<uint16_t>(r + kThingKind);
        const V at = G<V>(r + kThingAt);
        if (kind == kStart || kind == kHill) stands.push_back(at);
        if (kind != kPickup) continue;
        lying.push_back(at);
        for (uint32_t i = 0; i < R32(r + kThingTraits); i++)
            if (!R32(r + kThingSize + i * 8) && R32(r + kThingSize + i * 8 + 4) == kArmor && !PlaceAt(at)) g_places.push_back({at, Lies::Armor});
    }
    if (boxes && g_places.empty()) g_own_place = NearMiddle(stands, lying);
    if (boxes && !g_places.empty()) Draw(MatchSupplies());
    NameMeshes(ctx, list, size);
    if (!boxes) return g_places.clear();
    LOGR("medic box: %zu places for armor, a box on %zu, armor on %zu%s", g_places.size(), size_t(std::ranges::count(g_places, Lies::Box, &Place::lies)),
         size_t(std::ranges::count(g_places, Lies::Armor, &Place::lies)), g_own_place ? ", one of ours near the middle" : "");
}

void game::LayMedicBox(X86Context& ctx) {
    constexpr uint32_t kLay = 0xA7380;
    constexpr float kFallsFrom = 0.3f;
    if (!g_own_place) return;
    const X86Context before = ctx;
    if (const uint32_t mesh = MeshOf(ctx, AnyMesh(ctx))) {
        static const uint32_t at = mem::AllocSystem(sizeof(V) * 2);
        G<V>(at) = *g_own_place + V{0, kFallsFrom, 0};
        G<V>(at + sizeof(V)) = {};
        g_laying = true;
        // it falls to the ground there
        kernel::CallGuest(ctx, kLay, {at, at + uint32_t(sizeof(V)), 0, mesh, kArmor, kArmorItem, kArmorRounds, 0, kArmorSound, 0, kSeconds, 0, 0});
        g_laying = false;
    }
    if (g_boxes.empty()) LOGR("medic box: none could be laid");
    ctx = before;
    g_own_place.reset();
}

bool game::MayLaySupplies(uint32_t what, uint32_t at) {
    if (what != kArmor || !R32(kMultiplayer) || !at || g_laying) return true;
    const Place* place = PlaceAt(G<V>(at));
    return !place || place->lies != Lies::Nothing;
}

void game::LaidSupplies(uint32_t what, uint32_t at, uint32_t pickup) {
    if (what != kArmor || !R32(kMultiplayer) || !at || !pickup) return;
    const Place* place = g_laying ? nullptr : PlaceAt(G<V>(at));
    if (!g_laying && (!place || place->lies != Lies::Box)) return;
    const uint32_t own = R32(pickup + bones::kObjectData);
    W32(own + kMark, kOurs);
    g_boxes.push_back(pickup);
    const V& v = G<V>(at);
    LOGR("medic box: one lies at %.1f %.1f %.1f", v.x, v.y, v.z);
}

float game::MedicBoxGlow() {
    constexpr float kTurn = 2.2f, kLeast = 0.53f, kMost = 0.57f;  // seconds, and of 255: the picture as it is at a half
    using Clock = std::chrono::steady_clock;
    static const Clock::time_point began = Clock::now();
    const double turns = std::chrono::duration<double>(Clock::now() - began).count() / kTurn;
    return kLeast + (kMost - kLeast) * (0.5f + 0.5f * float(std::sin((turns - std::floor(turns)) * 6.283185307)));
}

bool game::IsMedicBox(uint32_t object) {
    if (!object || std::ranges::find(g_boxes, object) == g_boxes.end() || G<uint8_t>(object + bones::kObjectType) != kPickupType) return false;
    const uint32_t own = R32(object + bones::kObjectData);
    return own && R32(own + kMark) == kOurs;
}

bool game::TouchMedicBox(X86Context& ctx, uint32_t pickup, uint32_t own, uint32_t who) {
    constexpr uint32_t kTell = 0xD1D70, kPickedUp = 6, kFrames = 90;  // (player, 0, kind, text, 0, how long)
    constexpr uint32_t kPlayer = 0x8DE, kBarShows = 0x84C;
    constexpr uint32_t kEntry = 0x9E870, kWasThere = 0x1C550;  // a pickup in the computer players' list, and one has had it
    if (!IsMedicBox(pickup)) return false;
    if (!who || !own || G<uint16_t>(own + kState) != kLies) return true;
    const uint8_t type = G<uint8_t>(who + bones::kObjectType);
    // another copy's say so themselves
    if ((type != bones::kPlayer && type != bones::kCharacter) || LanPuppet(who)) return true;
    const Health health = HealthOf(who);
    if (!(*health.left > 0) || *health.left >= health.full) return true;
    const float was = *health.left;
    *health.left = std::min(was + health.full * kPart, health.full);
    LOGR("medic box: %s from %.0f to %.0f of %.0f", type == bones::kPlayer ? "a player" : "a computer player", was, *health.left, health.full);
    const X86Context before = ctx;
    if (type == bones::kPlayer) {
        const uint32_t theirs = R32(who + bones::kObjectData);
        G<float>(theirs + kBarShows) = 1;
        kernel::CallGuest(ctx, kTell, {uint32_t(G<int8_t>(theirs + kPlayer)), 0, kPickedUp, Notice(), 0, kFrames});
    } else if (const uint32_t entry = kernel::CallGuest(ctx, kEntry, {own})) {
        kernel::CallGuest(ctx, kWasThere, {R32(who + bones::kObjectData), entry});  // it looks elsewhere for a while
    }
    Away(ctx, pickup, own);
    ctx = before;
    Tell(pickup, who);
    return true;
}

void game::TakeMedicEvent(X86Context& ctx, const lan::Event& event) {
    constexpr float kSame = 1.5f;  // one of ours fell where it was laid
    uint32_t match;
    V at;
    std::memcpy(&match, event.data, sizeof match);
    std::memcpy(&at, event.data + 4, sizeof at);
    if (match != lan::LastMatch().number) return;
    for (uint32_t pickup : g_boxes) {
        if (!IsMedicBox(pickup) || !(Apart(G<V>(pickup + kMiddle), at) < kSame)) continue;
        const uint32_t own = R32(pickup + bones::kObjectData);
        if (G<uint16_t>(own + kState) != kLies) return;
        const X86Context before = ctx;
        Away(ctx, pickup, own);
        ctx = before;
        LOGR("medic box: taken by %u:%u there", event.victim_peer, event.victim_local);
        return;
    }
}

size_t game::DrawMedicBox(X86Context& ctx, uint32_t item, uint32_t record, uint32_t matrix, WeaponDraw* draws) {
    constexpr uint32_t kItemBox = 0x1C;
    constexpr float kOver = 0.08f, kFromOver = 0.05f, kReach = 1.5f;
    const uint32_t object = DrawnObject(), ours = g_body.Made(ctx, 0, record);
    if (!ours) return 0;
    constexpr float kSize = 0.8f;  // of the model
    bones::M at = bones::Load(matrix);
    float lowest = bones::Lowest(G<bones::Box>(item + kItemBox), at);  // the game's, over the place
    for (V& row : at.r) row = row * kSize;
    // turning over the floor, at the height the game's has if that is more
    auto [it, added] = g_floors.try_emplace(object);
    if (added || Apart(it->second.under, at.t) > 0.05f) {
        const X86Context before = ctx;
        const bones::Hit hit = bones::Ray(ctx, object, at.t + bones::kUp * kFromOver, at.t - bones::kUp * kReach, bones::kLevelOnly);
        ctx = before;
        it->second = {at.t, hit.at.y, hit.met};
    }
    if (it->second.met) lowest = std::max(lowest, it->second.height + kOver - at.t.y);
    at.t.y += lowest - bones::Lowest(g_body.Extent(0), at);
    draws[0] = {ours, at};
    return 1;
}

void game::FreeMedicBox(X86Context& ctx) {
    g_body.Free(ctx);
    g_floors.clear();
}

void game::ForgetMedicBuffers() { g_body.ForgetBuffers(); }

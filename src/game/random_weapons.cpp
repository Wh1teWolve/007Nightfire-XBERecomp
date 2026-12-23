// Randomize: see random_weapons.h.
// The figures and meshes of the console's weapons that matches offer are loaded in every match, and ours bring their own.
// A gun of ours needs a console weapon's record, though, and there are not enough for all of them beside the console's:
// each match draws as many as fit.
#include "game/random_weapons.h"

#include <algorithm>
#include <map>
#include <random>
#include <vector>

#include "core/log.h"
#include "game/knife.h"
#include "game/pc_guns.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C;
constexpr uint32_t kRecordBase = 0x02, kRecordWorldMesh = 0x80, kRecordClip = 0x92;

uint32_t g_seed = 0;
std::mt19937 g_random{1};
std::vector<uint32_t> g_pool;                 // records
std::map<uint32_t, bool> g_pickups;           // those with another each time: whether the next one is in it already

uint32_t Record(uint32_t weapon) { return kRecords + weapon * kRecordSize; }

bool ThrownOrLaid(uint32_t weapon) {
    constexpr uint32_t kThem[] = {0x34, 0x35, 0x36, 0x37, 0x3A, 0x3B, 0x52};
    return std::ranges::find(kThem, weapon) != std::end(kThem);
}

template <class T>
void Shuffle(std::vector<T>& v) {  // the same on every copy
    for (size_t i = v.size(); i > 1; i--) std::swap(v[i - 1], v[g_random() % i]);
}

}  // namespace

void game::SeedRandomWeapons(uint32_t seed) { g_seed = seed; }

uint32_t game::NewRandomSeed() {
    std::random_device device;
    return device() | 1;
}

uint32_t game::RandomWeaponsSeed() { return g_seed ? g_seed : NewRandomSeed(); }

void game::NoRandomWeapons() {
    g_pool.clear();
    g_pickups.clear();
}

void game::PrepareRandomWeapons(std::span<const uint32_t> choices, std::span<const uint32_t> fixed) {
    NoRandomWeapons();
    g_random.seed(RandomWeaponsSeed());
    auto is_fixed = [&](uint32_t w) { return std::ranges::find(fixed, w) != fixed.end(); };
    std::vector<uint32_t> console, guns;
    for (uint32_t w : choices) {
        if (w >= kPcGun && w - kPcGun < kAllGuns) {
            if (!PcGunRecord(w - kPcGun)) guns.push_back(w);
        } else if (w < kPcGun && w != kKnife && PcGunAt(w) < 0) {
            console.push_back(w);
        }
    }
    // with RetroWars's guns two of the console's make room: the PPK, and the SG 552 with its sight beside the one without
    constexpr size_t kFew = 7;
    if (guns.size() > kFew) std::erase_if(console, [&](uint32_t w) { return (w == 0x02 || w == 0x19) && !is_fixed(w); });
    Shuffle(guns);
    std::vector<uint32_t> keep(console);
    keep.insert(keep.end(), fixed.begin(), fixed.end());
    std::erase(keep, kRandomize);
    std::erase(keep, kKnife);
    if (KnifeInPlay()) keep.push_back(kKnife);  // it is put back with every gun lent
    int missed = 0;
    for (uint32_t gun : guns) {
        std::vector<uint32_t> weapons(keep);
        weapons.push_back(gun);
        LendPcGuns(weapons);
        if (!PcGunRecord(gun - kPcGun) && ++missed == 2) break;  // the FAMAS needs two records, any other one
    }
    g_pool = console;
    size_t ours = 0;
    for (uint32_t w : choices)
        if (w >= kPcGun && w - kPcGun < kAllGuns)
            if (uint32_t record = PcGunRecord(w - kPcGun)) g_pool.push_back(record), ours++;
    LOGR("random weapons: %zu for the match, %zu of them ours", g_pool.size(), ours);
}

uint32_t game::RandomWeapon(bool to_start_with, uint32_t other_than) {
    std::vector<uint32_t> from;
    for (uint32_t w : g_pool)
        if (w != other_than && !(to_start_with && ThrownOrLaid(w))) from.push_back(w);
    return from.empty() ? 0x06 : from[g_random() % from.size()];  // the P99
}

void game::RandomPickup(uint32_t pickup) {
    if (pickup) g_pickups[pickup] = false;
}

void game::RollRandomPickup(X86Context& ctx, uint32_t pickup, uint32_t own) {
    constexpr uint32_t kState = 0x18, kWhat = 0x1A, kWeapon = 0x1C, kRounds = 0x1E, kTaken = 2, kLies = 1;
    constexpr uint32_t kMesh = 0xB4, kDrawing = 0xCC, kMeshDrawing = 0x38, kFindResource = 0x6B610;
    constexpr uint32_t kAlways = 0x40, kNever = 0x2000, kKept = 0x810;  // hidden, and the room's light (LightPickup)
    if (g_pickups.empty() || !R32(kMultiplayer)) return;
    auto it = g_pickups.find(pickup);
    if (it == g_pickups.end() || G<uint16_t>(own + kWhat)) return;
    if (G<uint16_t>(own + kState) == kLies) it->second = false;
    if (G<uint16_t>(own + kState) != kTaken || it->second) return;
    it->second = true;
    const uint32_t weapon = RandomWeapon(false, G<uint16_t>(own + kWeapon));
    const uint32_t record = Record(G<uint16_t>(Record(weapon) + kRecordBase));
    const X86Context before = ctx;
    const uint32_t mesh = kernel::CallGuest(ctx, kFindResource, {R32(record + kRecordWorldMesh)});
    ctx = before;
    if (!mesh) return LOGR("random weapons: the level lacks weapon %X", weapon);
    G<uint16_t>(own + kWeapon) = uint16_t(weapon);
    G<uint16_t>(own + kRounds) = uint16_t(G<uint16_t>(record + kRecordClip) * 2);  // as the game lays them
    W32(pickup + kMesh, mesh);
    const uint32_t drawing = R32(pickup + kDrawing);
    W32(pickup + kDrawing, ((R32(mesh + kMeshDrawing) | kAlways) & ~(kNever | kKept)) | (drawing & kKept));
}

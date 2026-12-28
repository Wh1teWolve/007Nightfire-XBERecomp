// The remote controlled tanks and helicopters of a match over the network (lan_vehicles.h). In the game's own terms one
// stands idle (0), is driven (5 as it is entered, then 1), or is gone for half a minute after it blew up (0x63), and then
// stands where it was at first. Leaving one blows it up. One that another copy drives has the state 2 here, which the
// game leaves alone: nobody can enter it.
#include "game/lan_vehicles.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <deque>

#include "common/guest_call.h"
#include "core/log.h"
#include "game/lan_match.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;
using lan::Vehicle;

constexpr uint32_t kList = 0x1DC980, kCount = 0x1DC798;  // the vehicles, how many (a short)
constexpr uint32_t kRoom = 0x20, kPosition = 0x24, kRows = 0x70, kUp = 0x80, kAhead = 0x90, kPlace = 0xA0, kHitList = 0xAC,
                   kData = 0xBC, kState = 0xD0, kPlayer = 0xD2, kFlags = 0xD6, kType = 0xDB;
constexpr uint8_t kMoved = 0x20, kRoundType = 5;
constexpr int16_t kIdle = 0, kDriven = 1, kElsewhere = 2, kEntered = 5, kGone = 0x63;
constexpr int16_t kGoneFor = 0x708;  // the frames left, where the player's number is otherwise
// its data
constexpr uint32_t kSpeeds = 0x8C, kSpeedsSize = 0x18, kTurretTilt = 0xB4, kTurretTurn = 0xB8, kParts = 0xC0, kDriver = 0xCC,
                   kTurning = 0xD4, kDamaged = 0xD8, kEngine = 0xE8, kHelicopter = 0xF2;
// a hit in its list, a round's data
constexpr uint32_t kNextHit = 0x04, kDamage = 0x08, kHitFlags = 0x45, kHitRound = 0x4C, kShooter = 0x24;
constexpr uint32_t kPlayers = 0x1F6654;
constexpr uint32_t kBlowUp = 0x26A00, kPutParts = 0x26220, kPlayAt = 0xCB8C0, kStopSound = 0xCB9A0, kFindRoom = 0x21110, kRooms = 0x1F6674;

struct Pose {
    int64_t time;
    float at[3], up[3], ahead[3], turn, tilt;
};
struct Shared {
    bool theirs = false;  // another copy decides over it: it is only shown here
    uint16_t driver = lan::kNoOne;
    std::deque<Pose> poses;
    float lag = 50, jitter = 15, delay = 100;  // ms, as lan.cpp's of the players
    int64_t heard = 0;
    Vehicle last{};
    int64_t entered = 0;  // one of our players did, 0 while none drives it
    int64_t blown_up = 0;  // a guest's own, until the host knows
    bool known = false;    // the host has told of it
};
std::array<Shared, lan::kMostVehicles> g_shared;
bool g_as_told = false;  // blown up as another copy has it

int IndexOf(uint32_t vehicle) {
    for (int i = 0; vehicle && i < std::min<int>(G<int16_t>(kCount), int(lan::kMostVehicles)); i++)
        if (R32(kList + uint32_t(i) * 4) == vehicle) return i;
    return -1;
}

int16_t& StateOf(uint32_t vehicle) { return G<int16_t>(vehicle + kState); }
bool OursDrives(uint32_t vehicle) { return StateOf(vehicle) == kDriven || StateOf(vehicle) == kEntered; }

Vehicle Told(uint32_t vehicle, int index) {
    Vehicle v{};
    v.index = uint8_t(index);
    v.state = StateOf(vehicle) == kGone ? Vehicle::Gone : OursDrives(vehicle) ? Vehicle::Driven : Vehicle::Idle;
    v.peer = v.local = lan::kNobody;
    v.time = uint32_t(lan::Clock());
    if (v.state == Vehicle::Driven) {
        const uint16_t key = game::LanKeyOf(R32(kPlayers + uint32_t(G<int16_t>(vehicle + kPlayer)) * 4));
        v.peer = uint8_t(key >> 8), v.local = uint8_t(key);
    }
    const uint32_t data = R32(vehicle + kData);
    for (uint32_t i = 0; i < 3; i++) {
        v.at[i] = G<float>(vehicle + kPlace + i * 4);
        v.up[i] = int16_t(std::clamp(G<float>(vehicle + kUp + i * 4), -1.0f, 1.0f) * 32767);
        v.ahead[i] = int16_t(std::clamp(G<float>(vehicle + kAhead + i * 4), -1.0f, 1.0f) * 32767);
    }
    v.turret_turn = G<float>(data + kTurretTurn);
    v.turret_tilt = G<float>(data + kTurretTilt);
    return v;
}

void Keep(Shared& s, const Vehicle& v) {
    constexpr size_t kKept = 32;
    constexpr int64_t kClockSetBack = 1500;  // ms
    s.heard = lan::Clock();
    s.last = v;
    if (!s.poses.empty() && int64_t(v.time) <= s.poses.back().time) {
        if (s.poses.back().time - int64_t(v.time) < kClockSetBack) return;
        s.poses.clear();
    }
    Pose p{int64_t(v.time), {}, {}, {}, v.turret_turn, v.turret_tilt};
    for (int i = 0; i < 3; i++) p.at[i] = v.at[i], p.up[i] = v.up[i] / 32767.0f, p.ahead[i] = v.ahead[i] / 32767.0f;
    s.poses.push_back(p);
    if (s.poses.size() > kKept) s.poses.pop_front();
    const float lag = float(s.heard - int64_t(v.time));
    if (lag < -100 || lag > 2000) return;
    s.jitter += (std::abs(lag - s.lag) - s.jitter) / 16;
    s.lag += (lag - s.lag) / 16;
    s.delay += std::clamp(std::clamp(s.lag + 3 * s.jitter + 33, 60.0f, 350.0f) - s.delay, -1.5f, 1.5f);
}

// where it was a moment ago, between two places told
Pose PoseNow(const Shared& s) {
    constexpr int64_t kMostGuess = 150;  // ms past the newest
    constexpr float kFar = 8, kPi = 3.14159265f;  // metres: put there anew
    const int64_t time = lan::Clock() - int64_t(s.delay);
    size_t after = 0;
    while (after < s.poses.size() && s.poses[after].time < time) after++;
    if (after == 0 || s.poses.size() < 2) return after == 0 ? s.poses.front() : s.poses.back();
    const size_t to = std::min(after, s.poses.size() - 1);
    const Pose &a = s.poses[to - 1], &b = s.poses[to];
    if (std::hypot(a.at[0] - b.at[0], a.at[1] - b.at[1], a.at[2] - b.at[2]) > kFar) return time < b.time ? a : b;
    const float part = float(std::min(time, b.time + kMostGuess) - a.time) / float(std::max<int64_t>(1, b.time - a.time));
    Pose p = b;
    for (int i = 0; i < 3; i++) {
        p.at[i] = std::lerp(a.at[i], b.at[i], part);
        p.up[i] = std::lerp(a.up[i], b.up[i], std::min(part, 1.0f));
        p.ahead[i] = std::lerp(a.ahead[i], b.ahead[i], std::min(part, 1.0f));
    }
    p.turn = a.turn + std::remainder(b.turn - a.turn, 2 * kPi) * std::min(part, 1.0f);
    p.tilt = std::lerp(a.tilt, b.tilt, std::min(part, 1.0f));
    return p;
}

void Put(uint32_t vehicle, const Pose& p) {
    const uint32_t data = R32(vehicle + kData);
    const float *u = p.up, *f = p.ahead;
    const float along = std::hypot(f[0], f[1], f[2]);
    float right[3] = {u[1] * f[2] - u[2] * f[1], u[2] * f[0] - u[0] * f[2], u[0] * f[1] - u[1] * f[0]};
    const float across = std::hypot(right[0], right[1], right[2]);
    if (along > 0.1f && across > 0.1f) {
        float ahead[3];
        for (int i = 0; i < 3; i++) ahead[i] = f[i] / along, right[i] /= across;
        const float up[3] = {ahead[1] * right[2] - ahead[2] * right[1], ahead[2] * right[0] - ahead[0] * right[2],
                             ahead[0] * right[1] - ahead[1] * right[0]};
        for (uint32_t i = 0; i < 3; i++) {
            G<float>(vehicle + kRows + i * 4) = right[i];
            G<float>(vehicle + kUp + i * 4) = up[i];
            G<float>(vehicle + kAhead + i * 4) = ahead[i];
        }
    }
    for (uint32_t i = 0; i < 3; i++) G<float>(vehicle + kPlace + i * 4) = G<float>(vehicle + kPosition + i * 4) = p.at[i];
    G<float>(data + kTurretTurn) = p.turn;
    G<float>(data + kTurretTilt) = p.tilt;
    G<uint8_t>(vehicle + kFlags) |= kMoved;
}

void Quiet(X86Context& ctx, uint32_t data) {
    if (const uint32_t engine = R32(data + kEngine)) kernel::CallGuest(ctx, kStopSound, {engine});
    W32(data + kEngine, 0);
}

// from here on another copy's player drives it
void DrivenThere(X86Context& ctx, uint32_t vehicle, int index, uint16_t driver) {
    constexpr uint32_t kTankSound = 0x60A, kHelicopterSound = 0x10B, kLoud = 0x42C80000, kSofter = 0x41C80000, kOwnReach = 0xBF800000;
    Shared& s = g_shared[size_t(index)];
    const uint32_t data = R32(vehicle + kData);
    const bool flies = G<uint8_t>(data + kHelicopter) != 0;
    s.theirs = true;
    s.driver = driver;
    StateOf(vehicle) = kElsewhere;
    Quiet(ctx, data);
    W32(data + kEngine, kernel::CallGuest(ctx, kPlayAt, {flies ? kHelicopterSound : kTankSound, vehicle + kPosition, flies ? kSofter : kLoud,
                                                         kOwnReach, kOwnReach, 0, 0, 0}));
    LOGR("lan: vehicle %d is driven by %u:%u", index, driver >> 8, driver & 0xFF);
}

// as another copy has it, or as its driver is gone
void BlowUp(X86Context& ctx, uint32_t vehicle, int index, uint16_t driver) {
    LOGR("lan: vehicle %d blows up", index);
    if (!OursDrives(vehicle)) W32(R32(vehicle + kData) + kDriver, game::LanCharacter(driver));  // whose doing it is
    g_as_told = true;
    kernel::CallGuest(ctx, kBlowUp, {vehicle});
    g_as_told = false;
    Shared& s = g_shared[size_t(index)];
    s.driver = lan::kNoOne;
    s.poses.clear();
}

void HostShares(X86Context& ctx) {
    constexpr int64_t kLost = 3000;  // ms
    const std::vector<Vehicle> heard = lan::Vehicles();
    std::vector<Vehicle> all;
    for (int i = 0; i < std::min<int>(G<int16_t>(kCount), int(lan::kMostVehicles)); i++) {
        const uint32_t vehicle = R32(kList + uint32_t(i) * 4);
        if (!vehicle) continue;
        Shared& s = g_shared[size_t(i)];
        for (const Vehicle& v : heard) {
            if (v.index != i) continue;
            const uint16_t driver = lan::Key(v.peer, v.local);
            if (v.state == Vehicle::Driven && StateOf(vehicle) == kIdle && game::LanCharacter(driver)) {
                s.poses.clear();
                DrivenThere(ctx, vehicle, i, driver);
            }
            const bool same = s.theirs && s.driver == driver;
            if (v.state == Vehicle::Driven && same) Keep(s, v);
            if (v.state == Vehicle::Gone && (same || StateOf(vehicle) == kIdle)) BlowUp(ctx, vehicle, i, driver);
        }
        if (StateOf(vehicle) == kElsewhere && (lan::Clock() - s.heard > kLost || lan::HasLeft(uint8_t(s.driver >> 8)))) {
            LOGR("lan: nothing more is heard of vehicle %d's driver", i);
            BlowUp(ctx, vehicle, i, s.driver);
        }
        if (StateOf(vehicle) != kElsewhere) s.theirs = false;
        if (s.theirs && s.poses.empty()) continue;
        all.push_back(s.theirs ? s.last : Told(vehicle, i));
    }
    lan::SetVehicles(all);
}

void GuestShares(X86Context& ctx) {
    constexpr int64_t kPatience = 1500, kTellFor = 3000;  // ms: for the host to hear of what we did
    const std::vector<Vehicle> hosts = lan::Vehicles();
    const int64_t now = lan::Clock();
    std::vector<Vehicle> own;
    for (int i = 0; i < std::min<int>(G<int16_t>(kCount), int(lan::kMostVehicles)); i++) {
        const uint32_t vehicle = R32(kList + uint32_t(i) * 4);
        if (!vehicle) continue;
        Shared& s = g_shared[size_t(i)];
        const auto found = std::ranges::find_if(hosts, [&](const Vehicle& v) { return v.index == i; });
        const Vehicle* host = found == hosts.end() ? nullptr : &*found;
        const uint16_t driver = host && host->state == Vehicle::Driven ? lan::Key(host->peer, host->local) : lan::kNoOne;
        const uint32_t data = R32(vehicle + kData);
        if (OursDrives(vehicle)) {
            s.theirs = false;
            s.poses.clear();
            if (!s.entered) s.entered = now;
            const Vehicle told = Told(vehicle, i);
            const bool taken = host && (host->state == Vehicle::Gone || (host->state == Vehicle::Driven && driver != lan::Key(told.peer, told.local)));
            if (!taken || now - s.entered < kPatience) {
                own.push_back(told);
                continue;
            }
            LOGR("lan: vehicle %d was another's first", i);
            BlowUp(ctx, vehicle, i, lan::kNoOne);
            s.blown_up = 0;
        }
        s.entered = 0;
        if (s.blown_up) {
            if ((host && host->state == Vehicle::Gone) || now - s.blown_up > kTellFor) {
                s.blown_up = 0;
            } else {
                Vehicle gone = Told(vehicle, i);
                gone.peer = lan::Me(), gone.local = uint8_t(s.driver);
                gone.state = Vehicle::Gone;
                own.push_back(gone);
                continue;
            }
        }
        if (!host || (driver != lan::kNoOne && driver >> 8 == lan::Me())) continue;
        const bool first = !s.known;
        s.known = s.theirs = true;
        if (host->state == Vehicle::Gone) {
            if (StateOf(vehicle) != kGone && first) StateOf(vehicle) = kGone;  // long before we came
            else if (StateOf(vehicle) != kGone) BlowUp(ctx, vehicle, i, s.driver);
            G<int16_t>(vehicle + kPlayer) = kGoneFor;  // until the host's is back
            continue;
        }
        if (driver != lan::kNoOne && (StateOf(vehicle) != kElsewhere || s.driver != driver)) {
            if (StateOf(vehicle) == kGone) s.poses.clear();
            DrivenThere(ctx, vehicle, i, driver);
        } else if (driver == lan::kNoOne && StateOf(vehicle) != kIdle) {
            LOGR("lan: vehicle %d stands idle", i);
            Quiet(ctx, data);
            s.poses.clear();
            s.driver = lan::kNoOne;
            StateOf(vehicle) = kIdle;
            G<int16_t>(vehicle + kPlayer) = 0;
            G<float>(data + kDamaged) = 0;
        }
        Keep(s, *host);
    }
    lan::SetVehicles(own);
}

// our players' shots at one that is another copy's to count
void SendHits(uint32_t vehicle, int index) {
    int count = 0;
    for (uint32_t node = R32(vehicle + kHitList); node && count < 64; node = R32(node + kNextHit), count++) {
        const uint32_t round = R32(node + kHitRound);
        const float damage = G<float>(node + kDamage);
        if (!round || G<uint8_t>(round + kType) != kRoundType || G<uint8_t>(node + kHitFlags) & 2 || !(damage > 0)) continue;
        const uint32_t shooter = R32(R32(round + kData) + kShooter);
        const uint16_t by = game::LanPuppet(shooter) ? lan::kNoOne : game::LanKeyOf(shooter);
        if (by == lan::kNoOne) continue;
        lan::Event hit{};
        hit.kind = lan::Kind::VehicleHit;
        hit.victim_peer = hit.victim_local = lan::kNobody;
        hit.by_peer = uint8_t(by >> 8), hit.by_local = uint8_t(by);
        hit.data[0] = uint8_t(index);
        std::memcpy(hit.data + 4, &damage, sizeof damage);
        lan::Send(hit);
        G<float>(node + kDamage) = 0;
    }
}

}  // namespace

void game::ShareVehicles(X86Context& ctx) {
    if (lan::Hosting()) HostShares(ctx);
    else GuestShares(ctx);
}

void game::ForgetLanVehicles() {
    g_shared = {};
    lan::SetVehicles({});
}

void game::TakeVehicleHit(const lan::Event& hit) {
    constexpr float kMostDamage = 10000;
    const int index = hit.data[0];
    float damage;
    std::memcpy(&damage, hit.data + 4, sizeof damage);
    if (index >= std::min<int>(G<int16_t>(kCount), int(lan::kMostVehicles)) || !(damage > 0 && damage <= kMostDamage)) return;
    const uint32_t vehicle = R32(kList + uint32_t(index) * 4);
    if (!vehicle || g_shared[size_t(index)].theirs || StateOf(vehicle) == kGone) return;
    G<float>(R32(vehicle + kData) + kDamaged) += damage;  // its next frame sees whether that is too much
    LOGR("lan: vehicle %d hit by %u:%u for %.1f", index, hit.by_peer, hit.by_local, damage);
}

uint32_t game::LanVehicleOf(uint32_t character) {
    const uint16_t key = LanKeyOf(character);
    for (size_t i = 0; key != lan::kNoOne && i < g_shared.size(); i++)
        if (const uint32_t vehicle = R32(kList + uint32_t(i) * 4);
            g_shared[i].driver == key && int(i) < G<int16_t>(kCount) && StateOf(vehicle) == kElsewhere)
            return vehicle;
    return 0;
}

uint16_t game::LanVehicleSound(uint32_t vehicle, uint32_t weapon) {
    constexpr uint32_t kGun = 0x60;  // its record, where both have a rocket's of their own
    const bool flies = G<uint8_t>(R32(vehicle + kData) + kHelicopter) != 0;
    return weapon == kGun ? (flies ? 0x5DF : 0x10A) : (flies ? 0x10C : 0x40C);
}

// one blows up, cdecl (vehicle)
X86_EXTERN_FUNC(__imp__sub_00026A00);
X86_FUNC(sub_00026A00) {
    const uint32_t vehicle = R32(ctx.esp + 4);
    const int index = game::LanMatchOn() ? IndexOf(vehicle) : -1;
    if (index < 0 || g_as_told) return __imp__sub_00026A00(ctx, base);
    Shared& s = g_shared[size_t(index)];
    if (s.theirs) return kernel::Return(ctx, 0, 0);  // when it does so there
    if (lan::Guest() && OursDrives(vehicle)) {
        s.blown_up = lan::Clock();
        s.driver = game::LanKeyOf(R32(kPlayers + uint32_t(G<int16_t>(vehicle + kPlayer)) * 4));
    }
    __imp__sub_00026A00(ctx, base);
}

void game::VehicleFrame(X86Context& ctx, uint8_t* base, uint32_t vehicle, void (*original)(X86Context&, uint8_t*)) {
    const int index = game::LanMatchOn() ? IndexOf(vehicle) : -1;
    if (index < 0 || !g_shared[size_t(index)].theirs || g_shared[size_t(index)].poses.empty() || StateOf(vehicle) == kGone || OursDrives(vehicle))
        return original(ctx, base);
    const uint32_t data = R32(vehicle + kData);
    const Pose pose = PoseNow(g_shared[size_t(index)]);
    const int16_t state = StateOf(vehicle);
    Put(vehicle, pose);
    std::memset(&G<uint8_t>(data + kSpeeds), 0, kSpeedsSize);
    G<float>(data + kTurning) = 0;
    StateOf(vehicle) = kIdle;  // no controls, but for the rest as ever
    original(ctx, base);
    StateOf(vehicle) = state;
    if (!G<uint8_t>(data + kHelicopter)) Put(vehicle, pose);  // it fell a little
    const X86Context keep = ctx;
    kernel::CallGuest(ctx, kFindRoom, {vehicle, 0, R32(kRooms)});
    for (uint32_t i = 0; i < 2; i++)  // its turret and gun, or its rotors
        if (const uint32_t part = R32(data + kParts + i * 4); part && R32(part + kRoom) != R32(vehicle + kRoom)) kernel::CallGuest(ctx, kFindRoom, {part, 0, R32(kRooms)});
    ctx = keep;
}

// what it met on its way and what hit it, cdecl (vehicle); a tank's turret after that
X86_EXTERN_FUNC(__imp__sub_00027D40);
X86_FUNC(sub_00027D40) {
    const uint32_t vehicle = R32(ctx.esp + 4);
    const int index = game::LanMatchOn() ? IndexOf(vehicle) : -1;
    if (index < 0 || StateOf(vehicle) == kGone) return __imp__sub_00027D40(ctx, base);
    if (g_shared[size_t(index)].theirs) {
        SendHits(vehicle, index);
        const uint32_t data = R32(vehicle + kData);
        const X86Context keep = ctx;
        ctx.esi = data;
        if (!G<uint8_t>(data + kHelicopter)) kernel::CallGuest(ctx, kPutParts, {vehicle});
        ctx = keep;
        return kernel::Return(ctx, 0, 0);
    }
    int count = 0;
    for (uint32_t node = R32(vehicle + kHitList); node && count < 64; node = R32(node + kNextHit), count++) {
        const uint32_t round = R32(node + kHitRound);  // one made again here: its hit comes from the network
        if (round && G<uint8_t>(round + kType) == kRoundType && game::LanPuppet(R32(R32(round + kData) + kShooter))) G<float>(node + kDamage) = 0;
    }
    __imp__sub_00027D40(ctx, base);
}

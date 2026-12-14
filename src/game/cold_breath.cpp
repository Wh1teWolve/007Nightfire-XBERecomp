// Breath in the cold. In missions the enemies breathe out small clouds wherever it snows and no roof is over them
// (0x68DB0, from a character's update 0x3F5F0). Bond has none where he is seen from outside, and a match has none at
// all: no multiplayer map has falling snow. The same cloud, at the same pace, is made here for both, at the mouth of the
// figure as it was last posed.
//
// The game times a breath by the count of frames over the rate (0x17C0F4), one cloud where nothing is left. That rate is
// the one the frames really come at here (frame_rate.cpp), another each frame, so most clouds were missed. All breathe
// by seconds of play instead, the enemies too.
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "common/guest_call.h"
#include "common/save_keep.h"
#include "game/bones.h"
#include "game/cold_breath.h"
#include "game/fpsfixes/step.h"
#include "game/pc_maps.h"

namespace {

using namespace bones;

constexpr uint32_t kMatch = 0x260018;
constexpr uint32_t kLevel = 0x1F658C;
constexpr uint32_t kCutscene = 0x1F6678;
constexpr uint32_t kColdLevels[] = {0x07000024, 0x07000029, 0x0700004B};  // Skyrail, Snow Blind, Ravine
constexpr uint32_t kColdPcMaps[] = {3, 11};                               // Romania, Austria (pc_maps.cpp)

constexpr uint32_t kWeather = 0x1F64AC;
constexpr uint32_t kWeatherKind = 0x3F;  // byte, 0 snow
constexpr uint32_t kRoomFlags = 0x3C;
constexpr uint32_t kIndoors = 0x10000000;
constexpr uint32_t kRoomSeen = 0x90;  // byte

constexpr uint8_t kActor = 0;  // a cutscene's (0xC31B0), whose data is the cutscene's and has no health

constexpr uint32_t kHead = 5;
constexpr float kMouthAhead = 0.12f;  // of the head bone, as 0x3F7AF has it

// the cloud. The game's (0x68E44) sets out at a metre a second, grows from 0.05 to 0.1 in size and is gone in 40 steps,
// which is small and soon over. Its kind of particle is slowed by 0.95 times the rate over 60 each frame (0xCD5DC): above
// 63 fps that speeds it up, and it shot away from the mouth.
constexpr uint32_t kMakeParticle = 0xCD140;
constexpr uint32_t kCloud = 0x200021D;
constexpr float kAhead = 0.05f, kFrom = 0.06f, kTo = 0.3f;
constexpr float kAway = 0.7f, kRise = 0.12f;  // metres a second as it sets out
constexpr float kSlows = 0.95f;  // of its speed left after a step
constexpr uint32_t kColour = 0xFFFFFF90, kLastColour = 0xFFFFFF01, kSteps = 130;  // 60 a second
constexpr float kCloudsASecond = 8;
constexpr float kBreathSeconds = 2, kOut = 2 / 3.0f;  // in and out, and the seconds of it out
constexpr uint32_t kSeenBy = 0xD4;  // ushort, an object's: a bit a player whose view shows it

constexpr float kSky = 25;  // metres over the mouth: nothing in between is the open, nor is a level's invisible lid
constexpr uint32_t kNotSeen = 6;  // frames

struct Face {
    V mouth, way;
    uint32_t frame;
};
std::unordered_map<uint32_t, Face> g_faces;      // by object
std::unordered_map<uint32_t, uint32_t> g_theirs;  // the frame the game last had an object breathe by itself
std::unordered_map<uint32_t, uint32_t> g_clouds;  // the last cloud each object's breath came to
std::unordered_set<uint32_t> g_in_air;  // the particles that are breath
save::Keep g_keep{g_faces, g_theirs, g_clouds, g_in_air};

// seconds of play
double Clock() {
    static double clock = 0;
    static uint32_t last = 0;
    uint32_t frame = R32(game::kFrameCount);
    if (std::exchange(last, frame) != frame) clock += std::clamp(G<float>(game::kFrameTime), 0.0f, 0.1f);
    return clock;
}

// whether an object breathes a cloud this frame, each in its own time
bool CloudDue(uint32_t object) {
    double at = Clock() + (object >> 4 & 0xFF) * 0.11;
    if (std::fmod(at, double(kBreathSeconds)) >= kOut) return false;
    uint32_t cloud = uint32_t(at * kCloudsASecond);
    auto [it, first] = g_clouds.try_emplace(object, cloud);
    return first || std::exchange(it->second, cloud) != cloud;
}

bool ColdMatch() {
    if (!R32(kMatch)) return false;
    if (uint32_t pc = game::PcMapNumber()) return std::ranges::find(kColdPcMaps, pc) != std::end(kColdPcMaps);
    return std::ranges::find(kColdLevels, R32(kLevel)) != std::end(kColdLevels);
}

bool Snows() {
    uint32_t weather = R32(kWeather);
    return weather && !G<uint8_t>(weather + kWeatherKind);
}

uint32_t RoomAt(X86Context& ctx, uint32_t object, V at) {
    constexpr uint32_t kRoomHas = 0x20B70, kFindRoom = 0x20C30, kRooms = 0x1F6674;  // cdecl (place, room)
    static const uint32_t place = mem::AllocSystem(sizeof(V));
    G<V>(place) = at;
    uint32_t room = R32(object + kRoom);
    if (room && kernel::CallGuest(ctx, kRoomHas, {place, room}) & 0xFF) return room;
    if (!R32(kRooms)) return room;
    uint32_t found = kernel::CallGuest(ctx, kFindRoom, {place, R32(kRooms)});
    return found ? found : room;
}

bool Roofed(X86Context& ctx, uint32_t object, V at) {
    Hit over = Ray(ctx, object, at, at + kUp * kSky, kLevelOnly);
    return over.met && over.material;
}

bool Breathes(uint32_t object) {
    uint8_t type = G<uint8_t>(object + kObjectType);
    if (type == kActor) return R32(kCutscene) != 0;
    uint32_t data = R32(object + kObjectData);
    if (!data || (type != kPlayer && type != kCharacter)) return false;
    return G<float>(data + (type == kPlayer ? kPlayerHealth : kHealth)) > 0;
}

void Puff(X86Context& ctx, uint32_t object, uint32_t room, const Face& face) {
    static const uint32_t scratch = mem::AllocSystem(sizeof(V) * 2);
    constexpr uint32_t kWay = sizeof(V);
    G<V>(scratch) = face.mouth + face.way * kAhead;
    G<V>(scratch + kWay) = face.way * kAway + kUp * kRise;
    uint32_t cloud = kernel::CallGuest(ctx, kMakeParticle,
                                       {room, scratch, 0, scratch + kWay, game::Bits(kFrom), game::Bits(kTo), kCloud, 0,
                                        kColour, kLastColour, kSteps});
    // not in the eyes of the one who breathes
    if (cloud) G<uint16_t>(cloud + kSeenBy) = G<uint16_t>(object + kSeenBy);
    if (cloud) g_in_air.insert(cloud);
}

}  // namespace

bool game::Cold() { return ColdMatch() || (!R32(kMatch) && Snows()); }

void game::NoteFace(uint32_t object, uint32_t instance) {
    M head = Load(R32(instance + kWorld) + kHead * kMatrixSize);
    V way = Unit(head.r[2]);
    if (!Finite(head.t) || !Finite(way) || !Breathes(object)) return;
    g_faces[object] = {head.t + way * kMouthAhead, way, R32(kFrameCount)};
}

void game::ForgetFace(uint32_t object) {
    g_faces.erase(object);
    g_theirs.erase(object);
    g_clouds.erase(object);
}

void game::ForgetCloud(uint32_t particle) { g_in_air.erase(particle); }

void game::SlowCloud(uint32_t particle) {
    if (!g_in_air.contains(particle)) return;
    uint32_t velocity = R32(particle + kObjectData);
    float theirs = kSlows * G<float>(game::kRateOver60);
    if (theirs > 0) G<V>(velocity) = G<V>(velocity) * (std::pow(kSlows, G<float>(game::kStepScale)) / theirs);
}

void game::BreatheInTheCold(X86Context& ctx) {
    static uint32_t last = 0;
    uint32_t frame = R32(kFrameCount);
    if (frame == last) return;  // paused
    last = frame;
    if (!Cold()) {
        g_faces.clear();
        g_theirs.clear();
        g_clouds.clear();
        g_in_air.clear();
        return;
    }
    bool match = R32(kMatch);
    for (auto it = g_faces.begin(); it != g_faces.end();) {
        auto [object, face] = *it;
        if (frame - face.frame > kNotSeen) {
            it = g_faces.erase(it);
            continue;
        }
        ++it;
        // in missions only Bond, who is a character like the others in a cutscene
        if (!match && G<uint8_t>(object + kObjectType) != kPlayer && !R32(kCutscene)) continue;
        if (!match && !(G<uint16_t>(object + kSeenBy) & 1)) continue;  // he looks out of his own eyes
        if (auto theirs = g_theirs.find(object); theirs != g_theirs.end() && frame - theirs->second <= kNotSeen) continue;
        if (!Breathes(object)) continue;
        uint32_t room = RoomAt(ctx, object, face.mouth);
        if (!room || !G<uint8_t>(room + kRoomSeen)) continue;
        if (match ? Roofed(ctx, object, face.mouth) : (R32(room + kRoomFlags) & kIndoors) != 0) continue;
        if (CloudDue(object)) Puff(ctx, object, room, face);
    }
}

// the game's own breath, cdecl (mouth, way, room, a number that sets one apart from another), each frame
X86_EXTERN_FUNC(__imp__sub_00068DB0);
X86_FUNC(sub_00068DB0) {
    constexpr uint32_t kFromPlayer = 0xADA45;
    uint32_t object = R32(ctx.esp) == kFromPlayer ? ctx.edi : ctx.ebp;
    g_theirs[object] = R32(game::kFrameCount);
    if (!Snows()) return __imp__sub_00068DB0(ctx, base);
    uint32_t mouth = R32(ctx.esp + 4), way = R32(ctx.esp + 8), room = R32(ctx.esp + 12);
    if (room && G<uint8_t>(room + kRoomSeen) && !(R32(room + kRoomFlags) & kIndoors) && CloudDue(object)) {
        X86Context before = ctx;
        Puff(ctx, object, room, {G<V>(mouth), G<V>(way), 0});
        ctx = before;
    }
    ctx.esp += 4;
}

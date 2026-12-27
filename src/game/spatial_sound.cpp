// 3D SOUND's look at the world round the listener, once a frame, for the mixer (src/dsound/dsound.cpp). From 007
// Nightfire Remastered's audio3d.cpp (MIT, third_party/nightfire_remastered), through the game's rays past player 1 in
// its room, walls of the level alone (no crates or furniture):
//  - the room: every 4th frame thirteen rays from the listener, up, four ways up at 45 degrees and eight ways level,
//    kReach long. Indoor is how much is roofed (the ray up most, the slanted ones the rest), the size the mean of all
//    thirteen's lengths (a miss kReach); eased, for the reverb, longer the bigger.
//  - walls: each frame up to kPerFrame of the playing 3D voices in turn, two rays from the listener to the voice (one
//    0.6 higher at both ends, round a low wall): each that meets a wall short of it muffles it by half. Not a sound the game gives
//    a distance alone (rain, wind): it keeps those straight ahead of the camera, so the wall would be whatever it faces.
// The sound's places are the world's with z turned round (DirectSound's axes), turned back for the rays. Out of play
// (no player 1) the room is none, so the menus stay dry; with more than one player on this screen, whose ears the
// game's listener is is not this one's to say, so no room and no walls either.
#include "game/spatial_sound.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "common/options.h"
#include "dsound/dsound.h"
#include "game/bones.h"

namespace {

using bones::V;
using kernel::R32;

constexpr uint32_t kPlayer1 = 0x1F6654;
constexpr uint32_t kMultiplayer = 0x260018, kHumans = 0x260044;  // a match, and how many play on this screen
constexpr float kReach = 40.0f;  // the room rays' length, metres
constexpr size_t kPerFrame = 6;  // voices looked at for walls each frame

// the game's playing sounds: a list, each with its description and up to ten samples, whose numbers lead to voices
constexpr uint32_t kSounds = 0x298A4C;                       // the first, the next at +0
constexpr uint32_t kSoundSamples = 0x14, kSamples = 10;      // -1 for none
constexpr uint32_t kSoundAbout = 0x24C;                      // the description
constexpr uint32_t kAboutPlace = 4;                          // 0 none, 1 a distance alone, 3 at the ear
constexpr uint32_t kSample = 0x27AA28, kSampleSize = 12;     // whether it is a tune's, then its voice's number or the tune
constexpr uint32_t kTuneVoice = 0x298A80, kTuneSize = 0x3FC;
constexpr uint32_t kVoice = 0x2AE8C0, kVoiceSize = 0x40, kVoices = 0x40;  // the DirectSound buffer first

// the voices whose place is only a distance put ahead of the camera (0xC5760)
void Unplaced(std::vector<uint32_t>& out) {
    out.clear();
    int left = 1000;
    for (uint32_t sound = R32(kSounds); sound && left > 0; sound = R32(sound), left--) {
        uint32_t about = R32(sound + kSoundAbout), place = about ? R32(about + kAboutPlace) : 0;
        if (place != 1 && place != 3) continue;
        for (uint32_t i = 0; i < kSamples; i++) {
            uint32_t sample = R32(sound + kSoundSamples + i * 4);
            if (sample == 0xFFFFFFFF) continue;
            uint32_t at = kSample + sample * kSampleSize, voice = R32(at + 4);
            if (R32(at)) voice = R32(kTuneVoice + voice * kTuneSize);
            if (voice < kVoices) out.push_back(R32(kVoice + voice * kVoiceSize));
        }
    }
}

// how far a ray goes before a wall, kReach when it meets none
float Reach(X86Context& ctx, uint32_t player, V from, V way) {
    bones::Hit h = bones::Ray(ctx, player, from, from + way * kReach, bones::kLevelOnly);
    return h.met ? std::min(bones::Length(h.at - from), kReach) : kReach;
}

// the views at 0x1F661C are all there in a mission too: a match says how many play on the screen
int PlayersOnScreen() { return R32(kMultiplayer) ? int(R32(kHumans)) : 1; }

}  // namespace

void game::SpatialSoundFrame(X86Context& ctx) {
    static float indoor = 0, size = 0;
    static uint32_t frame = 0;
    static size_t next = 0;
    static std::vector<dsound::Source> sources;
    static std::vector<uint32_t> unplaced;
    if (!Opt().spatial_sound) return;
    uint32_t player = R32(kPlayer1);
    float at[3];
    bool listening = dsound::Sources(at, sources);
    bool alone = PlayersOnScreen() <= 1;
    if (!listening || !alone || !player || kernel::G<uint8_t>(player + bones::kObjectType) != bones::kPlayer ||
        !R32(player + bones::kRoom)) {
        indoor = size = 0;
        dsound::SetRoom(0, 0);
        for (const dsound::Source& s : sources) dsound::SetOcclusion(s.id, 0);
        return;
    }
    V ear{at[0], at[1], -at[2]};
    if (!bones::Finite(ear)) return;
    if (frame++ % 4 == 0) {
        constexpr float kSlant = 0.70710678f;
        float up = Reach(ctx, player, ear, {0, 1, 0}), total = up;
        int roofed = 0;
        for (int i = 0; i < 4; i++) {
            float a = float(i) * 1.5707963f;
            float d = Reach(ctx, player, ear, {std::cos(a) * kSlant, kSlant, std::sin(a) * kSlant});
            total += d;
            roofed += d < kReach;
        }
        for (int i = 0; i < 8; i++) {
            float a = float(i) * 0.78539816f;
            total += Reach(ctx, player, ear, {std::cos(a), 0, std::sin(a)});
        }
        float now_indoor = 0.6f * float(up < kReach) + 0.4f * float(roofed) / 4, now_size = total / 13;
        bool first = size <= 0;
        indoor = first ? now_indoor : indoor + (now_indoor - indoor) * 0.3f;
        size = first ? now_size : size + (now_size - size) * 0.3f;
        dsound::SetRoom(indoor, size);
    }
    Unplaced(unplaced);
    std::erase_if(sources, [](const dsound::Source& s) {
        if (std::ranges::find(unplaced, s.id) == unplaced.end()) return false;
        dsound::SetOcclusion(s.id, 0);
        return true;
    });
    for (size_t n = 0; n < std::min(kPerFrame, sources.size()); n++) {
        const dsound::Source& s = sources[next++ % sources.size()];
        V source{s.pos[0], s.pos[1], -s.pos[2]}, lift{0, 0.6f, 0};
        V way = source - ear;
        float dist = bones::Length(way);
        float amount = 0;
        if (bones::Finite(source) && dist > 1.0f && dist < 200.0f) {
            // short of the voice: it is often on (or in) what makes it
            V end = ear + way * ((dist - 0.5f) / dist);
            amount += bones::Ray(ctx, player, ear, end, bones::kLevelOnly).met ? 0.5f : 0.0f;
            amount += bones::Ray(ctx, player, ear + lift, end + lift, bones::kLevelOnly).met ? 0.5f : 0.0f;
        }
        dsound::SetOcclusion(s.id, amount);
    }
}

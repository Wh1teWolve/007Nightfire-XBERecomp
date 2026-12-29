// A person's face has 22 shapes, each with a weight. The game moves a mouth with a talk of its own for each line: a small
// script (0x17160) that starts the sound and an animation of those weights with it. The lines it never plays have no
// talk on the disc, and neither has any line of the PC's, so their speakers stood with their mouths shut.
//
// Here the line's own sample gives the weights, in whatever language it is: the louder, the wider the mouth, each
// syllable with another of the shapes that the game's talks have for speech, and the narrow one where it hisses. They
// are set where the game mixes a face from its layers (0x14C10), so the look in the eyes, the smile and the blinks stay.
#include "game/mouths.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <utility>
#include <vector>

#include "common/save_keep.h"
#include "core/log.h"
#include "game/pc_lines.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kClock = 0x1F65B4, kClockRate = 0x17C0F4;  // still in the pause menu; its steps in a second

// an object, and a person's data
constexpr uint32_t kFirstObject = 0x1DF34C, kNext = 0x14, kPlace = 0x24, kData = 0xBC, kType = 0xDB;
constexpr uint8_t kPerson = 2;
constexpr uint32_t kMostObjects = 4096;
constexpr uint32_t kHealth = 0x90, kTalk = 0x438;  // the talk of the game's own that plays

// the requests for sounds
constexpr uint32_t kRequests = 0x29A134, kNextRequest = 4, kAskedPlace = 8, kAskedId = 0x24, kAskedState = 0x40;
constexpr uint8_t kOver = 2;
constexpr uint32_t kIdMask = 0xFFFFF, kMostRequests = 256;

// the loaded sound banks: where each one's samples are, its table, the number of its sounds and those, and if it is in
constexpr uint32_t kBanks = 0x279518, kBankSize = 0x24, kBankCount = 150;
constexpr uint32_t kTable = 4, kCount = 8, kPairs = 0xC, kLoaded = 0x10;
constexpr uint32_t kFirstSample = 0x44;                                           // in a sound's part of the table
constexpr uint32_t kRowSize = 0x24, kRowData = 4, kRowFormat = 0x14, kAdpcm = 1;  // of a sample, then its size and rate
constexpr uint32_t kMostSounds = 4096, kLongest = 0x80000;

// a face: the weights in the object's instance, their number in its model
constexpr uint32_t kWeights = 0x38, kShapeCount = 0x2A;
constexpr size_t kSpeech = 10;  // the first ones are for speech, the others for looks
constexpr size_t kOpen = 0, kHiss = 2;
constexpr size_t kVowels[] = {kOpen, 1, 6, kOpen, 5, 3};  // one a syllable
using Shapes = std::array<float, kSpeech>;

constexpr uint32_t kRate = 60;                   // weights in a second
constexpr float kEase = 0.1f;                    // seconds, from the face as it was to the speech and back
constexpr float kReach = 0.6f, kReachUp = 1.8f;  // metres, from a voice to who has it

struct Speech {
    uint32_t object = 0, request = 0, sound = 0, start = 0;
    uint32_t talk = 0;  // the game's, of the line that ours is heard instead of
    float ends = 0;     // seconds after its start, cut short with the sound
    bool over = false;
    std::vector<Shapes> weights;
    Shapes left{};  // what the last frame set
};
std::vector<Speech> g_speeches;
save::Keep g_keep{g_speeches};

struct Sample {
    uint32_t data = 0, size = 0, rate = 0;
};

Sample OfBanks(uint32_t sound) {
    for (uint32_t bank = kBanks; bank < kBanks + kBankCount * kBankSize; bank += kBankSize) {
        if (R32(bank + kLoaded) != 1) continue;
        const uint32_t count = std::min(R32(bank + kCount), kMostSounds), pairs = R32(bank + kPairs);
        for (uint32_t i = 0; pairs && i < count; i++) {
            if ((R32(pairs + i * 8) & kIdMask) != sound) continue;
            const int32_t sample = int32_t(R32(R32(bank + kTable) + R32(pairs + i * 8 + 4) + kFirstSample));
            if (sample < 0) return {};  // read from the disc as it plays
            const uint32_t row = R32(bank) + uint32_t(sample) * kRowSize;
            if (R32(row + kRowFormat) != kAdpcm) return {};
            return {R32(row + kRowData), R32(row + kRowData + 4), R32(row + kRowData + 8)};
        }
    }
    return {};
}

// the console's ADPCM: blocks of a first value whole and 64 more of 4 bits
std::vector<float> Decode(const Sample& sample) {
    static constexpr int kIndex[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
    static constexpr int kSteps[89] = {
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
        118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876,
        963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
        5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086,
        29794, 32767};
    constexpr uint32_t kBlock = 36, kHead = 4;
    std::vector<float> out;
    out.reserve(sample.size / kBlock * 64);
    for (uint32_t block = sample.data; block + kBlock <= sample.data + sample.size; block += kBlock) {
        int at = G<int16_t>(block), index = std::min<int>(G<uint8_t>(block + 2), 88);
        for (uint32_t i = 0; i < (kBlock - kHead) * 2; i++) {
            const int nibble = G<uint8_t>(block + kHead + i / 2) >> (i % 2 * 4) & 15, step = kSteps[index];
            const int move = (step >> 3) + (nibble & 1 ? step >> 2 : 0) + (nibble & 2 ? step >> 1 : 0) + (nibble & 4 ? step : 0);
            at = std::clamp(nibble & 8 ? at - move : at + move, -32768, 32767);
            index = std::clamp(index + kIndex[nibble & 7], 0, 88);
            out.push_back(float(at) / 32768);
        }
    }
    return out;
}

std::vector<Shapes> Weights(const Sample& sample) {
    if (!sample.data || !sample.size || sample.size > kLongest || sample.rate < 4000) return {};
    const std::vector<float> wave = Decode(sample);
    const size_t step = sample.rate / kRate, count = wave.size() / step;
    if (count < 2) return {};

    std::vector<float> loud(count), pitch(count);  // the second in Hz, of how often the wave crosses zero
    for (size_t f = 0; f < count; f++) {
        const size_t from = f * step, to = std::min(from + step * 3 / 2, wave.size());
        float sum = 0;
        uint32_t crossings = 0;
        for (size_t i = from; i < to; i++) {
            sum += wave[i] * wave[i];
            if (i > from && (wave[i] < 0) != (wave[i - 1] < 0)) crossings++;
        }
        loud[f] = std::sqrt(sum / float(to - from));
        pitch[f] = float(crossings) * float(sample.rate) / (2 * float(to - from));
    }
    std::vector<float> sorted = loud;
    std::ranges::sort(sorted);
    const float full = sorted[count * 9 / 10];
    if (full < 0.003f) return {};

    constexpr float kQuiet = 0.08f, kHissing = 2600;
    std::vector<Shapes> sharp(count);
    size_t vowel = 0;
    float peak = 0, low = 0;
    for (size_t f = 0; f < count; f++) {
        const float now = std::min(loud[f] / full, 1.0f);
        // a dip and a rise after it: the next syllable
        if (now > low * 1.5f + 0.1f && low < peak * 0.6f) vowel = (vowel + 1) % std::size(kVowels), peak = low = now;
        if (now > peak) peak = low = now;
        low = std::min(low, now);
        const bool hiss = pitch[f] > kHissing && now > kQuiet;
        sharp[f][kVowels[vowel]] = std::max(now - kQuiet, 0.0f) * (hiss ? 0.3f : 1.0f);
        if (hiss) sharp[f][kHiss] = 0.6f;
    }
    // lips take their time, and are shut at the end
    constexpr int kSoft = 4;
    std::vector<Shapes> out(count + kSoft);
    for (int f = 0; f < int(out.size()); f++)
        for (int d = -kSoft; d <= kSoft; d++) {
            if (f + d < 0 || f + d >= int(count)) continue;
            const float part = float(kSoft + 1 - std::abs(d)) / float((kSoft + 1) * (kSoft + 1));
            for (size_t s = 0; s < kSpeech; s++) out[size_t(f)][s] += sharp[size_t(f + d)][s] * part;
        }
    return out;
}

uint32_t WhoIsAt(uint32_t place) {
    uint32_t found = 0, o = R32(kFirstObject);
    float nearest = kReach;
    for (uint32_t n = 0; o && n < kMostObjects; n++, o = R32(o + kNext)) {
        if (G<uint8_t>(o + kType) != kPerson || !R32(o + kData) || G<float>(R32(o + kData) + kHealth) <= 0) continue;
        if (std::abs(G<float>(o + kPlace + 4) - G<float>(place + 4)) > kReachUp) continue;
        const float away = std::hypot(G<float>(o + kPlace) - G<float>(place), G<float>(o + kPlace + 8) - G<float>(place + 8));
        if (away < nearest) nearest = away, found = o;
    }
    return found;
}

bool Heard(const Speech& speech) {
    uint32_t request = R32(kRequests);
    for (uint32_t n = 0; request && n < kMostRequests; n++, request = R32(request + kNextRequest))
        if (request == speech.request)
            return (R32(request + kAskedId) & kIdMask) == speech.sound && G<uint8_t>(request + kAskedState) < kOver;
    return false;
}

}  // namespace

void game::MouthSays(uint32_t request) {
    const uint32_t now = R32(kClock);
    if (!request) return;
    const uint32_t object = WhoIsAt(request + kAskedPlace), sound = R32(request + kAskedId) & kIdMask;
    // with the ones nobody has seen since, or of a level that is over
    std::erase_if(g_speeches, [&](const Speech& s) {
        return s.object == object || now < s.start || float(now - s.start) > (s.ends + 5) * float(R32(kClockRate));
    });
    if (!object) return;
    const SpokenSample pc = SpokenAsSample(sound);
    Speech speech{object, request, sound, now, R32(R32(object + kData) + kTalk)};
    speech.weights = Weights(pc.data ? Sample{pc.data, pc.size, pc.rate} : OfBanks(sound));
    LOGI("mouths: %X says %X, %zu steps", object, sound, speech.weights.size());
    if (speech.weights.empty()) return;
    speech.ends = float(speech.weights.size()) / float(kRate);
    g_speeches.push_back(std::move(speech));
}

// a face is mixed from its layers, those for its look, its blinks and its talk: the object in eax, its instance in esi,
// (model)
X86_EXTERN_FUNC(__imp__sub_00014C10);
X86_FUNC(sub_00014C10) {
    const uint32_t object = uint32_t(ctx.eax), instance = uint32_t(ctx.esi), model = R32(uint32_t(ctx.esp) + 4);
    __imp__sub_00014C10(ctx, base);
    if (g_speeches.empty()) return;
    const auto speech = std::ranges::find(g_speeches, object, &Speech::object);
    if (speech == g_speeches.end()) return;
    const uint32_t now = R32(kClock), weights = R32(instance + kWeights), data = R32(object + kData);
    if (now < speech->start || !weights || G<uint8_t>(model + kShapeCount) < kSpeech || G<uint8_t>(object + kType) != kPerson || !data) {
        g_speeches.erase(speech);
        return;
    }
    const float at = float(now - speech->start) / float(R32(kClockRate));
    const bool dead = G<float>(data + kHealth) <= 0;
    if (!speech->over && (dead || at >= speech->ends || !Heard(*speech))) speech->over = true, speech->ends = std::min(at, speech->ends);
    // the talk of the line it stands in for may be longer than it, and moves the mouth no more
    if (R32(data + kTalk) != speech->talk) speech->talk = 0;
    if (speech->over && speech->talk && !dead) speech->ends = std::max(speech->ends, at);
    const float left = speech->ends + kEase - at, part = speech->over ? std::clamp(left / kEase, 0.0f, 1.0f) : std::min(at / kEase, 1.0f);
    const size_t step = std::min(size_t(at * float(kRate)), speech->weights.size() - 1);
    for (size_t s = 0; s < kSpeech; s++) {
        float& weight = G<float>(weights + uint32_t(s) * 4);
        const float own = weight == speech->left[s] ? 0 : weight;  // no layer has set it since
        weight = speech->left[s] = own * (1 - part) + speech->weights[step][s] * part;
    }
    if (speech->over && (dead || left <= 0)) g_speeches.erase(speech);
}

// The PC version's lines are not in the console's sound banks, so each is played as a line of the same level that is: the
// game makes that one's request, with its place, reach, volume and mouth, and only the samples (pc_gun_sounds.cpp) and
// the subtitle (exchange_lines.cpp) are the PC's.
#include "game/pc_lines.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "common/resources.h"
#include "common/save_keep.h"
#include "core/log.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using game::PcLine;

constexpr size_t kLines = size_t(PcLine::kCount);
constexpr uint32_t kBlock = 36, kSamplesABlock = 64;  // of the console's ADPCM
constexpr uint32_t kLongest = 0x18000;                // bytes, 7 s at 22050

// for the subtitles
constexpr std::array<const char*, kLines> kWords = {
    "I came with someone else.",
    "Persistent, aren't you?",
    "I hope we'll be seeing more of each other.",
    "Have you any idea what that was worth?",
    "I'll be sweeping up for ages!",
    "That bit of crockery is worth your annual wage!",
    "I found that in a Moroccan bordello!",
    "That was a gift from the Emperor himself!",
    "That piece has been in the family for centuries!",
    "I always despised that piece. Good shot!",
    "Perhaps you would like a sledgehammer?",
    "Can I help you?",
    "May I get you a drink?",
    "Anything for you this evening, sir?",
};

struct Line {
    uint32_t rate = 0;
    std::vector<uint8_t> data;
};

const std::vector<Line>& Lines() {
    static const std::vector<Line> lines = [] {
        std::vector<Line> out;
        std::ifstream in(game::Resource("xray") / "pc_lines.snd", std::ios::binary);
        if (!in) return out;
        const std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        size_t p = 0;
        auto word = [&] {
            uint32_t v = 0;
            if (b.size() - p >= 4) std::memcpy(&v, b.data() + p, 4), p += 4;
            return v;
        };
        const uint32_t mark = word(), count = word();
        for (size_t i = 0; mark == 0x314C4350 && count == kLines && i < kLines; i++) {
            const uint32_t rate = word(), size = word();
            if (!rate || !size || size > kLongest || size > b.size() - p) break;
            out.push_back({rate, {b.begin() + p, b.begin() + p + size}});
            p += size;
        }
        if (out.size() != kLines) out.clear();
        LOGR("pc lines: %zu read", out.size());
        return out;
    }();
    return lines;
}

struct Speaking {
    uint32_t next = 0, now = 0;  // the sound to be asked for, and the one last asked for, as a line of ours; 0 for none
    PcLine next_line{}, line{};
    std::array<uint32_t, 2> place{};  // in the game's memory, by turns: one may still be heard as the next begins
    uint32_t turn = 0, rate = 0, size = 0;
};
Speaking g_speaking;
save::Keep g_keep{g_speaking};

}  // namespace

bool game::HasPcLines() { return !Lines().empty(); }

float game::PcLineSeconds(PcLine line) {
    if (!HasPcLines()) return 0;
    const Line& of = Lines()[size_t(line)];
    return float(of.data.size() / kBlock * kSamplesABlock) / float(of.rate);
}

void game::SpeakNextAs(uint32_t sound, PcLine line) { g_speaking.next = HasPcLines() ? sound : 0, g_speaking.next_line = line; }
void game::ForgetSpeakAs() { g_speaking.next = 0; }
bool game::SpeakAsWaits(uint32_t sound) { return g_speaking.next && g_speaking.next == sound; }

void game::SpokenLineAsked(uint32_t sound) {
    Speaking& s = g_speaking;
    if (SpeakAsWaits(sound)) {
        s.next = 0;
        const uint32_t turn = (s.turn + 1) % uint32_t(s.place.size());
        uint32_t& place = s.place[turn];
        if (!place) place = mem::AllocContiguous(kLongest, 0, 0xFFFFFFFF, 4);
        if (!place) return;
        const Line& line = Lines()[size_t(s.next_line)];
        std::ranges::copy(line.data, &kernel::G<uint8_t>(place));
        s.now = sound, s.line = s.next_line, s.turn = turn, s.rate = line.rate, s.size = uint32_t(line.data.size());
        LOGI("pc lines: %u as %X", uint32_t(s.line), sound);
    } else if (s.now == sound) {
        s.now = 0;
    }
}

const char* game::SpokenAsWords(uint32_t sound, float& seconds) {
    if (!g_speaking.now || g_speaking.now != sound) return nullptr;
    seconds = PcLineSeconds(g_speaking.line);
    return kWords[size_t(g_speaking.line)];
}

game::SpokenSample game::SpokenAsSample(uint32_t sound) {
    const Speaking& s = g_speaking;
    if (!s.now || s.now != sound) return {};
    return {s.place[s.turn], s.size, s.rate};
}

// The two Glocks, one in each hand, fire in turn. Each has a firing animation of 21 frames, which moves its own hand and
// keeps the other one at rest, and a shot throws away the one before it: tapped fast, no pistol ever got to the end of its
// kick. Here each hand goes through its own animation, whichever of the two the game plays.
#define NOMINMAX
#include "game/twin_glocks.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <vector>

#include "game/bones.h"
#include "game/fpsfixes/step.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;
using kernel::W32;

constexpr uint32_t kPlayers = 0x1F6654, kController = 0xBC, kHand = 0x778;
constexpr uint32_t kFigure = 0xB8, kFigureAnimation = 0x7C, kFigureInstance = 0x58;
constexpr uint32_t kAnimationMotion = 0x4C, kAnimationId = 0x70, kAnimationFrame = 0x8C, kAnimationFrames = 0xAC;
constexpr uint32_t kKicks[] = {0x6000763, 0x6000765};  // the left hand's and the right one's
constexpr float kFramesASecond = 60;                   // their frames a second
// the hands' skeleton. The instance has each bone's place from its parent's, then each one's turn, four numbers.
constexpr uint32_t kHandBones = 46, kNumbers = kHandBones * 7, kLocal = 0x34, kLocalBytes = 0x88;

bool Left(uint32_t bone) { return (bone >= 1 && bone <= 18) || bone == 37 || bone >= 42; }  // 0 moves in neither

using Pose = std::array<float, kNumbers>;
std::vector<Pose> g_kicks[2];  // by hand, a pose a frame

struct Kick {
    bool plays = false;
    float at = 0, pace = 1;      // in frames from the first, and how much faster than the game's
    Pose shown, from;            // as last drawn, and as the hand was when it had to fire again before its end
    float blends = 0;            // seconds left of the way out of that
};
struct Hands {
    int fires = -1;  // the hand the game's animation is of
    float at = 0;    // that animation's frame
    float since = 0;  // seconds since the last shot
    uint32_t frame = 0;
    Kick kicks[2];
} g_hands[4];

constexpr float kBlends = 0.035f;  // seconds

void Mix(const float* a, const float* b, float part, float* out, uint32_t bone) {
    for (uint32_t i = bone * 3; i < bone * 3 + 3; i++) out[i] = a[i] + (b[i] - a[i]) * part;
    const uint32_t turn = kHandBones * 3 + bone * 4;
    float dot = 0, length = 0;
    for (uint32_t i = turn; i < turn + 4; i++) dot += a[i] * b[i];
    for (uint32_t i = turn; i < turn + 4; i++) {
        out[i] = a[i] + ((dot < 0 ? -b[i] : b[i]) - a[i]) * part;
        length += out[i] * out[i];
    }
    length = std::sqrt(length);
    for (uint32_t i = turn; i < turn + 4 && length > 0; i++) out[i] /= length;
}

// all of an animation's poses, by the game's own reader, from the one it plays
void ReadKick(X86Context& ctx, uint32_t animation, std::vector<Pose>& poses) {
    constexpr uint32_t kReadPose = 0x13E50;  // cdecl (pose out, motion, model or 0 for every bone, frame)
    constexpr uint32_t kMotionBytes = 0x90, kMotionData = 0x74, kMotionFlags = 0x7C, kMotionLast = 0x88;
    constexpr uint32_t kRemembers = 1u << 21;  // where it was in the data, for reading on from there
    const uint32_t motion = R32(animation + kAnimationMotion), frames = G<uint16_t>(animation + kAnimationFrames);
    // as a shot begins it has no data yet
    if (!motion || !R32(motion + kMotionData) || frames < 2 || G<int16_t>(motion + kMotionLast) < int(frames)) return;
    static const uint32_t own = mem::AllocSystem(kMotionBytes), out = mem::AllocSystem(sizeof(Pose));
    for (uint32_t i = 0; i < kMotionBytes; i += 4) W32(own + i, R32(motion + i));
    W32(own + kMotionFlags, R32(own + kMotionFlags) & ~kRemembers);
    const X86Context saved = ctx;
    for (uint32_t frame = 1; frame <= frames; frame++) {
        kernel::CallGuest(ctx, kReadPose, {out, own, 0, std::bit_cast<uint32_t>(float(frame))});
        poses.push_back(G<Pose>(out));
    }
    ctx = saved;
}

// A hand fires. Tapped faster than the animations go, both hurry, each to be done by the time its next shot is due.
void Fire(Hands& h, int hand, float at) {
    constexpr float kEarly = 0.9f;  // no one taps evenly
    const float gap = h.fires >= 0 ? h.since * kFramesASecond * kEarly : 0;  // frames to the next shot, if it is like the last
    for (int i = 0; i < 2; i++) {
        Kick& k = h.kicks[i];
        const float last = float(g_kicks[i].size()) - 1;
        if (i != hand) {
            if (k.plays && gap > 0) k.pace = std::max(k.pace, (last - k.at) / gap);
            continue;
        }
        k.blends = k.plays && k.at < last ? kBlends : 0;
        if (k.blends > 0) k.from = k.shown;
        k.plays = true, k.at = at, k.pace = gap > 0 ? std::max(1.0f, last / (2 * gap)) : 1;
    }
    h.fires = hand, h.since = 0;
}

}  // namespace

void game::PoseTwinGlocks(X86Context& ctx, uint32_t figure, uint32_t instance) {
    Hands* h = nullptr;
    for (uint32_t i = 0; i < 4 && !h; i++) {
        const uint32_t player = R32(kPlayers + i * 4), controller = player ? R32(player + kController) : 0;
        if (controller && R32(controller + kHand) == figure) h = &g_hands[i];
    }
    if (!h || !figure || R32(instance + bones::kMade) & bones::kWorldMade) return;
    const uint32_t body = R32(figure + kFigure), animation = body ? R32(body + kFigureAnimation) : 0;
    const uint32_t id = animation ? R32(animation + kAnimationId) : 0, pose = R32(instance + kLocal);
    const int hand = id == kKicks[0] ? 0 : id == kKicks[1] ? 1 : -1;
    if (hand < 0 || !pose || body + kFigureInstance != instance || G<uint16_t>(instance + kLocalBytes) != sizeof(Pose)) {
        *h = {};
        return;
    }
    if (g_kicks[hand].empty()) ReadKick(ctx, animation, g_kicks[hand]);

    // the frames counted stop while the game is paused, and jump with a level or a quick load
    const uint32_t frame = R32(kFrameCount);
    const float seconds = float(frame - h->frame) * G<float>(kFrameTime);
    if (seconds > 0.25f) *h = {};
    else {
        h->since += seconds;
        for (Kick& k : h->kicks) k.at += seconds * kFramesASecond * k.pace, k.blends -= seconds;
    }
    h->frame = frame;
    const float at = G<float>(animation + kAnimationFrame) - 1;
    if (hand != h->fires || at < h->at) Fire(*h, hand, at);
    h->at = at;

    Pose& now = G<Pose>(pose);
    for (int i = 0; i < 2; i++) {
        Kick& k = h->kicks[i];
        const std::vector<Pose>& poses = g_kicks[i];
        if (!k.plays || poses.empty()) continue;
        k.at = std::min(k.at, float(poses.size()) - 1);
        const size_t from = std::min(size_t(k.at), poses.size() - 2);
        for (uint32_t bone = 1; bone < kHandBones; bone++) {
            if (Left(bone) != (i == 0)) continue;
            Mix(poses[from].data(), poses[from + 1].data(), k.at - float(from), now.data(), bone);
            if (k.blends > 0) Mix(now.data(), k.from.data(), k.blends / kBlends, now.data(), bone);
        }
        k.shown = now;  // its own bones are all that is read of it
    }
}

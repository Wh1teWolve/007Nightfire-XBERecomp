// Crouching on the move. A player's middle is as high over the ground as the animation has it. Crouching and standing up
// play an animation made for someone who stands still, which also moves the player up and down with it: crouching goes
// down to 0.61, then the crouched walk starts at 0.92 in a single frame, and standing up from that walk first rises past
// the standing height and falls back. The view jolted with both. Here the height stays what it was until that animation
// is over for someone who walks, then eases to the walk's, and the player is moved by that alone. A crouched body's
// lowest sphere also reaches 0.1 further down, which threw the player up as they crouched; that is eased too.
#include <cmath>
#include <unordered_map>

#include "common/save_keep.h"
#include "game/crouch_height.h"
#include "game/fpsfixes/step.h"
#include "xdk/hle.h"

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kAnimation = 0xB8, kData = 0xBC, kPosture = 0xD2;  // of the object
constexpr uint32_t kPositionY = 0x28, kLastY = 0xA4;                    // of the object, the second at the last frame's end
constexpr uint32_t kHeight = 0xAC;                                     // of the animation
constexpr uint32_t kMoveAside = 0xC, kMoveAhead = 0x14, kChanging = 0x8F0;  // of the controller: this frame's move, frames
constexpr int16_t kStanding = 0, kCrouching = 4;
constexpr float kCrouchedLower = 0.1f;
constexpr float kEase = 18.0f;        // a second
constexpr float kWalks = 0.02f;       // a 60 fps frame
constexpr float kSettled = 0.002f;
constexpr uint32_t kAway = 4;  // frames

struct Height {
    int16_t posture = kStanding;
    bool easing = false;
    float held = 0;   // what it was as the posture changed
    float over = 0;   // eased
    float lower = 0;  // eased share of a crouched body's lower sphere
    float added = 0;  // to the game's, this frame
    uint32_t frame = 0;
};
std::unordered_map<uint32_t, Height> g_heights;  // by object
save::Keep g_keep{g_heights};

float Step(uint32_t object, float height) {
    int16_t posture = G<int16_t>(object + kPosture);
    uint32_t data = R32(object + kData), frame = R32(game::kFrameCount);
    if (!data || (posture != kStanding && posture != kCrouching)) {
        g_heights.erase(object);
        return height;
    }
    float crouched = posture == kCrouching ? kCrouchedLower : 0.0f;
    auto [found, made] = g_heights.try_emplace(object);
    Height& h = found->second;
    if (made || frame < h.frame || frame - h.frame > kAway) h = {posture, false, height, height, crouched};
    h.frame = frame;
    if (posture != h.posture) {
        h.posture = posture;
        h.easing = true;
        h.held = h.over;
    }
    if (h.easing) {
        float scale = G<float>(game::kStepScale);
        bool changing = G<uint8_t>(data + kChanging) != 0;
        bool walks = std::hypot(G<float>(data + kMoveAside), G<float>(data + kMoveAhead)) > kWalks * scale;
        float before = h.over + h.lower;
        float share = 1 - std::exp(-kEase * scale / 60.0f);
        h.over += ((changing && walks ? h.held : height) - h.over) * share;
        h.lower += (crouched - h.lower) * share;
        // in place of what the animation moved the player by; the fall and the ground come after
        G<float>(object + kPositionY) = G<float>(object + kLastY) + h.over + h.lower - before;
        h.easing = changing || std::abs(height - h.over) > kSettled || std::abs(crouched - h.lower) > kSettled;
    }
    if (!h.easing) {
        h.over = height;
        h.lower = crouched;
    }
    return h.over + h.lower - crouched;
}

}  // namespace

game::SmoothHeight::SmoothHeight(uint32_t object, bool new_frame) {
    uint32_t animation = object ? R32(object + kAnimation) : 0;
    if (!animation) return;
    float height = G<float>(animation + kHeight);
    if (!std::isfinite(height)) return;
    if (new_frame) {
        float smooth = Step(object, height);
        if (auto h = g_heights.find(object); h != g_heights.end()) h->second.added = smooth - height;
    }
    auto h = g_heights.find(object);
    if (h == g_heights.end() || h->second.added == 0) return;
    at_ = animation + kHeight;
    was_ = height;
    G<float>(at_) = height + h->second.added;
}

game::SmoothHeight::~SmoothHeight() {
    if (at_) G<float>(at_) = was_;
}

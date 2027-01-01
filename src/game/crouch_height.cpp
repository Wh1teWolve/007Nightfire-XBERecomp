// Crouching on the move. A player's middle is as high over the ground as the animation has it. Crouching and standing up
// play an animation made for someone who stands still, which also moves the player up and down with it: crouching goes
// down to 0.61, then the crouched walk starts at 0.92 in a single frame, and standing up from that walk first rises past
// the standing height and falls back. The view jolted with both. Here the height stays what it was until that animation
// is over for someone who walks, then eases to the walk's, and the player is moved by that alone. A crouched body's
// lowest sphere also reaches 0.1 further down, which threw the player up as they crouched; that is eased too.
#include <algorithm>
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

// How high a player's eyes are kept while crouched, as the middle's height, by object: a crouched walk's, which is this
// share of the standing one whoever it is
constexpr float kWalkShare = 0.9f;
std::unordered_map<uint32_t, float> g_walks;
save::Keep g_keep_walks{g_walks};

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
    if (posture == kCrouching && h.posture == kStanding && !h.easing) g_walks[object] = h.over * kWalkShare;
    if (posture != h.posture) {
        h.posture = posture;
        h.easing = true;
        h.held = h.over;
    }
    if (h.easing) {
        float scale = G<float>(game::kStepScale);
        bool changing = G<uint8_t>(data + kChanging) != 0;
        bool walks = std::hypot(G<float>(data + kMoveAside), G<float>(data + kMoveAhead)) > kWalks * scale;
        // standing up alone is brought down by the lower sphere's share: someone who crouched was left hanging over the
        // ground by it, and dropped at their first step
        const auto middle = [&] { return h.over + (posture == kStanding ? h.lower : 0.0f); };
        float before = middle();
        float share = 1 - std::exp(-kEase * scale / 60.0f);
        h.over += ((changing && walks ? h.held : height) - h.over) * share;
        h.lower += (crouched - h.lower) * share;
        // in place of what the animation moved the player by; the fall and the ground come after
        G<float>(object + kPositionY) = G<float>(object + kLastY) + middle() - before;
        h.easing = changing || std::abs(height - h.over) > kSettled || std::abs(crouched - h.lower) > kSettled;
    }
    if (!h.easing) {
        // Who stops folds their legs in a tenth of a second, and the middle was left to fall after them: the feet left the
        // ground, and the eyes, which go by the legs, went up and came down again. The middle goes down with the legs.
        if (posture == kCrouching && height < h.over) G<float>(object + kPositionY) -= h.over - height;
        h.over = height;
        h.lower = crouched;
    }
    return h.over + h.lower - crouched;
}

// ---- the eyes ----

constexpr uint32_t kEyes = 0x898, kEyesDrop = 0x89C, kPlayer = 0x8DE;  // of the controller; over the middle, and less as one crouches
constexpr uint32_t kViews = 0x1F661C, kCameraY = 0x13C;

struct Raise {
    float by = 0;    // the eyes are up by it
    float left = 0;  // the drop with it taken off, as it was left
    uint32_t frame = 0;  // it was last moved in
};
std::unordered_map<uint32_t, Raise> g_raises;  // by object
save::Keep g_keep_raises{g_raises};

bool Crouched(uint32_t object) {
    const auto h = g_heights.find(object);
    return h != g_heights.end() && h->second.posture == kCrouching && R32(game::kFrameCount) - h->second.frame <= kAway;
}

// How far the eyes are from where they are kept: up as one stands still, and a little down with the steps of a walk. In
// missions Bond is as low either way.
float Wanted(uint32_t object) {
    constexpr uint32_t kMatch = 0x260018;
    constexpr float kMost = 0.45f, kSteps = 0.03f;  // metres
    const auto h = g_heights.find(object);
    const auto walk = g_walks.find(object);
    if (!R32(kMatch) || h == g_heights.end() || walk == g_walks.end() || R32(game::kFrameCount) - h->second.frame > kAway) return 0;
    return std::clamp(walk->second - h->second.over, h->second.posture == kCrouching && !h->second.easing ? -kSteps : 0.0f, kMost);
}

// once a frame, towards where the eyes are wanted
void Move(Raise& raise, float wanted) {
    constexpr float kFastest = 6;  // metres a second
    const uint32_t frame = R32(game::kFrameCount);
    if (raise.frame == frame) return;
    raise.frame = frame;
    const float most = kFastest * G<float>(game::kStepScale) / 60.0f;
    raise.by += std::clamp(wanted - raise.by, -most, most);
}

}  // namespace

// The weapon in hand is placed after its player has moved and before the camera is, by the eyes as they were left: it went
// down and up by what the player moves in a frame, each time the legs were folding or rising.
void game::EyesWithLegs(uint32_t object) {
    const uint32_t data = object ? R32(object + kData) : 0;
    const auto r = data ? g_raises.find(object) : g_raises.end();
    if (r == g_raises.end()) return;
    float& drop = G<float>(data + kEyesDrop);
    if (drop != r->second.left) return;
    drop += r->second.by;
    Move(r->second, Wanted(object));
    r->second.left = drop -= r->second.by;
}

game::CrouchedEyes::CrouchedEyes(uint32_t object) {
    object_ = object;
    data_ = object ? R32(object + kData) : 0;
    if (!data_) return;
    if (const auto r = g_raises.find(object); r != g_raises.end()) {
        float& drop = G<float>(data_ + kEyesDrop);
        if (drop == r->second.left) drop += r->second.by;
        else r->second.by = 0;  // set anew, as for another life
    }
}

game::CrouchedEyes::~CrouchedEyes() {
    constexpr float kNear = 0.02f;  // metres; another camera, such as the dead's, is left alone
    if (!data_) return;
    const float wanted = Wanted(object_);
    auto r = g_raises.find(object_);
    if (r == g_raises.end()) {
        if (wanted <= 0 && !Crouched(object_)) return;
        r = g_raises.try_emplace(object_).first;
    }
    Raise& raise = r->second;
    Move(raise, wanted);
    float& drop = G<float>(data_ + kEyesDrop);
    const float eyes = G<float>(object_ + kPositionY) + G<float>(data_ + kEyes) - drop;
    raise.left = drop -= raise.by;
    const uint8_t player = G<uint8_t>(data_ + kPlayer);
    const uint32_t view = player < 4 ? R32(kViews + player * 4) : 0;
    if (view && std::abs(G<float>(view + kCameraY) - eyes) < kNear) G<float>(view + kCameraY) += raise.by;
    if (raise.by == 0 && wanted == 0 && !Crouched(object_)) g_raises.erase(r);
}

float game::CrouchedBy(uint32_t object) {
    const uint32_t data = object ? R32(object + kData) : 0;
    if (!data) return 0;
    const auto r = g_raises.find(object);
    return G<float>(data + kEyesDrop) + (r == g_raises.end() ? 0.0f : r->second.by);
}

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

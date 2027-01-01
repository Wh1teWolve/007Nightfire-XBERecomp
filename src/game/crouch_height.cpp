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
//
// The original's go down with the body's animation and by a drop of their own at an even pace, and both jump; the weapon in
// hand is placed a frame behind them, so it hopped up as the crouch began and back in the one frame that ended it. Here the
// eyes go along one curve between two heights over the feet. The crouched one is the same in every mission, match
// and map, whatever the character's height. The original's is 0.76 m in the missions, and in matches 0.87 m for who stands
// still and 1.18 m for who walks.

constexpr uint32_t kEyes = 0x898, kEyesDrop = 0x89C, kPlayer = 0x8DE;  // of the controller; over the middle, and less as one crouches
constexpr uint32_t kViews = 0x1F661C, kCameraY = 0x13C;
constexpr uint32_t kFigure = 0x778, kFigureUp = 0x28;
constexpr float kCrouchedEyes = 0.9f;  // metres over the feet
constexpr float kPace = 13.0f;    // of the curve, a second: most of the way in a third of one, as long as the original takes
constexpr float kSettles = 10.0f;  // a second
constexpr float kArmsTrail = 0.0085f, kArmsFollow = 15.0f;  // metres for a whole crouch a second, and how soon, a second

struct Eyes {
    float by = 0;     // they are up by it, over where the game has them
    float left = 0;   // the game's drop with it taken off, as it was left
    bool kept = false;  // placed here, over the middle:
    float over = 0;
    float down = 0, speed = 0;  // 0 standing, 1 crouched, and a second
    float stand = 0;            // the standing middle's height
    float legs = 0, feet = 0;   // the last frame's
    float gap = 0;              // what the feet jumped by, which the eyes did not
    float moving = 0;           // seconds more that the legs are taken to be folding
    float at = 0;               // where they are in the world
    float arms = 0;             // the weapon in hand is up by it
    int16_t posture = kStanding;
    uint32_t frame = 0;
};
std::unordered_map<uint32_t, Eyes> g_eyes;  // by object
save::Keep g_keep_eyes{g_eyes};

// once a frame, with the game's own drop in place
void Move(uint32_t object, uint32_t data, Eyes& e) {
    constexpr float kFolds = 0.6f, kAfter = 0.25f;  // metres a second, more than a walk's steps; seconds
    constexpr float kMostGap = 0.4f, kNone = 0.0005f;
    const uint32_t frame = R32(game::kFrameCount);
    if (e.frame == frame) return;
    e.frame = frame;
    const float seconds = G<float>(game::kStepScale) / 60.0f;
    const auto h = g_heights.find(object);
    if (h == g_heights.end() || frame - h->second.frame > kAway) {
        // in the water, on a ladder, in a jump: the game's own, come back to
        e.by *= std::exp(-kSettles * seconds);
        if (std::abs(e.by) < kNone) e.by = 0;
        e.kept = false, e.down = e.speed = e.gap = 0;
        e.arms *= std::exp(-kArmsFollow * seconds);
        return;
    }
    const int16_t posture = h->second.posture;
    const bool crouched = posture == kCrouching;
    const float legs = h->second.over, y = G<float>(object + kPositionY), feet = y - legs, eyes = G<float>(data + kEyes);
    const bool begins = !e.kept;
    if (begins) {
        e.stand = crouched ? std::max(e.stand, legs) : legs;
        e.legs = legs, e.feet = feet, e.posture = posture, e.moving = 0;
        e.down = crouched ? 1.0f : 0.0f;
    }
    const float off = e.down - float(crouched), pull = (e.speed + kPace * off) * seconds, fades = std::exp(-kPace * seconds);
    e.down = float(crouched) + (off + pull) * fades;
    e.speed = (e.speed - kPace * pull) * fades;
    e.arms += (e.speed * kArmsTrail - e.arms) * (1 - std::exp(-kArmsFollow * seconds));

    const bool was_moving = e.moving > 0;
    if (G<uint8_t>(data + kChanging) || posture != e.posture || std::abs(legs - e.legs) > kFolds * seconds) e.moving = kAfter;
    else e.moving = std::max(e.moving - seconds, 0.0f);
    if (was_moving || e.moving > 0) e.gap += e.feet - feet;
    if (!crouched && e.moving <= 0) {
        if (was_moving) e.gap += (e.stand - legs) * (1 - e.down);
        e.stand = legs;
    }
    e.legs = legs, e.feet = feet, e.posture = posture;

    const float stood = e.stand + eyes, over = feet + stood + (kCrouchedEyes - stood) * e.down - y;
    if (begins) e.gap = eyes - G<float>(data + kEyesDrop) + e.by - over;
    e.gap = std::clamp(e.gap * std::exp(-kSettles * seconds), -kMostGap, kMostGap);
    if (!crouched && e.moving <= 0 && e.down < kNone && std::abs(e.gap) < kNone) e.down = e.speed = e.gap = 0;
    e.over = over + e.gap;
    e.at = y + e.over;
    e.kept = true;
}

// The game's drop is in place, and goes down by what the eyes are up by. The ground pushes a player
// whose legs unfold up after Move: the eyes stay where they are to be then.
void Raise(uint32_t object, uint32_t data, Eyes& e) {
    float& drop = G<float>(data + kEyesDrop);
    if (e.kept) e.by = (e.moving > 0 ? e.at - G<float>(object + kPositionY) : e.over) - (G<float>(data + kEyes) - drop);
    if (std::abs(e.by) < 1e-5f) e.by = 0;
    e.left = drop -= e.by;
}

// the game's drop back in its place; not if it was set anew, as for another life
void Lower(uint32_t data, Eyes& e) {
    float& drop = G<float>(data + kEyesDrop);
    if (drop == e.left) drop += e.by;
    else e = {};
}

}  // namespace

// The weapon in hand is placed after its player has moved and before the camera is: the eyes are where the camera will be.
void game::EyesWithLegs(uint32_t object) {
    const uint32_t data = object ? R32(object + kData) : 0;
    const auto e = data ? g_eyes.find(object) : g_eyes.end();
    if (e == g_eyes.end()) return;
    Lower(data, e->second);
    Move(object, data, e->second);
    Raise(object, data, e->second);
}

// where a player's eyes are, which the weapon in hand, its shots and its laser go by, cdecl (out, player, 0)
X86_EXTERN_FUNC(__imp__sub_000A89A0);
X86_FUNC(sub_000A89A0) {
    const uint32_t object = R32(ctx.esp + 8), data = object ? R32(object + kData) : 0;
    const auto e = data ? g_eyes.find(object) : g_eyes.end();
    if (e != g_eyes.end() && e->second.kept && G<float>(data + kEyesDrop) == e->second.left) {
        Lower(data, e->second);
        Raise(object, data, e->second);
    }
    __imp__sub_000A89A0(ctx, base);
}

// The arms come after the eyes: up a little as they go down, and down as they rise. The original's were as far off for as
// long as its crouch took, 38 mm at 60 frames a second, there and back in a frame each.
void game::TrailCrouch(uint32_t player) {
    const uint32_t data = player ? R32(player + kData) : 0, figure = data ? R32(data + kFigure) : 0;
    const auto e = figure ? g_eyes.find(player) : g_eyes.end();
    if (e != g_eyes.end()) G<float>(figure + kFigureUp) += e->second.arms;
}

game::CrouchedEyes::CrouchedEyes(uint32_t object) {
    object_ = object;
    data_ = object ? R32(object + kData) : 0;
    if (!data_) return;
    auto [e, made] = g_eyes.try_emplace(object);
    if (made) e->second.left = G<float>(data_ + kEyesDrop);
    Lower(data_, e->second);
}

game::CrouchedEyes::~CrouchedEyes() {
    constexpr float kNear = 0.02f;  // metres; another camera, such as the dead's, is left alone
    if (!data_) return;
    const auto e = g_eyes.find(object_);
    if (e == g_eyes.end()) return;
    const float eyes = G<float>(object_ + kPositionY) + G<float>(data_ + kEyes) - G<float>(data_ + kEyesDrop);
    Move(object_, data_, e->second);
    Raise(object_, data_, e->second);
    const uint8_t player = G<uint8_t>(data_ + kPlayer);
    const uint32_t view = player < 4 ? R32(kViews + player * 4) : 0;
    if (view && std::abs(G<float>(view + kCameraY) - eyes) < kNear) G<float>(view + kCameraY) += e->second.by;
}

float game::CrouchedBy(uint32_t object) {
    const uint32_t data = object ? R32(object + kData) : 0;
    if (!data) return 0;
    const auto e = g_eyes.find(object);
    return G<float>(data + kEyesDrop) + (e == g_eyes.end() ? 0.0f : e->second.by);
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

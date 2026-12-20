// The knife's cut: see knife_slash.h. Where the blade met the body the blood sprays and is flung along the cut, the way
// the blade went, its drops falling and landing as splats (blood.cpp's SlashBlood).
#include "game/knife_slash.h"

#include <array>
#include <cmath>
#include <vector>

#include "common/options.h"
#include "common/save_keep.h"
#include "game/blood.h"
#include "game/bones.h"
#include "game/character_hit.h"
#include "game/knife.h"
#include "game/level_start.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using kernel::R32;

// ---- the cut: where the blade met the one it hit, and the blood out of it

constexpr uint32_t kObjectRoom = 0x20, kObjectData = 0xBC, kShooter = 0x24, kPosition = 0x24;
constexpr uint32_t kContactNormal = 0x10, kContactPosition = 0x38;
constexpr float kEyeHeight = 0.7f;  // over a character's middle
// the slash's way across the view, as kKnifeSlash's blade goes through the middle: right and down
constexpr float kSweepRight = 0.8f, kSweepDown = 0.6f;

// a cut to bleed once the blade is there, on the bone that carries it
struct Cut {
    uint32_t struck = 0, shooter = 0, room = 0, levels = 0;
    float in = 0;  // seconds to go
    game::BonePlace place{};  // the cut, on the bone that carries it
    bool on_bone = false;
    float at[3], normal[3], sweep[3];  // the sweep stays the striker's: as the blade went across their view
};
std::vector<Cut> g_cuts;
save::Keep g_keep_cuts{g_cuts};

bool Where(X86Context& ctx, const Cut& c, float at[3], float normal[3]) {
    for (int i = 0; i < 3; i++) at[i] = c.at[i], normal[i] = c.normal[i];
    return !c.on_bone || game::PlaceNow(ctx, c.struck, c.place, at, normal);
}

// one of the people cut sees nothing of their own body, and their own blood is never drawn in their view: the blood
// comes past their eyes too, a little ahead of them, on the striker's way across their view
void SeenBySelf(X86Context& ctx, const Cut& c, uint32_t room) {
    using bones::V;
    constexpr float kAhead = 0.42f, kBelow = 0.07f, kBack = 0.1f;  // m: in front of the eyes, under them, against the way
    float eye_[3], way_[3], right_[3], up_[3];
    if (!room || !game::PersonEyes(c.struck, eye_, way_, right_, up_)) return;
    const V eye{eye_[0], eye_[1], eye_[2]}, way{way_[0], way_[1], way_[2]};
    const V right{right_[0], right_[1], right_[2]}, up{up_[0], up_[1], up_[2]};
    // the striker's swing as the one cut sees it: across their view, never toward or away from them
    V sweep{c.sweep[0], c.sweep[1], c.sweep[2]};
    sweep = sweep - way * bones::Dot(sweep, way);
    sweep = bones::Length(sweep) > 0.3f ? bones::Unit(sweep) : bones::Unit(right * kSweepRight - up * kSweepDown);
    const V at = eye + way * kAhead - up * kBelow - sweep * kBack, out = way * -1.0f;
    const float at3[3] = {at.x, at.y, at.z}, out3[3] = {out.x, out.y, out.z}, sweep3[3] = {sweep.x, sweep.y, sweep.z};
    game::SlashBlood(ctx, room, at3, out3, sweep3, 0);  // no one's: blood.cpp keeps a person's own out of their eyes
}

// one of the people who struck: the blood bursts where the middle of their view meets the one they cut, as the blade
// crosses it, large and lasting enough to be seen at a glance; where the middle has gone off them, at the cut
void SeenByStriker(X86Context& ctx, const Cut& c, uint32_t room, const float cut[3]) {
    constexpr float kFurther = 1.0f;  // m: past the cut, for the view's middle to meet the body
    float eye[3], way[3], right[3], up[3];
    if (!room || !game::PersonEyes(c.shooter, eye, way, right, up)) return;
    float apart = 0;
    for (int i = 0; i < 3; i++) apart += (cut[i] - eye[i]) * (cut[i] - eye[i]);
    const float reach = std::sqrt(apart) + kFurther;
    const std::array<std::array<float, 3>, 1> ways{{{way[0], way[1], way[2]}}};
    game::Wound wound{};
    const float* at = game::FirstMeeting(ctx, c.struck, eye, ways, reach, wound) >= 0 ? wound.at : cut;
    game::StrikeBlood(ctx, room, at, eye, c.sweep, c.struck);
}

void Bleed(X86Context& ctx, const Cut& c) {
    float at[3], normal[3];
    Where(ctx, c, at, normal);
    const uint32_t room = R32(c.struck + kObjectRoom) ? R32(c.struck + kObjectRoom) : c.room;
    game::SlashBlood(ctx, room, at, normal, c.sweep, c.struck);
    SeenByStriker(ctx, c, room, at);
    SeenBySelf(ctx, c, room);
}

}  // namespace

void game::KnifeCut(X86Context& ctx, uint32_t shot, uint32_t contact, uint32_t struck) {
    using bones::V;
    if (!Opt().blood || !shot || !contact || !struck) return;
    const uint32_t data = R32(shot + kObjectData), shooter = data ? R32(data + kShooter) : 0;
    if (!shooter || shooter == struck) return;
    const X86Context before = ctx;
    const V hit = G<V>(contact + kContactPosition);
    // from the eyes, along the view for a player: where the crosshair is is where the slash goes through
    float eye_[3], view_[3];
    const bool player = game::KnifeAim(shooter, eye_, view_);
    const V eye = player ? V{eye_[0], eye_[1], eye_[2]} : G<V>(shooter + kPosition) + V{0, kEyeHeight, 0};
    const V toward = bones::Unit(hit - eye);
    float right_[3], up_[3];
    V right{}, up = bones::kUp;
    if (game::KnifeAxes(shooter, right_, up_)) right = {right_[0], right_[1], right_[2]}, up = {up_[0], up_[1], up_[2]};
    else right = bones::Unit(bones::Cross(bones::kUp, toward));
    const V sweep = bones::Unit(right * kSweepRight - up * kSweepDown);
    // the blade's line through the aim, tried from its middle outwards: the first of it to meet the body is the cut.
    // A player's from the crosshair, then (the strike turned to whoever was near the aim) from the way to the hit.
    std::vector<std::array<float, 3>> ways;
    auto fan = [&](V middle) {
        if (!(bones::Length(middle) > 0.5f) || !bones::Finite(middle)) return;
        for (int k = 0; k <= 8; k++)
            for (int side : {1, -1}) {
                if (k == 0 && side < 0) continue;
                const V w = bones::Unit(middle + sweep * (0.08f * float(k * side)));
                ways.push_back({w.x, w.y, w.z});
            }
    };
    if (player) fan({view_[0], view_[1], view_[2]});
    fan(toward);
    const float reach = bones::Length(hit - eye) + 0.9f;
    game::Wound wound{};
    Cut c;
    c.struck = struck;
    c.shooter = shooter;
    c.room = R32(struck + kObjectRoom);
    c.levels = game::LevelStarts();
    c.in = game::KnifeCutIn(shooter);
    const float eye3[3] = {eye.x, eye.y, eye.z};
    const int met = game::FirstMeeting(ctx, struck, eye3, ways, reach, wound);
    if (met < 0) {  // the game's own place, on its rougher shape
        const V n = bones::Unit(G<V>(contact + kContactNormal));
        for (int i = 0; i < 3; i++) wound.at[i] = (&hit.x)[i], wound.normal[i] = (&n.x)[i];
    }
    for (int i = 0; i < 3; i++) c.at[i] = wound.at[i], c.normal[i] = wound.normal[i], c.sweep[i] = (&sweep.x)[i];
    c.on_bone = game::PlaceOnBone(ctx, struck, c.at, c.normal, c.place);
    if (c.in <= 0) Bleed(ctx, c);
    else g_cuts.push_back(c);
    ctx = before;
}

void game::UpdateKnifeCuts(X86Context& ctx) {
    if (g_cuts.empty()) return;
    const float step = G<float>(0x17C104);  // seconds this frame, the pause left out
    const X86Context before = ctx;
    std::vector<Cut> cuts = std::move(g_cuts);
    g_cuts.clear();
    for (Cut& c : cuts) {
        if (c.levels != game::LevelStarts()) continue;
        if ((c.in -= step) > 0) {
            g_cuts.push_back(c);
            continue;
        }
        Bleed(ctx, c);
    }
    ctx = before;
}

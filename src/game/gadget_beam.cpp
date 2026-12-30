#include "game/gadget_beam.h"

#include <algorithm>
#include <cmath>

#include "game/fpsfixes/step.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The laser watch's beam and the stunner's sparks are put at the gadget in the player's update (0xBA17B, 0xBA196),
// before the view, the steps and the sway have moved the hand: they trailed it as one walked or turned. As with a
// muzzle flash (fov.cpp) they start from the hand once more as they are drawn. The laser ends at the crosshair then too, as
// far off as it reached: where it had burnt a moment ago, it trailed the view as one turned. The sparks end where they did.
namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kModel = 0x778, kBeams = 0x77C;  // of the controller: the first person model, the beam's objects
constexpr uint32_t kPosition = 0x24;                // of an object, three floats
constexpr uint32_t kNodePlace = 0x13070;            // cdecl (model, bone, part, position out, matrix out or 0)
constexpr uint32_t kStretch = 0xB81B0;              // cdecl (beam, from, to)
constexpr uint32_t kEyePosition = 0xA89A0;          // cdecl (out, player, 0)
constexpr uint32_t kAimPoint = 0xB85A0;             // cdecl (player, out), 256 units from the eyes
constexpr uint32_t kPlayers = 0x1F6654;             // the four players' objects

struct Beam {
    uint32_t controller = 0, object = 0;
    float end[3] = {};
    float reach = 0;  // of the laser from the eyes, 0 for what stays where it ended
    uint32_t frame = 0;  // the laser was put
};
Beam g_beams[4];

uint32_t IndexOf(uint32_t controller) { return uint32_t(G<int8_t>(controller + 0x8DE)) % 4; }

void Remember(uint32_t controller, uint32_t end) {
    Beam& beam = g_beams[IndexOf(controller)];
    beam = {controller, R32(controller + kBeams), {G<float>(end), G<float>(end + 4), G<float>(end + 8)}};
}

struct Aim {
    float eye[3], ahead[3];
};
Aim AimOf(X86Context& ctx, uint32_t player) {
    static const uint32_t at = mem::AllocSystem(6 * sizeof(float));
    const X86Context before = ctx;
    kernel::CallGuest(ctx, kEyePosition, {at, player, 0});
    kernel::CallGuest(ctx, kAimPoint, {player, at + 12});
    ctx = before;
    Aim aim;
    float length = 0;
    for (uint32_t i = 0; i < 3; i++) {
        aim.eye[i] = G<float>(at + i * 4), aim.ahead[i] = G<float>(at + 12 + i * 4) - aim.eye[i];
        length += aim.ahead[i] * aim.ahead[i];
    }
    for (float& v : aim.ahead) v /= std::max(std::sqrt(length), 1e-6f);
    return aim;
}

// The matrix it is drawn with is made from its place and angles before the draw: the same turned to go from one place to
// the other. Its row along the beam is as long as the beam.
void TurnMatrix(uint32_t object, uint32_t places) {
    constexpr uint32_t kRow = 0x10, kMatrix = 0x70, kMatrixAt = 0xA0;
    float rows[3][3], along[3], length = 0, same = 0;
    for (uint32_t i = 0; i < 3; i++) {
        for (uint32_t r = 0; r < 3; r++) rows[r][i] = G<float>(object + kMatrix + r * kRow + i * 4);
        along[i] = G<float>(places + 12 + i * 4) - G<float>(places + i * 4);
        length += along[i] * along[i], same += along[i] * rows[2][i];
    }
    length = std::sqrt(length);
    if (length < 1e-3f) return;
    const float way = same < 0 ? -1.0f : 1.0f;
    for (float& v : along) v *= way / length;
    auto square = [](float (&row)[3], const float* to) {  // to that one, as long as it was
        float was = 0, on = 0, now = 0;
        for (uint32_t i = 0; i < 3; i++) was += row[i] * row[i], on += row[i] * to[i];
        for (uint32_t i = 0; i < 3; i++) row[i] -= on * to[i], now += row[i] * row[i];
        if (now > 1e-9f)
            for (float& v : row) v *= std::sqrt(was / now);
    };
    square(rows[0], along);
    square(rows[1], along);
    float side = 0, first[3];
    for (float v : rows[0]) side += v * v;
    for (uint32_t i = 0; i < 3; i++) first[i] = rows[0][i] / std::max(std::sqrt(side), 1e-6f), rows[2][i] = along[i] * length;
    square(rows[1], first);
    for (uint32_t i = 0; i < 3; i++) {
        for (uint32_t r = 0; r < 3; r++) G<float>(object + kMatrix + r * kRow + i * 4) = rows[r][i];
        G<float>(object + kMatrixAt + i * 4) = G<float>(places + i * 4);
    }
}

}  // namespace

void game::PlaceGadgetBeam(X86Context& ctx, uint32_t object) {
    for (Beam& beam : g_beams) {
        if (!object || beam.object != object) continue;
        const uint32_t controller = beam.controller, model = R32(controller + kModel);
        beam.object = 0;  // once for each time it is put: the laser of a gun is the same object
        if (!model || R32(controller + kBeams) != object) return;
        if (const uint32_t player = R32(kPlayers + IndexOf(controller) * 4); beam.reach > 0 && player) {
            const Aim aim = AimOf(ctx, player);
            float now[3];
            for (uint32_t i = 0; i < 3; i++) now[i] = aim.eye[i] + aim.ahead[i] * beam.reach;
            for (uint32_t i = 0; i < 3; i++) beam.end[i] = now[i];
        }
        static const uint32_t places = mem::AllocSystem(6 * sizeof(float));
        for (uint32_t i = 0; i < 3; i++) G<float>(places + 12 + i * 4) = beam.end[i];
        const X86Context before = ctx;
        kernel::CallGuest(ctx, kNodePlace, {model, 0, 0, places, 0});
        kernel::CallGuest(ctx, kStretch, {object, places, places + 12});
        ctx = before;
        TurnMatrix(object, places);
        return;
    }
}

void game::LaserPut(X86Context& ctx, uint32_t controller, uint32_t end) {
    Remember(controller, end);
    const uint32_t player = R32(kPlayers + IndexOf(controller) * 4);
    if (!player) return;
    Beam& beam = g_beams[IndexOf(controller)];
    beam.frame = R32(game::kFrameCount);
    const Aim aim = AimOf(ctx, player);
    beam.reach = std::hypot(beam.end[0] - aim.eye[0], beam.end[1] - aim.eye[1], beam.end[2] - aim.eye[2]);
}

bool game::LaserBurns(uint32_t index, float (&end)[3]) {
    constexpr uint32_t kHandWeapon = 0xB8, kInHand = 0x52, kRecords = 0x18CFA0, kRecordSize = 0x10C, kFamily = 0x02;
    constexpr uint16_t kWatch = 0x4E, kBetterWatch = 0x4F;  // guns have lasers too
    const Beam& beam = g_beams[index % 4];
    const uint32_t player = R32(kPlayers + index % 4 * 4), hand = player ? R32(player + kHandWeapon) : 0;
    if (!hand || !beam.frame || R32(game::kFrameCount) - beam.frame > 1) return false;
    const uint16_t family = G<uint16_t>(kRecords + G<uint8_t>(hand + kInHand) * kRecordSize + kFamily);
    if (family != kWatch && family != kBetterWatch) return false;
    std::copy_n(beam.end, 3, end);
    return true;
}

// in pieces one after the other: the first goes to where the second starts
void game::LightningPut(uint32_t controller) {
    if (const uint32_t second = R32(controller + kBeams + 4)) Remember(controller, second + kPosition);
}

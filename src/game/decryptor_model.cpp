// The Decryptor's own body: see decryptor_model.h. The console's is five meshes: the half with the keys and its small
// display, which move as one, a lid with the large screen, and a pen. Ours takes the first two's places, the others draw
// nothing. The screen wears the texture of the game's large one, which gadget_screens.cpp draws on.
#include "game/decryptor_model.h"

#include <algorithm>

#include "game/bones.h"
#include "kernel/memory.h"

namespace {

using kernel::R32;

constexpr uint32_t kVertexCount = 8;

enum : size_t { kBody, kScreen, kShining };  // in the file's order
constexpr game::GadgetBody::Part kParts[] = {{"polySurface5"}, {"polySurface8", true}, {nullptr, false, true}};
constexpr uint32_t kVertices[] = {373, 4};  // the names are common ones
struct Hidden {
    const char* mesh;
    uint32_t vertices;
};
constexpr Hidden kHidden[] = {{"polySurface4", 167}, {"polySurface6", 50}, {"polySurface7", 40}};
game::GadgetBody g_body("decryptor", L"decryptor.pcg", 0x31524344 /* "DCR1" */, "v_pda_screenREDUCED_A", kParts);

bool Is(uint32_t record, const char* mesh, uint32_t vertices) {
    return R32(record + kVertexCount) == vertices && game::MeshNamed(record, mesh);
}

// The console's folds: its lid is shaken open as it is drawn and shut as it goes. Ours has no lid, so its animations go
// over that part: from the last pose before the shake into the first one after it.
constexpr uint32_t kPlayers = 0x1F6654, kDecryptor = 0x56;  // the record, and the one after it
constexpr uint32_t kHolds = 0xB8, kController = 0xBC, kWeaponInHand = 0x52, kHand = 0x778;
constexpr uint32_t kFigure = 0xB8, kFigureAnimation = 0x7C, kFigureInstance = 0x58, kObjectMatrix = 0x70;
constexpr uint32_t kAnimationId = 0x70, kAnimationFrame = 0x8C, kAnimationSpeed = 0x94, kAnimationFrames = 0xAC;  // pc_guns.cpp
constexpr uint32_t kRecords = 0x18CFA0, kRecordSize = 0x10C, kRecordDraw = 0xC0, kRecordAway = 0xC4;
struct Shake {
    float from, to;  // of the animation
};
constexpr Shake kDrawn{0.37f, 0.90f}, kPutAway{0.20f, 0.70f};
constexpr float kPace = 0.8f;     // of the console's, for what is left out
constexpr float kPasses = 0.24f;  // seconds from the one pose to the other

struct Slide {
    uint32_t figure = 0, animation = 0;  // the animation's id
    bool over = false;                   // past the shake
    float passed = 0;                    // seconds since the last pose before it
    float step = 0;                      // seconds between the last two of those, 0 with one alone
    float seen = 0;                      // the animation's frame of the last
    uint32_t count = 0;                  // of bones seen
    bones::M before[bones::kBones], last[bones::kBones];  // those two, in the figure's space
} g_slides[4];

}  // namespace

void game::DecryptorFrame(uint32_t player) {
    using kernel::G;
    for (uint32_t i = 0; player && i < 4; i++) {
        if (R32(kPlayers + i * 4) != player) continue;
        Slide& s = g_slides[i];
        const uint32_t had = s.figure, was = s.animation;
        s.figure = 0;
        const uint32_t character = R32(player + kHolds), controller = R32(player + kController), hand = controller ? R32(controller + kHand) : 0;
        if (!character || !hand || !g_body.Here()) return;
        const uint32_t weapon = uint32_t(G<int8_t>(character + kWeaponInHand));
        if (weapon != kDecryptor && weapon != kDecryptor + 1) return;
        const uint32_t body = R32(hand + kFigure), animation = body ? R32(body + kFigureAnimation) : 0, record = kRecords + weapon * kRecordSize;
        const uint32_t id = animation ? R32(animation + kAnimationId) : 0;
        if (!id) return;
        if (id != R32(record + kRecordDraw) && id != R32(record + kRecordAway)) {
            // what is left of the drawing after the shake is over in 0.07 seconds: the rest of the way is into the hold
            s.passed += bones::FrameSeconds();
            if (had == hand && s.over && s.passed < kPasses) s.figure = hand;
            return;
        }
        const float frames = float(G<uint16_t>(animation + kAnimationFrames));
        if (frames < 4) return;
        s.figure = hand, s.animation = id;
        if (had != hand || was != id) s.over = false, s.count = 0, s.passed = 0;
        s.passed += bones::FrameSeconds();
        float &speed = G<float>(animation + kAnimationSpeed), &frame = G<float>(animation + kAnimationFrame);
        const Shake& shake = id == R32(record + kRecordDraw) ? kDrawn : kPutAway;
        const float at = (frame - 1) / (frames - 1);
        speed = speed < 0 ? -kPace : kPace;
        if (!s.over && at > shake.from && at < shake.to) {
            s.over = true;
            frame = 1 + (speed < 0 ? shake.from : shake.to) * (frames - 1);
        }
        return;
    }
}

bool game::PosesDecryptor(uint32_t object) {
    return std::ranges::any_of(g_slides, [&](const Slide& s) { return object && s.figure == object; });
}

void game::PoseDecryptor(uint32_t instance) {
    constexpr uint32_t kModels = 0x1D7578, kModelKind = 0x2C, kSkinMade = 8;
    const uint32_t world = R32(instance + bones::kWorld), model = R32(instance + bones::kModel);
    if (!world || !model) return;
    for (Slide& s : g_slides) {
        const uint32_t body = s.figure ? R32(s.figure + kFigure) : 0;
        if (!body || body + kFigureInstance != instance) continue;
        const bones::M to = bones::Load(s.figure + kObjectMatrix);
        bones::M back;
        if (!bones::Inverse(to, back)) return;
        const uint32_t count = std::min<uint32_t>(kernel::G<uint8_t>(R32(kModels + kernel::G<uint8_t>(model + kModelKind) * 4) + 2), bones::kBones);
        const float part = std::min(s.passed / kPasses, 1.0f), eased = part * part * (3 - 2 * part);
        if (s.over && (s.count != count || part >= 1)) return;
        const uint32_t animation = R32(body + kFigureAnimation);
        const float frame = animation ? kernel::G<float>(animation + kAnimationFrame) : 0;
        const bool next = !s.over && (s.count != count || frame != s.seen);  // the game may make one pose twice
        if (next) s.step = s.count == count ? s.passed : 0, s.passed = 0, s.seen = frame;
        // the hands go on as they moved before the shake, and slow down: a pose that stands still would stop them
        const float on = s.step > 0 ? 1 + s.passed * (1 - part) / s.step : 1;
        // the left sleeve's bone is hinged far off the forearm and stays on it (mp9_silencer.cpp)
        constexpr uint32_t kLeftForearm = 2, kLeftSleeve = 37;
        bones::M sleeve = bones::kSame;
        if (count > kLeftSleeve && !bones::Inverse(bones::Load(world + kLeftForearm * bones::kMatrixSize), sleeve)) return;
        if (count > kLeftSleeve) sleeve = bones::Then(bones::Load(world + kLeftSleeve * bones::kMatrixSize), sleeve);
        for (uint32_t b = 0; b < count; b++) {
            const uint32_t at = world + b * bones::kMatrixSize;
            if (s.over && b == kLeftSleeve) {
                bones::Store(at, bones::Then(sleeve, bones::Load(world + kLeftForearm * bones::kMatrixSize)));
                continue;
            }
            const bones::M now = bones::Then(bones::Load(at), back);
            if (s.over) {
                const bones::M from = s.step > 0 ? bones::Between(s.before[b], s.last[b], on) : s.last[b];
                bones::Store(at, bones::Then(bones::Between(from, now, eased), to));
                continue;
            }
            if (next) s.before[b] = s.last[b];
            s.last[b] = now;
        }
        if (!s.over) s.count = count;
        else kernel::W32(instance + bones::kMade, R32(instance + bones::kMade) & ~kSkinMade);
        return;
    }
}

bool game::DecryptorIsOurs() { return g_body.Here(); }

game::GadgetPart game::DecryptorBody(X86Context& ctx, uint32_t mesh) {
    const uint32_t record = MeshRecord(mesh);
    if (!record || !g_body.Here()) return {};
    for (const Hidden& h : kHidden)
        if (Is(record, h.mesh, h.vertices)) return {.changes = true};
    if (Is(record, kParts[kBody].mesh, kVertices[kBody])) {
        const uint32_t ours = g_body.Made(ctx, kBody, record);
        return {.changes = ours != 0, .mesh = ours, .also = ours ? g_body.Made(ctx, kShining, record) : 0};
    }
    if (Is(record, kParts[kScreen].mesh, kVertices[kScreen])) {
        const uint32_t ours = g_body.Made(ctx, kScreen, record);
        return {.changes = ours != 0, .mesh = ours};
    }
    return {};
}

void game::FreeDecryptorBody(X86Context& ctx) { g_body.Free(ctx); }
void game::ForgetDecryptorBuffers() { g_body.ForgetBuffers(); }

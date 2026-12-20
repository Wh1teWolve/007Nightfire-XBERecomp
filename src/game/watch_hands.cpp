#include "game/mission_time.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// The laser watch's hands. The game has an hour, a minute and a second hand (meshes 0x2000876 to 0x2000878) and a set of
// bright marks for the hours, and puts them on the dial each frame while the watch is worn in a mission. On this console
// the place they are put at lies under the dial: the hands are never seen and most of the marks are not either. Here
// that place, a point fixed to the wrist, is raised out of the dial by 2 mm. The hands show the mission's time as the
// other clocks do (mission_time.cpp); the game gave each mission an hour of its own, not the one its sky shows. The
// hands and the marks, unlit and in full white, are toned down a little against the dimly lit watch.
namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kMultiplayer = 0x260018;
constexpr uint32_t kLevel = 0x1F658C;       // the hour a mission starts at goes by it; none for a level not known
constexpr uint32_t kHundredths = 0x278EA0;  // of a second played in the level, added to that hour

constexpr uint32_t kPlayerController = 0xBC;
constexpr uint32_t kControllerModel = 0x778;  // the first person model
constexpr uint32_t kObjectActor = 0xB8;
constexpr uint32_t kActorAnimation = 0x74;
// animation
constexpr uint32_t kWatchAnimation = 0x500004B;  // its first word, its id
constexpr uint32_t kPoints = 0x1C;               // the points fixed to its bones
constexpr uint32_t kPointCount = 0x2B;           // byte
// point: its number, its bone, then where it is from the bone in metres, the first out of the dial
constexpr uint32_t kPointSize = 0x24;
constexpr uint32_t kPointOut = 8;  // float
constexpr uint32_t kDial = 2;      // the number
constexpr float kOut = 0.051f;     // the game's
constexpr float kRaised = kOut + 0.002f;

constexpr uint32_t kHands[] = {0x279150, 0x27914C, 0x279148};  // the hour, minute and second hands' objects
constexpr uint32_t kObjectColour = 0xDF;                        // three bytes, red first
constexpr uint32_t kMarksMesh = 0x20008F9;
constexpr uint32_t kMeshes = 0x2A0E68;  // the loaded meshes' records
constexpr uint32_t kMeshCount = 0x800;
// mesh
constexpr uint32_t kMeshMagic = 0x0645584B;  // "KXE" 6
constexpr uint32_t kMeshId = 4, kMeshVertexCount = 8, kMeshVertices = 0x60;
constexpr uint32_t kVertexSize = 28, kVertexColour = 0x10;  // of a mesh without bones, colour as B, G, R, A

float g_tone = 0.65f;  // of full white, which the game doubles: a little under white

uint32_t WatchAnimation(uint32_t model) {
    uint32_t actor = model ? R32(model + kObjectActor) : 0;
    uint32_t animation = actor ? R32(actor + kActorAnimation) : 0;
    return animation && R32(animation) == kWatchAnimation ? animation : 0;
}

uint32_t WatchModel(uint32_t player) { return player ? R32(R32(player + kPlayerController) + kControllerModel) : 0; }

void RaiseHands(uint32_t player) {
    uint32_t animation = WatchAnimation(WatchModel(player));
    if (!animation) return;
    uint32_t point = R32(animation + kPoints);
    for (uint32_t i = G<uint8_t>(animation + kPointCount); i > 0; i--, point += kPointSize) {
        if (R32(point) != kDial) continue;
        float& out = G<float>(point + kPointOut);
        if (out > kOut - 0.0005f && out < kOut + 0.0005f) out = kRaised;
    }
}

uint8_t Toned(uint8_t c) { return uint8_t(float(c) * g_tone + 0.5f); }

// The hands keep the colour the game gave them at their making; the marks' mesh is the level's, toned once (and again
// when a quick load puts its first colour back).
void ToneDown() {
    for (uint32_t at : kHands)
        if (uint32_t hand = R32(at))
            for (uint32_t c = 0; c < 3; c++) G<uint8_t>(hand + kObjectColour + c) = Toned(255);
    static uint32_t mesh = 0, toned_first = 0;
    if (!mesh || R32(mesh) != kMeshMagic || R32(mesh + kMeshId) != kMarksMesh) {
        mesh = 0;
        for (uint32_t m = 0; m < kMeshCount && !mesh; m++) {
            uint32_t record = R32(kMeshes + m * 4);
            if (record >= mem::kContiguousBase && mem::IsCommitted(record) && R32(record) == kMeshMagic &&
                R32(record + kMeshId) == kMarksMesh)
                mesh = record;
        }
        if (!mesh) return;
        toned_first = 0;
    }
    uint32_t first = mesh + kMeshVertices + kVertexColour;
    if (toned_first && R32(first) == toned_first) return;
    for (uint32_t v = 0, count = R32(mesh + kMeshVertexCount); v < count && v < 0x1000; v++)
        for (uint32_t c = 0; c < 3; c++) G<uint8_t>(first + v * kVertexSize + c) = Toned(G<uint8_t>(first + v * kVertexSize + c));
    toned_first = R32(first);
}

}  // namespace

// the hands' frame, cdecl (player's object)
X86_EXTERN_FUNC(__imp__sub_000B8CB0);
X86_FUNC(sub_000B8CB0) {
    if (R32(kMultiplayer)) {  // the game has none in a match
        __imp__sub_000B8CB0(ctx, base);
        return;
    }
    uint32_t player = R32(ctx.esp + 4);  // the game's call writes over it
    RaiseHands(player);
    uint32_t level = R32(kLevel), hundredths = R32(kHundredths);
    kernel::W32(kLevel, 0);
    kernel::W32(kHundredths, uint32_t(game::ShownSeconds() * 100));
    __imp__sub_000B8CB0(ctx, base);
    kernel::W32(kLevel, level);
    kernel::W32(kHundredths, hundredths);
    ToneDown();
}

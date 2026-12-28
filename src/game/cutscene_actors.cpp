#include "game/bones.h"
#include "game/cable_cars.h"
#include "game/cutscene_fade.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// Characters an in-game cutscene keeps out of its picture. A cutscene makes all its characters on its first frame, and
// the ones who come in later hold still until then, placed where the console's 4:3 picture does not reach. A wider one
// does, and shows them standing there (Dominique in the library doorway at The Exchange). These stay hidden until
// just before they come in; the 4:3 picture never shows any of them earlier. Those who walk out of the shot and then
// stand still at its side, as Dominique does at the end of the library scene, are hidden again once they are out.
//
// Only The Exchange is listed. Other missions have such characters too; they are added as they are noticed.
namespace {

using kernel::G;
using kernel::R32;

struct Waiting {
    uint32_t cutscene;
    uint32_t track;
    float until;     // the cutscene's frame they come in at
    float gone = 0;  // and the one they have left the shot by; 0 for never
};

constexpr Waiting kWaiting[] = {
    {0x06000073, 1, 930},      // The Exchange: the library, the woman in red at the door
    {0x06000073, 2, 0, 3100},  // and Dominique once she has walked off to the right and stands still at its edge
    {0x06000072, 1, 657},  // The Exchange: the party, the two on the balcony
    {0x06000072, 2, 657},
    {0x06000077, 3, 327},  // The Exchange: the castle meeting
    {0x06000077, 6, 1590},
    {0x06000077, 9, 327},
};

// The library's floor is a step higher at the door. The woman in red comes in there with a walk made for the lower floor
// all the way, up to her shins in the step. feet.cpp sets her on it until
// the camera cuts to behind her, where her feet are out of the picture: a change of height within a shot would show.
struct Walk {
    uint32_t cutscene;
    uint32_t track;
    float floor;  // the height the walk was made for
    float until;  // the cutscene's frame the camera cuts at
};
constexpr Walk kWalks[] = {{0x06000073, 1, 42.747f, 1102}};

constexpr uint32_t kRunning = 0x1F6678;  // the number of the cutscene that plays
const Walk* g_walk = nullptr;
uint32_t g_walker = 0;  // the character who does that walk, set each frame of its cutscene

// cutscene
constexpr uint32_t kId = 0x90;
constexpr uint32_t kFrame = 0x98;  // float
constexpr uint32_t kTracks = 0xA0;
constexpr uint32_t kTrackSize = 0x28;
constexpr uint32_t kTrackCount = 0xAA2;  // ushort
// track
constexpr uint32_t kTrackObject = 0x10;
constexpr uint32_t kTrackKind = 0x24;  // byte
constexpr uint8_t kCharacter = 2;
// object: not drawn while the bit is set, as 0xC3110 hides a whole cutscene
constexpr uint32_t kObjectFlags = 0xCC;
constexpr uint32_t kHidden = 0x10;

void HideWaiting(uint32_t cutscene) {
    uint32_t id = R32(cutscene + kId);
    for (const Waiting& w : kWaiting) {
        if (w.cutscene != id || w.track >= kernel::R16(cutscene + kTrackCount)) continue;
        uint32_t track = cutscene + kTracks + w.track * kTrackSize;
        uint32_t object = R32(track + kTrackObject);
        if (!object || G<uint8_t>(track + kTrackKind) != kCharacter) continue;
        uint32_t flags = R32(object + kObjectFlags) & ~kHidden;
        float frame = G<float>(cutscene + kFrame);
        if (frame < w.until || (w.gone && frame >= w.gone)) flags |= kHidden;
        kernel::W32(object + kObjectFlags, flags);
    }
}

void FindWalker(uint32_t cutscene) {
    uint32_t id = R32(cutscene + kId);
    for (const Walk& w : kWalks) {
        if (w.cutscene != id || w.track >= kernel::R16(cutscene + kTrackCount)) continue;
        g_walk = &w;
        g_walker = G<float>(cutscene + kFrame) < w.until ? R32(cutscene + kTracks + w.track * kTrackSize + kTrackObject) : 0;
    }
}

}  // namespace

std::optional<float> game::CutsceneFloor(uint32_t object) {
    if (!object || object != g_walker || R32(kRunning) != g_walk->cutscene) return {};
    return g_walk->floor;
}

// a cutscene's frame, cdecl (cutscene)
X86_EXTERN_FUNC(__imp__sub_000C36D0);
X86_FUNC(sub_000C36D0) {
    uint32_t cutscene = R32(ctx.esp + 4);
    bool fading = game::CutsceneCameraFades();
    if (game::KeepCarTime(ctx, cutscene, __imp__sub_000C36D0, base)) return;
    __imp__sub_000C36D0(ctx, base);
    if (!cutscene) return;
    HideWaiting(cutscene);
    FindWalker(cutscene);
    game::FadeCutscene(cutscene, fading);
}

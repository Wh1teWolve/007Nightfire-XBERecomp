#include "kernel/memory.h"
#include "xdk/hle.h"

// Characters an in-game cutscene keeps out of its picture. A cutscene makes all its characters on its first frame, and
// the ones who come in later hold still until then, placed where the console's 4:3 picture does not reach. A wider one
// does, and shows them standing there (Dominique in the library doorway at The Exchange). These stay hidden until
// just before they come in; the 4:3 picture never shows any of them earlier.
//
// The list was made by following the cameras and animations of the missions' cutscenes, at 16:9 and 21:9.
namespace {

using kernel::G;
using kernel::R32;

struct Waiting {
    uint32_t cutscene;
    uint32_t track;
    float until;  // the cutscene's frame
};

constexpr Waiting kWaiting[] = {
    {0x06000073, 1, 930},  // The Exchange: the library
    {0x06000072, 1, 657},  // The Exchange: the party, the two on the balcony
    {0x06000072, 2, 657},
    {0x06000077, 3, 327},  // The Exchange: the castle meeting
    {0x06000077, 6, 1590},
    {0x06000077, 9, 327},
    {0x060004F8, 5, 315},
    {0x06000726, 1, 3560},  // Chain Reaction
    {0x06000726, 2, 3561},
    {0x06000726, 3, 500},
    {0x06000726, 5, 960},
    {0x06000726, 6, 961},
    {0x06000726, 7, 960},
    {0x06000726, 8, 485},
};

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
        if (G<float>(cutscene + kFrame) < w.until) flags |= kHidden;
        kernel::W32(object + kObjectFlags, flags);
    }
}

}  // namespace

// a cutscene's frame, cdecl (cutscene)
X86_EXTERN_FUNC(__imp__sub_000C36D0);
X86_FUNC(sub_000C36D0) {
    uint32_t cutscene = R32(ctx.esp + 4);
    __imp__sub_000C36D0(ctx, base);
    if (cutscene) HideWaiting(cutscene);
}

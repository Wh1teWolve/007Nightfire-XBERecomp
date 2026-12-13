#include <chrono>

#include "common/guest_call.h"
#include "common/options.h"
#include "common/pack_loading.h"
#include "xdk/hle.h"

// The loading screen (0xBFA60) draws its picture four times, and the last stays up while the level loads. The pack's
// image of it is read in the background and came after those four, so it is drawn on until the image is there.
namespace {

constexpr uint32_t kDrawPicture = 0xBF9F0;
constexpr uint64_t kLongestWait = 500;  // ms
constexpr int kAsked = 4;               // frames, until the renderer has asked for the image
constexpr int kAfterwards = 4;          // frames, until it is on the screen

uint64_t Now() {
    using namespace std::chrono;
    return uint64_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

}  // namespace

X86_EXTERN_FUNC(__imp__sub_000BFA60);
X86_FUNC(sub_000BFA60) {
    __imp__sub_000BFA60(ctx, base);
    if (!game::Opt().sharp_loading) return;
    uint64_t end = Now() + kLongestWait;
    for (int i = 0; i < kAsked; i++) kernel::CallGuest(ctx, kDrawPicture, {});
    while (app::PackLoading() && Now() < end) kernel::CallGuest(ctx, kDrawPicture, {});
    for (int i = 0; i < kAfterwards; i++) kernel::CallGuest(ctx, kDrawPicture, {});
}

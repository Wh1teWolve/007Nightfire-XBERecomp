#include <cstring>

#include "common/options.h"
#include "core/log.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// Which version of Paris Prelude plays, the assisted one or the player alone, as src/game/driving_start.cpp asked. The
// game picks the assisted one (0x5A35B) the first time the mission is started, on the easiest difficulty and with the
// launch data's word for a codename that has not played it. A retry then went to the other; here it keeps the answer.
namespace {

constexpr uint32_t kMissionName = 0x244084;
constexpr char kParis[] = "paris_mis01";
constexpr uint32_t kAssisted = 0x1E476C;  // byte, read as the mission, its tutorial lines and the player are set up

}  // namespace

// the first of a mission's setup once the game has decided
X86_EXTERN_FUNC(__imp__sub_00059D80);
X86_FUNC(sub_00059D80) {
    if (!std::strcmp(static_cast<const char*>(kernel::HostPtr(kMissionName)), kParis)) {
        bool assisted = !game::Opt().paris_manual;
        LOGR("paris: %s, the game's own choice %s", assisted ? "assisted" : "manual",
             kernel::G<uint8_t>(kAssisted) ? "assisted" : "manual");
        kernel::G<uint8_t>(kAssisted) = assisted;
    }
    __imp__sub_00059D80(ctx, base);
}

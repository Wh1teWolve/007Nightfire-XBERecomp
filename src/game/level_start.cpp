#include "common/save_keep.h"
#include "game/level_start.h"

#include "game/pistol_choice.h"
#include "xdk/hle.h"

namespace {
uint32_t g_starts = 0;
save::Keep g_keep{g_starts};
}

uint32_t game::LevelStarts() { return g_starts; }

// clears the last level's state for the next, once the memory for objects is emptied; every way into a level gets here
X86_EXTERN_FUNC(__imp__sub_000BEC90);
X86_FUNC(sub_000BEC90) {
    g_starts++;
    game::ChoosePistols();
    __imp__sub_000BEC90(ctx, base);
}

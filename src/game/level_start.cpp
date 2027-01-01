#include "common/save_keep.h"
#include "game/level_start.h"

#include "d3d/shader_store.h"

#include "game/blood.h"
#include "game/dossier.h"
#include "game/loading_hints.h"
#include "game/pistol_choice.h"
#include "game/weapon_fixes.h"
#include "kernel/memory.h"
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
    if (kernel::R32(0x1F6588) == 0x07000048) game::MenusLoad();
    if (!game::LoadingScreen()) gpu::store::Warmed();  // else that waits, moving (loading_wait.cpp)
    game::PrepareBlood();  // and the blood's pictures
    game::ChoosePistols();
    game::TuneWeapons();
    game::FixRewardPictures();
    __imp__sub_000BEC90(ctx, base);
}

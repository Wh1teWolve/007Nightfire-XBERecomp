#pragma once
#include "xdk/hle.h"

namespace driving {

void StateFrame(X86Context& ctx);  // the end of the main loop's frame: quick save and load (common/save_state.h)

}  // namespace driving

#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// The PC version's P99 in place of the console's, for the setting P99 MODEL (xray\p99.pcp)

// what a mesh about to draw (0xDDE50, xray.cpp) becomes
struct PistolPart {
    bool changes = false;
    uint32_t mesh = 0;  // the record to draw in place of its own, 0 to draw nothing
};
PistolPart PcPistolPart(X86Context& ctx, uint32_t mesh);

void FreePcPistol(X86Context& ctx);  // the level's tables are about to empty
void ForgetPcPistolBuffers();        // the engine let every buffer go

}  // namespace game

#include "d3d/effect_shaders.h"

// What tools/effect_shaders compiled for this build, CMake's EFFECTS_BUILT
asm(R"(
    .section .rdata,"dr"
    .p2align 4
    .globl nightfire_effects_built
nightfire_effects_built:
    .incbin ")" EFFECTS_BUILT R"("
    .globl nightfire_effects_built_end
nightfire_effects_built_end:
    .byte 0
    .text
)");
extern "C" const uint8_t nightfire_effects_built[], nightfire_effects_built_end[];

std::span<const uint8_t> gpu::BuiltEffects() { return {nightfire_effects_built, nightfire_effects_built_end}; }

#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// The shaders of our own that are the same in every game: the effects' (occlusion, lights, surfaces, haze, visor, ice,
// explosions) and the passes over the frame (motion, TAA, CAS, SMAA, bloom, blits). They took a minute of a first start's
// black screen to compile, so the build compiles them (tools/effect_shaders) and the runtime carries the result; one that is not in
// it, or whose HLSL has changed since, compiles at the start as before (shader_store.h).
namespace gpu {

constexpr const char* kAoEntries[] = {"occlusion", "gtao", "contact", "lights", "surface", "haze", "visor", "ice", "particles", "scorch"};  // by AoKind
// surface_hlsl.h's, by game::SurfaceQuality
constexpr const char* kSurfaceEntries[] = {"surface_low", "surface_medium", "surface"};

// kAoHlsl, kSurfaceHlsl, kHazeHlsl, kVisorHlsl, kIceHlsl and kParticlesHlsl, for a multisampled depth or not
const std::string& AoHlsl(bool ms);
const std::string& FlatAoHlsl();  // the same, reading what its entry flattened draws in place of a multisampled depth
const std::string& SmaaHlsl();
const char* CasHlsl();  // AMD CAS

struct EffectShader {
    const std::string* src;
    const char* entry;
    bool vertex;
    const char* Profile(bool spirv) const {
        if (spirv) return vertex ? "vs_6_0" : "ps_6_0";
        return vertex ? "vs_5_0" : "ps_5_0";
    }
};
const std::vector<EffectShader>& EffectShaders();

// The built ones: a head, then its records, each with the code after it.
struct BuiltHead {
    static constexpr uint32_t kMark = 0x53464645;
    uint32_t mark;
    uint32_t count;
};
struct BuiltShader {
    uint64_t hash;  // the renderers' Compile's: of the source, the entry and the profile, which tells DXBC from SPIR-V
    uint32_t at;    // from the head
    uint32_t size;
};
std::span<const uint8_t> BuiltEffects();  // effect_shaders_built.cpp

}  // namespace gpu

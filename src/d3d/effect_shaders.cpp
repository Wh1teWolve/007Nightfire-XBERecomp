#include "d3d/effect_shaders.h"

#include <iterator>
#include <utility>

#include "d3d/cas_shader.h"
#include "d3d/haze_hlsl.h"
#include "d3d/ice_hlsl.h"
#include "d3d/particles_hlsl.h"
#include "d3d/pass_hlsl.h"
#include "d3d/smaa_shader.h"
#include "d3d/surface_hlsl.h"
#include "d3d/visor_hlsl.h"

// Built into the renderers and into tools/effect_shaders both, so it includes nothing of either.
namespace gpu {

const std::string& AoHlsl(bool ms) {
    static const std::string one = std::string(kAoHlsl) + kSurfaceHlsl + kHazeHlsl + kVisorHlsl + kIceHlsl + kParticlesHlsl;
    static const std::string many = "#define MS 1\n" + one;
    return ms ? many : one;
}

const std::string& FlatAoHlsl() {
    static const std::string flat = "#define FLAT 1\n" + AoHlsl(false);
    return flat;
}

const std::string& SmaaHlsl() {
    static const std::string hlsl = std::string(kSmaaConfig) + kSmaaHlsl + kSmaaPasses;
    return hlsl;
}

const char* CasHlsl() {
    static const std::string hlsl = std::string(kCasDefines) + kFfxA + kCasLoad + kFfxCas + kCasPass;
    return hlsl.c_str();
}

const std::vector<EffectShader>& EffectShaders() {
    static const std::string motion = kMotionHlsl, taa = kTaaHlsl, cas = CasHlsl(), bloom = kBloomHlsl,
                             blit = kBlitHlsl, depth = kDepthHlsl, hdr = kHdrHlsl;
    static const std::vector<EffectShader> list = [] {
        // every entry AoHlsl has
        std::vector<const char*> pixel(std::begin(kAoEntries), std::end(kAoEntries));
        for (const char* e : {"surface_low", "surface_medium", "depths", "occlusion_blur", "occlusion_apply", "beneath",
                              "flattened", "ice_found"}) {
            pixel.push_back(e);
        }
        std::vector<EffectShader> jobs;
        for (bool ms : {false, true}) {
            for (const char* e : {"vs", "particle_vs"}) jobs.push_back({&AoHlsl(ms), e, true});
            for (const char* e : pixel) jobs.push_back({&AoHlsl(ms), e, false});
        }
        jobs.push_back({&FlatAoHlsl(), "vs", true});
        for (const char* e : kSurfaceEntries) jobs.push_back({&FlatAoHlsl(), e, false});
        // and the passes over the whole frame that a level's first picture needs
        for (const std::string* s : {&motion, &taa, &cas, &bloom, &blit, &depth, &hdr}) jobs.push_back({s, "vs", true});
        for (auto [s, e] : {std::pair{&motion, "motion"}, {&taa, "taa"}, {&cas, "cas"}, {&bloom, "bright"}, {&bloom, "down"},
                            {&bloom, "up"}, {&bloom, "glow"}, {&blit, "psmain"}, {&depth, "psmain"}, {&hdr, "hdr10"}}) {
            jobs.push_back({s, e, false});
        }
        for (const char* e : {"vs_edges", "vs_weights", "vs_blend"}) jobs.push_back({&SmaaHlsl(), e, true});
        for (const char* e : {"smaa_edges", "smaa_weights", "smaa_blend"}) jobs.push_back({&SmaaHlsl(), e, false});
        return jobs;
    }();
    return list;
}

}  // namespace gpu

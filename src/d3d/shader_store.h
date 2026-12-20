#pragma once
#include "d3d/backend_common.h"  // before wrl, for its windows.h

#include <wrl/client.h>

#include <cstdint>
#include <vector>

// What the renderers compiled, kept in shadercache beside the exe. Compiling a shader takes longer than a frame, and an
// effect's first show needs several: without this every start of the game stops again at its first blood, flash and body.
// Any thread.
namespace gpu::store {

enum class Code : uint64_t { Dxbc, Spirv };

// Compile's hash of the source, entry and profile; null for one not kept
Microsoft::WRL::ComPtr<ID3DBlob> Find(Code code, uint64_t hash);
void Keep(Code code, uint64_t hash, ID3DBlob* blob);

// the Direct3D 12 pipelines drawn with in the runs before, to be made ahead
std::vector<PsoKey> Pipelines();
void KeepPipeline(const PsoKey& key);

// A draw shader's recipe (backend_common.h's VertexRecipe, PixelRecipe) beside the hash it compiled to. The first time
// a new build starts, its HLSL may differ from what the kept shaders were made from: Renew makes the recipes' sources
// again (no compiling), Renewed tells a kept shader's hash now, Make finds a shader or compiles it from its recipe, and
// Warm compiles all that changed, so that an update doesn't bring back a compile at each draw's first show.
void KeepRecipe(Code code, uint64_t hash, const std::vector<uint8_t>& recipe);
enum class Renewing : uint64_t { Shaders, Pipelines };  // each done once for a build, MarkRenewed records it
void Renew(Code code, Renewing purpose);
void MarkRenewed(Code code, Renewing purpose);
uint64_t Renewed(Code code, uint64_t hash);
Microsoft::WRL::ComPtr<ID3DBlob> Make(Code code, uint64_t hash);

// The effects' shaders (occlusion, lights, surfaces, haze, visor, ice, explosions: AoHlsl) and the passes over the
// frame (motion, TAA, CAS, SMAA, bloom, blits) compiled on a thread of their own from the renderer's start, those not kept from before: after an update they would each stop the game a
// moment at their first show. Warm starts it once; Warmed waits for it, as a level loads (spirv: Vulkan's code).
void Warm(bool spirv);
void Warmed();

}  // namespace gpu::store

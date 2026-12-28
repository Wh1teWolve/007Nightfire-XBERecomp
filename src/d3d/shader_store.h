#pragma once
#include "d3d/backend_common.h"  // before wrl, for its windows.h

#include <wrl/client.h>

#include <cstdint>
#include <vector>

// What the renderers compiled, kept in shadercache beside the exe. Compiling a shader takes longer than a frame, and an
// effect's first show needs several: without this every start of the game stops again at its first blood, flash and body.
// A release also carries starter shaders in shaderseed (tools/shader_seed.py): the pipelines its test tour drew with and
// the draw shaders' recipes as templates, which hold none of the game's code, only the hash of the program or combiners
// each was made from; as the game makes that program while a level loads, the shaders made from it compile on threads,
// so even a first play has nothing to compile at a draw. Any thread.
namespace gpu::store {

enum class Code : uint64_t { Dxbc, Spirv };
enum class Pipes : uint32_t { D3D12, D3D11, Vulkan };  // whose pipeline keys

// Compile's hash of the source, entry and profile; null for one not kept
Microsoft::WRL::ComPtr<ID3DBlob> Find(Code code, uint64_t hash);
void Keep(Code code, uint64_t hash, ID3DBlob* blob);
// Find, after waiting for the starter shader of that hash if a thread is making it
Microsoft::WRL::ComPtr<ID3DBlob> FindOrWait(Code code, uint64_t hash);

// the pipelines drawn with in the runs before and in the starter set, oldest first, to be made ahead
std::vector<PsoKey> Pipelines(Pipes which);
void KeepPipeline(Pipes which, const PsoKey& key);

// A draw shader's recipe (backend_common.h's VertexRecipe, PixelRecipe) beside the hash it compiled to. The first time
// a new build starts, its HLSL may differ from what the kept shaders were made from: Renew makes the recipes' sources
// again (no compiling), Renewed tells a kept shader's hash now, Make finds a shader or compiles it from its recipe, and
// Warm compiles all that changed, so that an update doesn't bring back a compile at each draw's first show.
void KeepRecipe(Code code, uint64_t hash, const std::vector<uint8_t>& recipe);
// each done once for a build, MarkRenewed records it; Pipelines is Direct3D 12's
enum class Renewing : uint64_t { Shaders, Pipelines, Pipelines11, PipelinesVk };
void Renew(Code code, Renewing purpose);
void MarkRenewed(Code code, Renewing purpose);
uint64_t Renewed(Code code, uint64_t hash);
Microsoft::WRL::ComPtr<ID3DBlob> Make(Code code, uint64_t hash);

// The game made a vertex program or a pixel shader (d3d8.cpp): the starter shaders made from it compile now
void SeenProgram(const std::vector<uint32_t>& words);
void SeenCombiners(const uint32_t* def);
// moves on each time a starter shader is made; WaitMade waits up to ms for it to move past since
uint64_t Made();
void WaitMade(uint64_t since, uint32_t ms);
// pipelines being made ahead (ahead.h), which Making counts
void AheadBusy(int change);

// The effects' shaders (occlusion, lights, surfaces, haze, visor, ice, explosions: AoHlsl) and the passes over the
// frame (motion, TAA, CAS, SMAA, bloom, blits) compiled on threads of their own from the renderer's start, those that
// the build doesn't carry (effect_shaders.h) and that aren't kept from before: they would each stop the game a moment
// at their first show. Warm starts it once, and the starter shaders' threads (spirv: Vulkan's code).
void Warm(bool spirv);
// For a loading screen, which keeps moving while it is true: those are being made, or the starter shaders and pipelines
// of the level, these a few seconds at most.
bool Making();
// Waits for the effects' shaders, for a level that loads without such a screen.
void Warmed();

}  // namespace gpu::store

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

}  // namespace gpu::store

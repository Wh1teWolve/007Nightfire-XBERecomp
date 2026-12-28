// Compiles the effects' and passes' shaders (src/d3d/effect_shaders.h) for the runtimes to carry:
//   effect_shaders OUT [FOLDER OF dxcompiler.dll]
#include "gpu/spirv.h"  // first, for its windows.h

#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "d3d/effect_shaders.h"
#include "gpu/shaders.h"

using Microsoft::WRL::ComPtr;

int main(int argc, char** argv) {
    if (argc < 2) return std::puts("effect_shaders OUT [FOLDER OF dxcompiler.dll]"), 1;
    if (argc > 2) SetDllDirectoryW(std::filesystem::path(argv[2]).c_str());
    struct Job {
        const gpu::EffectShader* shader;
        bool spirv;
        uint64_t hash = 0;
        std::vector<uint8_t> code;
        std::string error;
        double ms = 0;
    };
    std::vector<Job> jobs;
    for (bool spirv : {false, true}) {
        for (const gpu::EffectShader& s : gpu::EffectShaders()) jobs.push_back({&s, spirv});
    }
    std::atomic<size_t> next{0};
    auto work = [&] {
        for (size_t i; (i = next++) < jobs.size();) {
            Job& j = jobs[i];
            const gpu::EffectShader& s = *j.shader;
            const char* profile = s.Profile(j.spirv);
            auto start = std::chrono::steady_clock::now();
            uint64_t seed = gpu::Hash(s.entry, std::strlen(s.entry), gpu::Hash(profile, std::strlen(profile)));
            j.hash = gpu::Hash(s.src->data(), s.src->size(), seed);
            ComPtr<ID3DBlob> blob, err;
            if (j.spirv) {
                blob = gpu::CompileSpirv(*s.src, s.entry, profile, j.error);
            } else if (FAILED(D3DCompile(s.src->data(), s.src->size(), nullptr, nullptr, nullptr, s.entry, profile,
                                         D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &blob, &err))) {
                blob = nullptr;
                j.error = err ? static_cast<const char*>(err->GetBufferPointer()) : "?";
            }
            if (blob) {
                const uint8_t* p = static_cast<const uint8_t*>(blob->GetBufferPointer());
                j.code.assign(p, p + blob->GetBufferSize());
            }
            j.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        }
    };
    std::vector<std::thread> pool;
    for (uint32_t i = std::max(std::thread::hardware_concurrency(), 1u); i; i--) pool.emplace_back(work);
    for (std::thread& t : pool) t.join();

    std::vector<gpu::BuiltShader> made;
    std::vector<uint8_t> codes;
    for (const Job& j : jobs) {
        const char* kind = j.spirv ? "spirv" : "dxbc";
        if (j.code.empty()) {
            std::fprintf(stderr, "effect_shaders: %s %s failed: %s\n", kind, j.shader->entry, j.error.c_str());
            return 1;
        }
        std::printf("%-5s %-16s %8.0f ms %7zu bytes\n", kind, j.shader->entry, j.ms, j.code.size());
        if (std::ranges::find(made, j.hash, &gpu::BuiltShader::hash) != made.end()) continue;
        made.push_back({j.hash, uint32_t(codes.size()), uint32_t(j.code.size())});
        codes.insert(codes.end(), j.code.begin(), j.code.end());
    }
    gpu::BuiltHead head{gpu::BuiltHead::kMark, uint32_t(made.size())};
    for (gpu::BuiltShader& m : made) m.at += uint32_t(sizeof(head) + made.size() * sizeof(m));
    std::ofstream out(std::filesystem::path(argv[1]), std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(&head), sizeof(head));
    out.write(reinterpret_cast<const char*>(made.data()), std::streamsize(made.size() * sizeof(made[0])));
    out.write(reinterpret_cast<const char*>(codes.data()), std::streamsize(codes.size()));
    out.close();
    return out ? 0 : 1;
}

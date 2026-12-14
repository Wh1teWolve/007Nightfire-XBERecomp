#include "d3d/shader_store.h"

#include <d3dcompiler.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <span>
#include <unordered_map>
#include <unordered_set>

#include "app/app.h"
#include "core/log.h"
#include "gpu/shaders.h"

namespace gpu::store {
namespace {

using Microsoft::WRL::ComPtr;

// Raised when the same source would compile to other code: other flags, another compiler.
constexpr uint64_t kVersion = 1;
constexpr uint32_t kMark = 0x5348444Eu;
constexpr size_t kMostBytes = size_t(96) << 20;  // past this the older half goes
constexpr size_t kMostPipelines = 3000;

enum class Kind : uint32_t { Shader = 1, Pipeline = 2 };

// before each shader's code or pipeline's key in the file
struct Record {
    uint32_t mark;
    Kind kind;
    uint32_t size;
    uint32_t check;  // of the bytes, so a torn write is found
    uint64_t key;
};

struct Store {
    std::mutex lock;
    bool opened = false;
    HANDLE file = INVALID_HANDLE_VALUE;
    std::vector<uint8_t> bytes;  // the file as it was at the start
    std::unordered_map<uint64_t, std::span<const uint8_t>> shaders;
    std::vector<PsoKey> pipelines;
    std::unordered_set<uint64_t> kept;  // shaders and pipelines in the file
};

Store& S() {
    static Store* s = new Store;  // the render thread can outlive statics
    return *s;
}

uint32_t Check(const void* p, size_t n) { return uint32_t(Hash(p, n)); }

uint64_t KeyOf(Code code, uint64_t hash) {
    uint64_t parts[] = {hash, uint64_t(code), kVersion};
    return Hash(parts, sizeof(parts));
}

// one file for each of the two games, whose runtimes are apart
std::filesystem::path Path() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&S), &self);
    wchar_t name[MAX_PATH] = {};
    GetModuleFileNameW(self, name, MAX_PATH);
    return app::ExeDir() / "shadercache" / (std::filesystem::path(name).stem().wstring() + L"-shaders.bin");
}

// the records up to the first torn one; visit(record, its bytes), returns where they end
template <class Visit>
size_t Read(const std::vector<uint8_t>& bytes, Visit visit) {
    size_t at = 0;
    while (bytes.size() - at >= sizeof(Record)) {
        Record r;
        std::memcpy(&r, &bytes[at], sizeof(r));
        if (r.mark != kMark || r.size > bytes.size() - at - sizeof(r)) break;
        std::span<const uint8_t> body(bytes.data() + at + sizeof(r), r.size);
        if (Check(body.data(), body.size()) != r.check) break;
        visit(r, body);
        at += sizeof(r) + r.size;
    }
    return at;
}

std::vector<uint8_t> NewerHalf(const std::vector<uint8_t>& bytes) {
    std::vector<uint8_t> out;
    size_t at = 0;
    Read(bytes, [&](const Record& r, std::span<const uint8_t>) {
        size_t size = sizeof(Record) + r.size;
        if (at >= bytes.size() / 2) out.insert(out.end(), bytes.begin() + ptrdiff_t(at), bytes.begin() + ptrdiff_t(at + size));
        at += size;
    });
    return out;
}

void Write(const std::filesystem::path& path, const std::vector<uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}

// under s.lock, at the first use
void Open(Store& s) {
    if (s.opened) return;
    s.opened = true;
    std::filesystem::path path = Path();
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (std::ifstream in(path, std::ios::binary | std::ios::ate); in) {
        s.bytes.resize(size_t(in.tellg()));
        in.seekg(0);
        if (!in.read(reinterpret_cast<char*>(s.bytes.data()), std::streamsize(s.bytes.size()))) s.bytes.clear();
    }
    if (s.bytes.size() > kMostBytes) {
        s.bytes = NewerHalf(s.bytes);
        Write(path, s.bytes);
    }
    size_t end = Read(s.bytes, [&](const Record& r, std::span<const uint8_t> body) {
        if (!s.kept.insert(r.key).second) return;
        if (r.kind == Kind::Shader) s.shaders[r.key] = body;
        if (r.kind == Kind::Pipeline && body.size() == sizeof(PsoKey)) {
            std::memcpy(&s.pipelines.emplace_back(), body.data(), sizeof(PsoKey));
        }
    });
    // what comes after a torn record could not be read again
    if (end < s.bytes.size()) std::filesystem::resize_file(path, end, ec);
    if (s.pipelines.size() > kMostPipelines) {
        s.pipelines.erase(s.pipelines.begin(), s.pipelines.end() - ptrdiff_t(kMostPipelines));
    }
    s.file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                         OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    LOGR("shaders: %zu kept from before, %zu pipelines", s.shaders.size(), s.pipelines.size());
}

// under s.lock; in one write, as a second copy of the game can have the file open too
void Append(Store& s, Kind kind, uint64_t key, const void* p, size_t n) {
    if (s.file == INVALID_HANDLE_VALUE || !s.kept.insert(key).second) return;
    Record r{kMark, kind, uint32_t(n), Check(p, n), key};
    std::vector<uint8_t> bytes(sizeof(r) + n);
    std::memcpy(bytes.data(), &r, sizeof(r));
    std::memcpy(bytes.data() + sizeof(r), p, n);
    DWORD written = 0;
    WriteFile(s.file, bytes.data(), DWORD(bytes.size()), &written, nullptr);
}

}  // namespace

ComPtr<ID3DBlob> Find(Code code, uint64_t hash) {
    Store& s = S();
    std::span<const uint8_t> body;
    {
        std::lock_guard l(s.lock);
        Open(s);
        auto it = s.shaders.find(KeyOf(code, hash));
        if (it == s.shaders.end()) return nullptr;
        body = it->second;
    }
    ComPtr<ID3DBlob> blob;
    if (FAILED(D3DCreateBlob(body.size(), &blob))) return nullptr;
    std::memcpy(blob->GetBufferPointer(), body.data(), body.size());
    return blob;
}

void Keep(Code code, uint64_t hash, ID3DBlob* blob) {
    if (!blob) return;
    Store& s = S();
    std::lock_guard l(s.lock);
    Open(s);
    Append(s, Kind::Shader, KeyOf(code, hash), blob->GetBufferPointer(), blob->GetBufferSize());
}

std::vector<PsoKey> Pipelines() {
    Store& s = S();
    std::lock_guard l(s.lock);
    Open(s);
    return s.pipelines;
}

void KeepPipeline(const PsoKey& key) {
    Store& s = S();
    std::lock_guard l(s.lock);
    Open(s);
    Append(s, Kind::Pipeline, Hash(&key, sizeof(key), kVersion), &key, sizeof(key));
}

}  // namespace gpu::store

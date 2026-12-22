#include "d3d/shader_store.h"

#include <d3dcompiler.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <span>
#include <unordered_map>
#include <unordered_set>

#include "app/app.h"
#include "core/log.h"
#include "d3d/smaa_shader.h"
#include "gpu/shaders.h"
#include "gpu/spirv.h"

namespace gpu::store {
namespace {

using Microsoft::WRL::ComPtr;

// Raised when the same source would compile to other code: other flags, another compiler.
constexpr uint64_t kVersion = 1;
constexpr uint32_t kMark = 0x5348444Eu;
constexpr size_t kMostBytes = size_t(96) << 20;  // past this the older half goes
constexpr size_t kMostPipelines = 4000;  // of each renderer's

// Pipeline is Direct3D 12's; Template a recipe without the game's code (backend_common.h), the starter set's own; Tried
// marks a template whose shader was found or made for a build
enum class Kind : uint32_t { Shader = 1, Pipeline = 2, Recipe = 3, Renewed = 4, Template = 5, Pipeline11 = 6, PipelineVk = 7,
                             Tried = 8 };

Kind PipeKind(Pipes which) {
    if (which == Pipes::D3D11) return Kind::Pipeline11;
    if (which == Pipes::Vulkan) return Kind::PipelineVk;
    return Kind::Pipeline;
}

struct KeptTemplate {
    TemplateFrom kind;
    uint64_t from;
    uint64_t key;
    std::span<const uint8_t> body;
};

struct KeptRecipe {
    Code code;
    uint64_t hash;
    std::span<const uint8_t> body;
};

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
    std::vector<uint8_t> seed;   // shaderseed's, read only
    std::unordered_map<uint64_t, std::span<const uint8_t>> shaders;
    std::vector<PsoKey> pipelines[3];  // by Pipes
    std::vector<KeptTemplate> templates;  // the seed's first
    std::unordered_multimap<uint64_t, size_t> templates_from;  // by what they are made from
    std::unordered_set<uint64_t> kept;  // shaders and pipelines in the file
    std::unordered_map<uint64_t, std::vector<uint8_t>> made;  // shaders made this run: the file is read only at the start
    std::vector<KeptRecipe> recipes;  // from the file
};

Store& S() {
    static Store* s = new Store;  // the render thread can outlive statics
    return *s;
}

void StartStarters(Code code);
void WaitStarters();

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

// the release's starter set, beside it
std::filesystem::path SeedPath() {
    std::filesystem::path own = Path();
    return own.parent_path().parent_path() / "shaderseed" / (own.stem().wstring() + L".seed");
}

bool ReadFile(const std::filesystem::path& path, std::vector<uint8_t>& bytes) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return false;
    bytes.resize(size_t(in.tellg()));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()))) bytes.clear();
    return true;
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
    ReadFile(path, s.bytes);
    if (s.bytes.size() > kMostBytes) {
        s.bytes = NewerHalf(s.bytes);
        Write(path, s.bytes);
    }
    auto visit = [&](bool seed, const Record& r, std::span<const uint8_t> body) {
        // a build's own marks, which another build's seed can't hold
        if (seed && (r.kind == Kind::Renewed || r.kind == Kind::Tried)) return;
        if (!s.kept.insert(r.key).second) return;
        if (r.kind == Kind::Shader) s.shaders[r.key] = body;
        for (Pipes p : {Pipes::D3D12, Pipes::D3D11, Pipes::Vulkan}) {
            if (r.kind == PipeKind(p) && body.size() == sizeof(PsoKey)) {
                std::memcpy(&s.pipelines[size_t(p)].emplace_back(), body.data(), sizeof(PsoKey));
            }
        }
        if (r.kind == Kind::Recipe && body.size() > 16) {
            uint64_t head[2];
            std::memcpy(head, body.data(), sizeof(head));
            s.recipes.push_back({Code(head[0]), head[1], body.subspan(16)});
        }
        if (r.kind == Kind::Template && body.size() > 16) {
            uint32_t kind;
            uint64_t from;
            std::memcpy(&kind, body.data(), 4);
            std::memcpy(&from, body.data() + 8, 8);
            s.templates_from.emplace(from, s.templates.size());
            s.templates.push_back({TemplateFrom(kind), from, r.key, body});
        }
    };
    if (ReadFile(SeedPath(), s.seed)) {
        Read(s.seed, [&](const Record& r, std::span<const uint8_t> body) { visit(true, r, body); });
    }
    size_t seeded = s.templates.size(), seeded_pipes = s.pipelines[0].size() + s.pipelines[1].size() + s.pipelines[2].size();
    size_t end = Read(s.bytes, [&](const Record& r, std::span<const uint8_t> body) { visit(false, r, body); });
    // what comes after a torn record could not be read again
    if (end < s.bytes.size()) std::filesystem::resize_file(path, end, ec);
    for (std::vector<PsoKey>& keys : s.pipelines) {
        // the oldest half, the starter set and the first runs', and the newest
        if (keys.size() > kMostPipelines) {
            keys.erase(keys.begin() + ptrdiff_t(kMostPipelines / 2), keys.end() - ptrdiff_t(kMostPipelines / 2));
        }
    }
    if (!s.seed.empty()) LOGR("shaders: the starter set has %zu templates, %zu pipelines", seeded, seeded_pipes);
    s.file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                         OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    LOGR("shaders: %zu kept from before, %zu pipelines", s.shaders.size(),
         s.pipelines[0].size() + s.pipelines[1].size() + s.pipelines[2].size());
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
        uint64_t key = KeyOf(code, hash);
        auto it = s.shaders.find(key);
        if (it != s.shaders.end()) {
            body = it->second;
        } else {
            auto m = s.made.find(key);
            if (m == s.made.end()) return nullptr;
            ComPtr<ID3DBlob> blob;
            if (FAILED(D3DCreateBlob(m->second.size(), &blob))) return nullptr;
            std::memcpy(blob->GetBufferPointer(), m->second.data(), m->second.size());
            return blob;
        }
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
    uint64_t key = KeyOf(code, hash);
    const uint8_t* p = static_cast<const uint8_t*>(blob->GetBufferPointer());
    if (!s.shaders.count(key)) s.made.try_emplace(key, p, p + blob->GetBufferSize());
    Append(s, Kind::Shader, key, p, blob->GetBufferSize());
}

std::vector<PsoKey> Pipelines(Pipes which) {
    Store& s = S();
    std::lock_guard l(s.lock);
    Open(s);
    return s.pipelines[size_t(which)];
}

void KeepPipeline(Pipes which, const PsoKey& key) {
    Store& s = S();
    std::lock_guard l(s.lock);
    Open(s);
    uint64_t seed = which == Pipes::D3D12 ? kVersion : Hash(&which, sizeof(which), kVersion);
    Append(s, PipeKind(which), Hash(&key, sizeof(key), seed), &key, sizeof(key));
}

namespace {

uint64_t RecipeKey(Code code, uint64_t hash) {
    uint64_t parts[] = {hash, uint64_t(code), kVersion, 0x52};
    return Hash(parts, sizeof(parts));
}

// this build: the runtime's size and time
uint64_t Build() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&RecipeKey), &self);
    wchar_t name[MAX_PATH] = {};
    GetModuleFileNameW(self, name, MAX_PATH);
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(name, GetFileExInfoStandard, &a)) return 0;
    uint64_t parts[] = {uint64_t(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime,
                        uint64_t(a.nFileSizeHigh) << 32 | a.nFileSizeLow};
    return Hash(parts, sizeof(parts));
}

// the recipes renewed for this build, the file's record of it: for, their shaders compiled or (Direct3D 12) the
// pipelines' keys brought up to date
uint64_t RenewedKey(Code code, Renewing purpose) {
    uint64_t parts[] = {Build(), uint64_t(code), kVersion, 0x53 + uint64_t(purpose)};
    return Hash(parts, sizeof(parts));
}

const char* Profile(Code code, bool vertex) {
    if (code == Code::Spirv) return vertex ? "vs_6_0" : "ps_6_0";
    return vertex ? "vs_5_0" : "ps_5_0";
}

ComPtr<ID3DBlob> CompileNow(Code code, const std::string& src, const char* entry, const char* profile) {
    ComPtr<ID3DBlob> blob;
    if (code == Code::Spirv) {
        std::string errors;
        return CompileSpirv(src, entry, profile, errors);
    }
    ComPtr<ID3DBlob> err;
    if (FAILED(D3DCompile(src.data(), src.size(), nullptr, nullptr, nullptr, entry, profile,
                          D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &blob, &err))) return nullptr;
    return blob;
}

uint64_t SourceHash(const std::string& src, const char* entry, const char* profile);

struct Fresh {
    std::string src;
    bool vertex;
};
struct Renewal {
    bool done = false;
    std::unordered_map<uint64_t, uint64_t> moved;  // old hash, new
    std::unordered_map<uint64_t, Fresh> fresh;     // by new hash: those to compile
};
std::mutex g_renew_lock;
Renewal g_renewal[2];

}  // namespace

void MarkRenewed(Code code, Renewing purpose) {
    Store& s = S();
    std::lock_guard l(s.lock);
    Open(s);
    uint64_t stamp = Build();
    Append(s, Kind::Renewed, RenewedKey(code, purpose), &stamp, sizeof(stamp));
}

void KeepRecipe(Code code, uint64_t hash, const std::vector<uint8_t>& recipe) {
    Store& s = S();
    std::lock_guard l(s.lock);
    Open(s);
    uint64_t key = RecipeKey(code, hash);
    if (s.kept.count(key)) return;
    std::vector<uint8_t> body(16 + recipe.size());
    uint64_t head[2] = {uint64_t(code), hash};
    std::memcpy(body.data(), head, sizeof(head));
    std::memcpy(body.data() + 16, recipe.data(), recipe.size());
    Append(s, Kind::Recipe, key, body.data(), body.size());
    TemplateFrom kind;
    uint64_t from;
    std::vector<uint8_t> t = RecipeTemplate(recipe.data(), recipe.size(), kind, from);
    if (!t.empty()) Append(s, Kind::Template, Hash(t.data(), t.size(), kVersion ^ 0x54), t.data(), t.size());
}

void Renew(Code code, Renewing purpose) {
    std::lock_guard r(g_renew_lock);
    Renewal& n = g_renewal[code == Code::Spirv];
    if (n.done) return;
    Store& s = S();
    std::vector<KeptRecipe> recipes;
    {
        std::lock_guard l(s.lock);
        Open(s);
        if (s.kept.count(RenewedKey(code, purpose))) return;  // done for this build in a run before
        n.done = true;
        for (const KeptRecipe& k : s.recipes) {
            if (k.code == code) recipes.push_back(k);
        }
    }
    LARGE_INTEGER start, now, freq;
    QueryPerformanceCounter(&start);
    for (const KeptRecipe& k : recipes) {
        Fresh f;
        if (!RecipeHlsl(k.body.data(), k.body.size(), f.src, f.vertex)) continue;
        uint64_t hash = SourceHash(f.src, "main", Profile(code, f.vertex));
        if (hash == k.hash) continue;
        n.moved[k.hash] = hash;
        std::vector<uint8_t> recipe(k.body.begin(), k.body.end());
        KeepRecipe(code, hash, recipe);
        n.fresh.try_emplace(hash, std::move(f));
    }
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    LOGR("shaders: %zu of %zu draw shaders changed with this build (%.0f ms)", n.fresh.size(), recipes.size(),
         double(now.QuadPart - start.QuadPart) * 1000.0 / double(freq.QuadPart));
}

uint64_t Renewed(Code code, uint64_t hash) {
    std::lock_guard r(g_renew_lock);
    const Renewal& n = g_renewal[code == Code::Spirv];
    auto it = n.moved.find(hash);
    return it == n.moved.end() ? hash : it->second;
}

ComPtr<ID3DBlob> Make(Code code, uint64_t hash) {
    if (ComPtr<ID3DBlob> kept = Find(code, hash)) return kept;
    const Fresh* f = nullptr;
    {
        std::lock_guard r(g_renew_lock);
        const Renewal& n = g_renewal[code == Code::Spirv];
        auto it = n.fresh.find(hash);
        if (it != n.fresh.end()) f = &it->second;  // the map stays as it is once renewed
    }
    if (!f) return nullptr;
    ComPtr<ID3DBlob> blob = CompileNow(code, f->src, "main", Profile(code, f->vertex));
    if (blob) Keep(code, hash, blob.Get());
    return blob;
}

namespace {

std::mutex g_warm_lock;
std::condition_variable g_warm_done;
bool g_warming = false;
bool g_warm_started[2] = {};  // by code: a renderer started after another warms its own

// as the renderers' Compile hashes it: the source, then the entry and its profile
uint64_t SourceHash(const std::string& src, const char* entry, const char* profile) {
    uint64_t profile_seed = Hash(profile, std::strlen(profile));
    uint64_t entry_seed = Hash(entry, std::strlen(entry), profile_seed);
    return Hash(src.data(), src.size(), entry_seed);
}

void WarmAll(bool spirv) {
    // every entry AoHlsl has; one a source lacks fails and is passed over
    static const char* const kVertex[] = {"vs", "particle_vs"};
    std::vector<const char*> pixel(std::begin(kAoEntries), std::end(kAoEntries));
    pixel.insert(pixel.end(), std::begin(kSurfaceEntries), std::end(kSurfaceEntries));
    for (const char* e : {"depths", "occlusion_blur", "occlusion_apply", "beneath", "flattened", "ice_found"}) pixel.push_back(e);
    Code code = spirv ? Code::Spirv : Code::Dxbc;
    LARGE_INTEGER start, now, freq;
    QueryPerformanceCounter(&start);
    struct Job {
        const std::string* src;
        const char* entry;
        bool vertex;
    };
    std::vector<Job> jobs;
    for (bool ms : {false, true}) {
        for (const char* e : kVertex) jobs.push_back({&AoHlsl(ms), e, true});
        for (const char* e : pixel) jobs.push_back({&AoHlsl(ms), e, false});
    }
    jobs.push_back({&FlatAoHlsl(), "vs", true});
    for (const char* e : kSurfaceEntries) jobs.push_back({&FlatAoHlsl(), e, false});
    // and the passes over the whole frame that a level's first picture needs: the motion, TAA, CAS, SMAA, bloom,
    // the blits, the depth's copy and HDR's output, a second's compiling in its first frame otherwise
    static const std::string motion = kMotionHlsl, taa = kTaaHlsl, cas = CasHlsl(), bloom = kBloomHlsl,
                             blit = kBlitHlsl, depth = kDepthHlsl, hdr = kHdrHlsl,
                             smaa = std::string(kSmaaConfig) + kSmaaHlsl + kSmaaPasses;
    for (const std::string* s : {&motion, &taa, &cas, &bloom, &blit, &depth, &hdr}) jobs.push_back({s, "vs", true});
    for (auto [s, e] : {std::pair{&motion, "motion"}, {&taa, "taa"}, {&cas, "cas"}, {&bloom, "bright"}, {&bloom, "down"},
                        {&bloom, "up"}, {&bloom, "glow"}, {&blit, "psmain"}, {&depth, "psmain"}, {&hdr, "hdr10"}}) {
        jobs.push_back({s, e, false});
    }
    for (const char* e : {"vs_edges", "vs_weights", "vs_blend"}) jobs.push_back({&smaa, e, true});
    for (const char* e : {"smaa_edges", "smaa_weights", "smaa_blend"}) jobs.push_back({&smaa, e, false});
    // and the draw shaders of the runs before whose HLSL this build changed
    Renew(code, Renewing::Shaders);
    std::vector<uint64_t> fresh;
    {
        std::lock_guard r(g_renew_lock);
        for (const auto& [hash, f] : g_renewal[spirv].fresh) fresh.push_back(hash);
    }
    std::atomic<size_t> next{0};
    std::atomic<uint32_t> made{0}, remade{0};
    auto work = [&] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        for (size_t i; (i = next++) < jobs.size() + fresh.size();) {
            if (i >= jobs.size()) {
                uint64_t hash = fresh[i - jobs.size()];
                if (!Find(code, hash) && Make(code, hash)) remade++;
                continue;
            }
            const Job& j = jobs[i];
            const char* profile = spirv ? (j.vertex ? "vs_6_0" : "ps_6_0") : (j.vertex ? "vs_5_0" : "ps_5_0");
            uint64_t hash = SourceHash(*j.src, j.entry, profile);
            if (Find(code, hash)) continue;
            ComPtr<ID3DBlob> blob;
            if (spirv) {
                std::string errors;
                blob = CompileSpirv(*j.src, j.entry, profile, errors);
            } else {
                ComPtr<ID3DBlob> err;
                if (FAILED(D3DCompile(j.src->data(), j.src->size(), nullptr, nullptr, nullptr, j.entry, profile,
                                      D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &blob, &err))) blob = nullptr;
            }
            if (!blob) continue;
            Keep(code, hash, blob.Get());
            made++;
        }
    };
    // a few at once, half the cores at most: the game goes on loading beside them
    uint32_t threads = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u);
    std::vector<std::thread> pool;
    for (uint32_t i = 1; i < threads; i++) pool.emplace_back(work);
    work();
    for (std::thread& t : pool) t.join();
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    if (remade) LOGR("shaders: %u draw shaders changed by this build made ahead", remade.load());
    MarkRenewed(code, Renewing::Shaders);  // all of them: the next start needn't look again
    if (made) LOGR("shaders: %u effect and pass shaders made ahead in %.0f ms", made.load(), double(now.QuadPart - start.QuadPart) * 1000.0 / double(freq.QuadPart));
}

}  // namespace

void Warm(bool spirv) {
    {
        std::lock_guard l(g_warm_lock);
        if (g_warm_started[spirv] || g_warming) return;
        g_warm_started[spirv] = g_warming = true;
    }
    AoHlsl(false), AoHlsl(true), FlatAoHlsl();  // made here, not on two threads at once
    StartStarters(spirv ? Code::Spirv : Code::Dxbc);
    std::thread([spirv] {
        WarmAll(spirv);
        std::lock_guard l(g_warm_lock);
        g_warming = false;
        g_warm_done.notify_all();
    }).detach();
}

void Warmed() {
    {
        std::unique_lock l(g_warm_lock);
        if (g_warming) {
            LOGR("shaders: a level waits for the effect shaders");
            g_warm_done.wait(l, [] { return !g_warming; });
        }
    }
    WaitStarters();
}

namespace {

// the starter shaders: templates filled as the game makes their programs, compiled on threads of their own
struct Job {
    size_t tmpl;
    std::vector<uint8_t> recipe;
};
struct Starters {
    std::mutex lock;
    std::condition_variable wake, done;
    std::deque<Job> jobs;
    std::unordered_set<size_t> queued;   // templates
    std::unordered_set<uint64_t> making; // the hashes being compiled
    std::unordered_set<uint64_t> seen;   // programs and combiners
    bool started = false;
    Code code = Code::Dxbc;
    uint32_t busy = 0;  // jobs running
    int ahead = 0;      // ahead.h's threads at work
    uint64_t made = 0;
    uint32_t compiled = 0;
};
Starters& T() {
    static Starters* t = new Starters;
    return *t;
}

uint64_t TriedKey(uint64_t tmpl_key, Code code) {
    uint64_t parts[] = {tmpl_key, uint64_t(code), kVersion, Build(), 0x54};
    return Hash(parts, sizeof(parts));
}

// under t.lock
void Queue(Starters& t, Job job, bool first) {
    if (!t.queued.insert(job.tmpl).second) return;
    if (first) t.jobs.push_front(std::move(job));
    else t.jobs.push_back(std::move(job));
    t.wake.notify_one();
}

void RunStarters() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    Starters& t = T();
    for (;;) {
        Job job;
        Code code;
        {
            std::unique_lock l(t.lock);
            t.wake.wait(l, [&] { return !t.jobs.empty(); });
            job = std::move(t.jobs.front());
            t.jobs.pop_front();
            t.busy++;
            code = t.code;
        }
        std::string src;
        bool vertex = false;
        uint64_t tmpl_key = 0;
        {
            Store& s = S();
            std::lock_guard l(s.lock);
            tmpl_key = s.templates[job.tmpl].key;
        }
        bool made = false;
        if (RecipeHlsl(job.recipe.data(), job.recipe.size(), src, vertex)) {
            const char* profile = Profile(code, vertex);
            uint64_t hash = SourceHash(src, "main", profile);
            if (!Find(code, hash)) {
                {
                    std::lock_guard l(t.lock);
                    t.making.insert(hash);
                }
                ComPtr<ID3DBlob> blob = CompileNow(code, src, "main", profile);
                if (blob) {
                    Keep(code, hash, blob.Get());
                    KeepRecipe(code, hash, job.recipe);
                    made = true;
                }
                std::lock_guard l(t.lock);
                t.making.erase(hash);
            }
            Store& s = S();
            std::lock_guard l(s.lock);
            uint64_t stamp = Build();
            Append(s, Kind::Tried, TriedKey(tmpl_key, code), &stamp, sizeof(stamp));
        }
        std::lock_guard l(t.lock);
        t.busy--;
        if (made) t.made++, t.compiled++;
        t.done.notify_all();
    }
}

// the store's templates made from: none (from 0) or this program or combiners, filled; under neither lock
void QueueFrom(uint64_t from, const std::vector<uint32_t>* program, const uint32_t* def, bool first) {
    Starters& t = T();
    {
        std::lock_guard l(t.lock);
        if (from && !t.seen.insert(from).second) return;
    }
    std::vector<Job> jobs;
    {
        Store& s = S();
        std::lock_guard l(s.lock);
        Open(s);
        Code code = t.code;  // read without its lock: set once before the threads start
        auto add = [&](size_t i) {
            const KeptTemplate& k = s.templates[i];
            if (s.kept.count(TriedKey(k.key, code))) return;
            Job job{i, {}};
            if (FillTemplate(k.body.data(), k.body.size(), program, def, job.recipe)) jobs.push_back(std::move(job));
        };
        if (from) {
            auto [a, b] = s.templates_from.equal_range(from);
            for (auto it = a; it != b; ++it) add(it->second);
        } else {
            for (size_t i = 0; i < s.templates.size(); i++)
                if (s.templates[i].kind == TemplateFrom::Nothing) add(i);
        }
    }
    if (jobs.empty()) return;
    std::lock_guard l(t.lock);
    if (first) {
        for (auto it = jobs.rbegin(); it != jobs.rend(); ++it) Queue(t, std::move(*it), true);
    } else {
        for (Job& j : jobs) Queue(t, std::move(j), false);
    }
}

void StartStarters(Code code) {
    Starters& t = T();
    {
        std::lock_guard l(t.lock);
        if (t.started) return;
        t.started = true;
        t.code = code;
    }
    {
        Store& s = S();
        std::lock_guard l(s.lock);
        Open(s);
        if (s.templates.empty()) return;
    }
    // those made from nothing of the game's, in the order the tour met them; a program seen comes before them
    std::thread([] { QueueFrom(0, nullptr, nullptr, false); }).detach();
    uint32_t threads = std::clamp(std::thread::hardware_concurrency() / 4, 1u, 3u);
    for (uint32_t i = 0; i < threads; i++) std::thread(RunStarters).detach();
}

// as a level loads: what is being made for it, a few seconds at most once a load
void WaitStarters() {
    using Clock = std::chrono::steady_clock;
    static Clock::time_point last{}, until{};
    Clock::time_point now = Clock::now();
    bool fresh = now - last > std::chrono::seconds(2);
    last = now;
    if (fresh) until = now + std::chrono::seconds(4);
    Starters& t = T();
    std::unique_lock l(t.lock);
    auto idle = [&] { return t.jobs.empty() && !t.busy && t.ahead <= 0; };
    if (idle() || now >= until) return;
    size_t jobs = t.jobs.size() + t.busy;
    int ahead = t.ahead;
    t.done.wait_until(l, until, idle);
    LOGR("shaders: a level waited %.0f ms for %zu starter shaders and %d pipeline threads%s",
         std::chrono::duration<double, std::milli>(Clock::now() - now).count(), jobs, ahead, idle() ? "" : ", not done");
    last = Clock::now();
}

}  // namespace

ComPtr<ID3DBlob> FindOrWait(Code code, uint64_t hash) {
    if (ComPtr<ID3DBlob> kept = Find(code, hash)) return kept;
    Starters& t = T();
    {
        std::unique_lock l(t.lock);
        if (!t.making.count(hash)) return nullptr;
        t.done.wait_for(l, std::chrono::seconds(5), [&] { return !t.making.count(hash); });
    }
    return Find(code, hash);
}

void SeenProgram(const std::vector<uint32_t>& words) {
    if (words.empty()) return;
    QueueFrom(ProgramHash(words.data(), words.size()), &words, nullptr, true);
}

void SeenCombiners(const uint32_t* def) { QueueFrom(CombinersHash(def), nullptr, def, true); }

uint64_t Made() {
    Starters& t = T();
    std::lock_guard l(t.lock);
    return t.made;
}

void WaitMade(uint64_t since, uint32_t ms) {
    Starters& t = T();
    std::unique_lock l(t.lock);
    t.done.wait_for(l, std::chrono::milliseconds(ms), [&] { return t.made != since; });
}

void AheadBusy(int change) {
    Starters& t = T();
    std::lock_guard l(t.lock);
    t.ahead += change;
    t.done.notify_all();
}

}  // namespace gpu::store

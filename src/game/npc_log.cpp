// TEMPORARY diagnostics, not for merging: logs what a character (object type 2) does from the shot that kills it to
// the body's removal, to find the delay before the death animation and how long bodies stay.
//
// It writes to logs/npc.log beside the exe: the AI events sent to a character (0x4E320), its hit reactions
// (0x31830), the bullet contacts on characters (from impacts.cpp) and, each frame (0x31530, the character update),
// any change to the fields below, for characters that were hit or are dead.
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "kernel/memory.h"
#include "xdk/hle.h"

namespace game {
void NpcLogHit(uint32_t object, uint32_t shot);
}

namespace {

using kernel::G;
using kernel::R32;

constexpr uint32_t kGameTime = 0x1F65B4;
constexpr uint32_t kObjectType = 0xDB;
constexpr uint32_t kObjectData = 0xBC;
constexpr int kMaxLines = 40000;

std::mutex g_mutex;
FILE* g_file = nullptr;
int g_lines = 0;
auto g_start = std::chrono::steady_clock::now();

void Log(const char* fmt, ...) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_lines >= kMaxLines) return;
    if (!g_file) {
        wchar_t path[MAX_PATH] = {};
        DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
        std::wstring file(path, length);
        file = file.substr(0, file.find_last_of(L"\\/") + 1) + L"logs\\npc.log";
        g_file = _wfopen(file.c_str(), L"w");
        if (!g_file) return;
    }
    double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_start).count();
    std::fprintf(g_file, "%9.3f g%08X ", t, R32(kGameTime));
    va_list args;
    va_start(args, fmt);
    std::vfprintf(g_file, fmt, args);
    va_end(args);
    std::fputc('\n', g_file);
    std::fflush(g_file);
    g_lines++;
}

// the fields watched, by offset in the object (o) or its data (d), and size
struct Field {
    char where;
    uint32_t offset;
    uint8_t size;  // 1, 2, 4 or 0 for a float
};
constexpr Field kFields[] = {
    {'o', 0xDB, 1},  {'o', 0xDA, 1},  {'o', 0xCC, 4},  {'o', 0xD6, 1},  {'o', 0xD0, 2},  {'o', 0xC8, 4},
    {'d', 0x90, 0},  {'d', 0x94, 0},  {'d', 0x98, 1},  {'d', 0x9F, 1},  {'d', 0xA4, 0},  {'d', 0xA8, 1},
    {'d', 0xA9, 1},  {'d', 0xAA, 1},  {'d', 0xAB, 1},  {'d', 0xBC, 2},  {'d', 0xBE, 2},  {'d', 0xC0, 2},
    {'d', 0xC4, 4},  {'d', 0x18, 1},  {'d', 0x19, 1},  {'d', 0x1F, 1},  {'d', 0x23, 1},  {'d', 0x24, 1},
    {'d', 0x26, 1},  {'d', 0x37C, 2}, {'d', 0x380, 2}, {'d', 0x3F4, 4}, {'d', 0x3F8, 4}, {'d', 0x450, 4},
    {'d', 0x468, 2}, {'d', 0x49E, 2}, {'d', 0x4A0, 2}, {'d', 0x630, 4}, {'d', 0x684, 0}, {'d', 0x688, 0},
    {'d', 0x6C8, 4}, {'d', 0x728, 0}, {'d', 0x72C, 0}, {'d', 0x76C, 4},
};
constexpr size_t kFieldCount = sizeof(kFields) / sizeof(kFields[0]);
// the two animation channels, dumped whole while a character is in its death window
constexpr uint32_t kChannels[] = {0x634, 0x6D8};
constexpr uint32_t kChannelSize = 0xA4;

struct Watch {
    uint32_t values[kFieldCount] = {};
    uint8_t channels[2][kChannelSize] = {};
    bool seen = false;
    bool hit = false;  // hit or sent an event since spawn
    bool dead = false;
    double last = 0;   // host time of its last update
    uint32_t data = 0;
};
std::map<uint32_t, Watch> g_watch;  // by object

double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now() - g_start).count(); }

uint32_t Read(uint32_t object, uint32_t data, const Field& f) {
    uint32_t at = (f.where == 'o' ? object : data) + f.offset;
    switch (f.size) {
    case 1: return G<uint8_t>(at);
    case 2: return G<uint16_t>(at);
    default: return R32(at);
    }
}

std::string Show(const Field& f, uint32_t v) {
    char buf[48];
    if (f.size == 0) {
        float x;
        std::memcpy(&x, &v, 4);
        std::snprintf(buf, sizeof(buf), "%c%X=%g", f.where, f.offset, x);
    } else {
        std::snprintf(buf, sizeof(buf), "%c%X=%X", f.where, f.offset, v);
    }
    return buf;
}

void Sample(uint32_t object) {
    uint32_t data = R32(object + kObjectData);
    if (!data) return;
    Watch& w = g_watch[object];
    w.last = Now();
    w.data = data;
    float health;
    uint32_t h = R32(data + 0x90);
    std::memcpy(&health, &h, 4);
    if (health <= 0.0f && !w.dead) {
        w.dead = true;
        Log("DEAD obj=%08X data=%08X type=%X", object, data, G<uint8_t>(object + kObjectType));
    }
    std::string changes;
    for (size_t i = 0; i < kFieldCount; i++) {
        uint32_t v = Read(object, data, kFields[i]);
        if (!w.seen || v != w.values[i]) {
            changes += ' ';
            changes += Show(kFields[i], v);
            w.values[i] = v;
        }
    }
    bool first = !w.seen;
    w.seen = true;
    if (first) {
        Log("NEW obj=%08X data=%08X%s", object, data, changes.c_str());
        changes.clear();
    } else if (!changes.empty() && (w.hit || w.dead)) {
        Log("CHG obj=%08X%s", object, changes.c_str());
    }
    if (!w.dead && !w.hit) return;
    for (int c = 0; c < 2; c++) {
        const uint8_t* now = static_cast<const uint8_t*>(kernel::HostPtr(data + kChannels[c]));
        if (std::memcmp(now, w.channels[c], kChannelSize) == 0) continue;
        std::string hex;
        for (uint32_t i = 0; i < kChannelSize; i += 4) {
            uint32_t a, b;
            std::memcpy(&a, now + i, 4);
            std::memcpy(&b, w.channels[c] + i, 4);
            if (a == b) continue;
            float f;
            std::memcpy(&f, &a, 4);
            char buf[48];
            std::snprintf(buf, sizeof(buf), " +%X=%08X(%g)", i, a, f);
            hex += buf;
        }
        std::memcpy(w.channels[c], now, kChannelSize);
        Log("ANIM obj=%08X ch%X%s", object, kChannels[c], hex.c_str());
    }
}

// objects not updated for a while are gone
void Sweep() {
    static double next = 0;
    double now = Now();
    if (now < next) return;
    next = now + 0.5;
    for (auto it = g_watch.begin(); it != g_watch.end();) {
        if (now - it->second.last > 1.0) {
            if (it->second.hit || it->second.dead) Log("GONE obj=%08X", it->first);
            it = g_watch.erase(it);
        } else {
            ++it;
        }
    }
}

uint32_t ObjectOfBrain(uint32_t brain) {
    for (auto& [object, w] : g_watch) {
        if (w.data && w.data + 0xEC == brain) return object;
    }
    return 0;
}

}  // namespace

void game::NpcLogHit(uint32_t object, uint32_t shot) {
    uint32_t data = R32(object + kObjectData);
    float health = 0;
    if (data) {
        uint32_t h = R32(data + 0x90);
        std::memcpy(&health, &h, 4);
    }
    auto it = g_watch.find(object);
    if (it != g_watch.end()) it->second.hit = true;
    Log("SHOT obj=%08X shot=%08X type=%X health=%g", object, shot, G<uint8_t>(object + kObjectType), health);
}

// the character update, cdecl (object)
X86_EXTERN_FUNC(__imp__sub_00031530);
X86_FUNC(sub_00031530) {
    uint32_t object = R32(ctx.esp + 4);
    __imp__sub_00031530(ctx, base);
    if (object) Sample(object);
    Sweep();
}

// an AI event, cdecl (brain, event, value)
X86_EXTERN_FUNC(__imp__sub_0004E320);
X86_FUNC(sub_0004E320) {
    uint32_t brain = R32(ctx.esp + 4);
    uint32_t event = R32(ctx.esp + 8);
    uint32_t value = R32(ctx.esp + 12);
    uint32_t object = ObjectOfBrain(brain);
    if (object) {
        g_watch[object].hit = true;
        Log("EVENT obj=%08X event=%X value=%X", object, event, value);
    }
    __imp__sub_0004E320(ctx, base);
}

// a hit reaction, cdecl (object, kind, cause, 0)
X86_EXTERN_FUNC(__imp__sub_00031830);
X86_FUNC(sub_00031830) {
    uint32_t object = R32(ctx.esp + 4);
    uint32_t kind = R32(ctx.esp + 8);
    uint32_t cause = R32(ctx.esp + 12);
    if (object) {
        auto it = g_watch.find(object);
        if (it != g_watch.end()) it->second.hit = true;
        Log("REACT obj=%08X kind=%X cause=%08X", object, kind, cause);
    }
    __imp__sub_00031830(ctx, base);
}

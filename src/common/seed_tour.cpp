#include "common/seed_tour.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <vector>

#include "core/log.h"

namespace tour {
namespace {

struct Tour {
    std::string at_path;
    std::vector<Step> steps;
    size_t at = 0;
};

const Tour* Read() {
    const char* path = std::getenv("XBE_SEED_TOUR");
    if (!path || !*path) return nullptr;
    Tour* t = new Tour;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        std::string level;
        Step s;
        if (!(words >> level) || level[0] == '#' || !(words >> s.seconds)) continue;
        s.level = uint32_t(std::strtoul(level.c_str(), nullptr, 16));
        words >> s.keys;
        t->steps.push_back(s);
    }
    t->at_path = std::string(path) + ".at";
    std::ifstream at(t->at_path);
    at >> t->at;
    LOGR("tour: %zu levels, at %zu", t->steps.size(), t->at);
    return t;
}

Tour* Get() {
    static Tour* t = const_cast<Tour*>(Read());
    return t;
}

std::atomic<uint32_t> g_held[8];  // virtual keys

}  // namespace

bool On() { return Get() != nullptr; }

const Step* Current() {
    Tour* t = Get();
    return t && t->at < t->steps.size() ? &t->steps[t->at] : nullptr;
}

void Next() {
    Tour* t = Get();
    if (!t) return;
    t->at++;
    std::ofstream(t->at_path, std::ios::trunc) << t->at;
    LetGo();
}

void Done() {
    LOGR("tour: DONE");
    Sleep(500);  // the log, and what the shader threads are writing
    TerminateProcess(GetCurrentProcess(), 0);
}

void Hold(int vk, bool down) {
    for (std::atomic<uint32_t>& h : g_held) {
        uint32_t was = h.load();
        if (down && was == uint32_t(vk)) return;
        if (!down && was == uint32_t(vk)) h = 0;
    }
    if (!down) return;
    for (std::atomic<uint32_t>& h : g_held) {
        uint32_t none = 0;
        if (h.compare_exchange_strong(none, uint32_t(vk))) return;
    }
}

bool Held(int vk) {
    for (const std::atomic<uint32_t>& h : g_held)
        if (h.load() == uint32_t(vk)) return true;
    return false;
}

void LetGo() {
    for (std::atomic<uint32_t>& h : g_held) h = 0;
}

}  // namespace tour

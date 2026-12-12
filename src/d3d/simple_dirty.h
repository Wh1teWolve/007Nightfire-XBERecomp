#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

// State::simple pieces the title wrote since the render thread was last sent them, a bit per 16 states (64 bytes), so
// the 8 KB of them is not compared every draw
namespace gpu {

constexpr uint32_t kSimplePiece = 16;
inline std::array<uint64_t, 2> g_simple_dirty = {~0ull, ~0ull};

inline void MarkSimple(uint32_t index) {
    uint32_t piece = index / kSimplePiece;
    g_simple_dirty[piece / 64] |= 1ull << (piece % 64);
}

inline void MarkAllSimple() { g_simple_dirty = {~0ull, ~0ull}; }

// moves on when a saved state is put back: the render thread's copies of resource headers lie in guest memory and went
// back with it, so each is copied again
inline uint32_t g_header_copies = 0;

// a count per 4 KB page of the guest's memory, moved on where putting a state back changed it; empty before the first.
// A texture's sum tells it to be made again, though a sample of its bytes may look the same.
constexpr uint32_t kEpochPage = 0x1000;
inline std::vector<uint32_t> g_page_epochs;

inline void MarkPages(const std::vector<uint8_t>& changed) {
    if (g_page_epochs.size() < changed.size()) g_page_epochs.resize(changed.size());
    for (size_t i = 0; i < changed.size(); i++) g_page_epochs[i] += changed[i];
}

inline uint64_t PageEpoch(uint32_t va, uint32_t bytes) {
    if (g_page_epochs.empty() || !bytes) return 0;
    uint64_t sum = 0;
    size_t last = std::min(size_t((uint64_t(va) + bytes - 1) / kEpochPage), g_page_epochs.size() - 1);
    for (size_t page = va / kEpochPage; page <= last; page++) sum += g_page_epochs[page];
    return sum * 0x9E3779B97F4A7C15ull;
}

}  // namespace gpu

#pragma once
#include <array>
#include <atomic>
#include <cstdint>

// Vertices that threads of ours may still be writing when the render thread comes to draw them (game/even_skin.h): what
// waits for those at an address, or null where nothing makes any, as in the driving levels.
namespace gpu {
inline std::atomic<void (*)(uint32_t address)> g_finish_vertices{nullptr};

// The vertex buffers whose data moves to another place with each pose. The render thread's copy of such a header ends in
// kPosed and the header's own address, so that the mesh is known from frame to frame (MotionSignature).
constexpr uint32_t kPosed = 0x44534F50, kPosedAt = 12;
inline std::array<std::atomic<uint32_t>, 4> g_posed_buffers{};
inline bool IsPosed(uint32_t header) {
    for (const auto& b : g_posed_buffers)
        if (b.load(std::memory_order_relaxed) == header) return true;
    return false;
}
inline void SetPosed(uint32_t header) {
    static uint32_t next = 0;  // by the game's thread alone
    if (!IsPosed(header)) g_posed_buffers[next++ % g_posed_buffers.size()].store(header, std::memory_order_relaxed);
}
}

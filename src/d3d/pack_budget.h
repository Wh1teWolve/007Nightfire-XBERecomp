// The texture pack's images are kept once loaded, so the next level's would pile up on the last one's. Past the
// budget, those no texture has drawn for a while go, and load again when they are next drawn.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <unordered_map>

#include "gpu/texturedumper.h"

namespace gpu {

constexpr size_t kPackBudget = size_t(1) << 30;
constexpr uint64_t kPackIdleFrames = 3600;

inline size_t PackImageBytes(const texturedumper::Image& img) {
    size_t bytes = 0;
    for (const auto& level : img.levels) bytes += level.px.size();
    return bytes;
}

// Copying an image to the GPU takes time from the frame that draws it. A picture waits for the next frame once this
// frame's copies are past the share, so that a new room or an explosion with many of them doesn't stop the game.
class PackShare {
   public:
    bool Spent(uint64_t frame) {
        if (frame != frame_) bytes_ = 0;
        frame_ = frame;
        return bytes_ >= kMost;
    }
    void Spend(size_t bytes) { bytes_ += bytes; }

   private:
    static constexpr size_t kMost = size_t(16) << 20;
    uint64_t frame_ = 0;
    size_t bytes_ = 0;
};

// before every pack image is let go: a texture not drawn since would still point at its own
template <class Textures>
void ForgetPackImages(Textures& textures) {
    for (auto& entry : textures) {
        entry.second.swap = nullptr;
        entry.second.pack_gen = 0;
    }
}

// textures: the game's, each with the pack image it draws in swap; release(image) frees one
template <class Textures, class Pack, class Release>
void DropIdlePackImages(Textures& textures, Pack& pack, uint64_t presents, Release release) {
    size_t bytes = 0;
    for (const auto& entry : pack) bytes += entry.second.pack_bytes;
    if (bytes <= kPackBudget) return;
    std::unordered_map<const void*, uint64_t> drawn;  // each image's last frame
    for (const auto& entry : textures) {
        if (!entry.second.swap) continue;
        uint64_t& last = drawn[entry.second.swap];
        last = std::max(last, entry.second.frame);
    }
    auto idle = [&](const auto& image) {
        auto it = drawn.find(&image);
        return std::max(image.frame, it == drawn.end() ? 0 : it->second) + kPackIdleFrames < presents;
    };
    for (auto& entry : textures) {
        if (!entry.second.swap || !idle(*entry.second.swap)) continue;
        entry.second.swap = nullptr;
        entry.second.pack_gen = 0;  // looked for again when next drawn
    }
    for (auto it = pack.begin(); it != pack.end();) {
        if (idle(it->second)) {
            release(it->second);
            it = pack.erase(it);
        } else {
            ++it;
        }
    }
}

}  // namespace gpu

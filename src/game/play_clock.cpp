#include "game/play_clock.h"

#include <optional>

#include "xdk/hle.h"

bool game::Paused() {
    constexpr uint32_t kPaused = 0x1F65D0;  // byte
    return kernel::G<uint8_t>(kPaused) != 0;
}

std::chrono::steady_clock::time_point game::PlayNow() {
    using Clock = std::chrono::steady_clock;
    static std::optional<Clock::time_point> stopped;
    static Clock::duration lost{};
    const auto now = Clock::now();
    if (Paused()) {
        if (!stopped) stopped = now;
        return *stopped - lost;
    }
    if (stopped) lost += now - *stopped, stopped.reset();
    return now - lost;
}

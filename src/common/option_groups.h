#pragma once
#include <algorithm>

#include "common/options.h"

// Settings that one row of the menu turns on and off together. Each still has its own place in the settings file.
namespace game {

using Toggle = bool Options::*;

inline constexpr Toggle kReflections[] = {&Options::gold_shine, &Options::steel_shine, &Options::glass_shine,
                                          &Options::shiny_cars};
inline constexpr Toggle kSurfaces[] = {&Options::water, &Options::reflections, &Options::snow, &Options::bumps};
inline constexpr Toggle kHazeGogglesSpace[] = {&Options::heat_haze, &Options::better_goggles, &Options::space_sky,
                                               &Options::space_flares, &Options::space_visor,
                                               &Options::space_suit_hud};
inline constexpr Toggle kModernScreens[] = {&Options::gadget_screens, &Options::modern_terminals};
inline constexpr Toggle kModernNotices[] = {&Options::sharp_results, &Options::sharp_pickups,
                                            &Options::sharp_subtitles};
inline constexpr Toggle kVehicleHud[] = {&Options::speedometer, &Options::vehicle_radar, &Options::dive_readouts,
                                         &Options::jeep_readouts, &Options::vehicle_weapon_icons,
                                         &Options::vehicle_ammo};

template <size_t N>
bool GroupOn(const Toggle (&group)[N]) {
    return std::ranges::any_of(group, [](Toggle t) { return Opt().*t; });
}

template <size_t N>
void SetGroup(const Toggle (&group)[N], bool on) {
    for (Toggle t : group) Opt().*t = on;
}

// a file from when each had a row of its own: a group with some of it on is on
inline void EvenGroups() {
    auto even = [](const auto& group) { SetGroup(group, GroupOn(group)); };
    even(kReflections), even(kSurfaces), even(kHazeGogglesSpace), even(kModernScreens), even(kModernNotices);
    even(kVehicleHud);
}

}  // namespace game

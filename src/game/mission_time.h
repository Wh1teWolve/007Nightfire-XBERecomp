#pragma once

namespace game {

// The time of day the screens' clocks show: in a mission the hour its sky and story give it, which goes on as it is
// played; in a match and anywhere else the PC's own.
struct TimeOfDay {
    int hour = 0, minute = 0;
};
TimeOfDay ShownTime();
double ShownSeconds();  // the same since midnight, with the seconds and their parts; game thread

void UpdateMissionTime();  // game thread, once a frame

}  // namespace game

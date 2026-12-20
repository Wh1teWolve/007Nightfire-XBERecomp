#pragma once

namespace game {

// A mini-vehicle's pilot blows it up with the same value that got them in (14, reload and action). While the vehicle
// runs its update, true when its detonation read must not count yet: for its first seconds flown, and until the value
// has been let go since the pilot got in. held: the value is down now.
bool VehicleDetonateHeldBack(bool held);

}  // namespace game

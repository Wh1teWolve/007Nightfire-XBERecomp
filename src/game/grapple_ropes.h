#pragma once
#include <cstdint>

struct X86Context;

// The grapple's cable as the others in a match see it: from the third-person gun to the hook. The game has only
// the player's own cable, from the gun before their eyes. Look only.
namespace game {

// where a player's hook is while it flies or pulls them; false for none
bool HookOut(uint32_t player, float at[3]);
// once a frame for one who may use it: a player here, or one of another PC's; no place for a hook that is not out
void ShareRope(X86Context& ctx, uint32_t shooter, const float* hook);
// as an object is drawn in a view: stretches a cable of these, and is true where it isn't to be seen: these by their
// own shooter, and a player's own by the others
bool HidesSharedRope(uint32_t object, uint32_t view);

}  // namespace game

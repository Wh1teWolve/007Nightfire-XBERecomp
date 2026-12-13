#pragma once

struct X86Context;

namespace game {

// a sprite of the 2D layer is about to be queued, its arguments on the stack. Changes them as the end of mission
// screen comes on; true when it drew the sprite itself, with the return done
bool AnimateResults(X86Context& ctx);

}  // namespace game

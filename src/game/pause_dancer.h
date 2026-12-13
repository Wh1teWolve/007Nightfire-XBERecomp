#pragma once

struct X86Context;

namespace game {

// a sprite is about to be queued, its arguments on the stack: true when it was the pause menu's dancer, whose film is
// 128 texels wide, and she was drawn with smooth edges, with the return done. The setting SHARP TEXT AND HUD
bool DrawDancer(X86Context& ctx);

}  // namespace game

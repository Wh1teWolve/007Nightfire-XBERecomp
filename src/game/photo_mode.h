#pragma once

struct X86Context;

namespace game {

bool PhotoActive();
void PhotoFrame(X86Context& ctx);  // the frame's start
// player 1's action values, once the pad and keys are in them: none reach the game while the camera is free
void PhotoActions(float* values);
// the free camera in player 1's place while the frame's views draw
void PhotoBeforeViews(X86Context& ctx);
void PhotoAfterViews();

}  // namespace game

#pragma once

// A small circle turning at the bottom right of the black window while the game loads, from its start until its first
// picture: the title screen with Skip Intros on, the first logo otherwise.
namespace game {

void StartLoadingCircle(void* hwnd);  // window thread, as the game window is made
void HandoverCircle(void* hwnd);      // over the last picture, while the other image starts; until this process ends
void FirstPictureDrawn();             // the frame being drawn has that picture; again each frame does no harm
void LoadingCircleSwap();             // before each Swap: ends the circle once the picture is up

}  // namespace game

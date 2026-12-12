#pragma once
#include <cstdint>
#include <vector>

// The screenshot key: the next frame shown, as the game drew it and without the settings panel, saved as a PNG in the
// Screenshots folder beside the exe
namespace game {

void RequestScreenshot();
bool TakeScreenshotRequest();  // the renderer's, once a present: true when this frame is wanted
void SaveScreenshot(std::vector<uint8_t> bgra, uint32_t w, uint32_t h);  // rows packed; written on a thread of its own
bool ScreenshotJustSaved();  // for a moment after the file is written

}  // namespace game

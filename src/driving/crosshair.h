#pragma once
#include <cstdint>

struct X86Context;

namespace driving {

// The crosshair of the missions where Bond shoots while another drives, and its zoomed in sight, as the options have them
// on foot. At an image's
// draw (0xD69A0), thiscall on the HUD's renderer with the image: false when it is another image or can't be made.
bool DrawCrosshair(X86Context& ctx, uint32_t renderer, uint32_t image);

}  // namespace driving

#pragma once
#include <cstdint>
#include <string_view>

#include "xdk/hle.h"

// "F10 Options" in the main menu's lower left: the F10 panel by a click, out of the arrow keys' way
namespace game {

void MakeOptionsLabel(X86Context& ctx, uint32_t record);  // as the loader makes the main menu's widgets
void UpdateOptionsLabel(X86Context& ctx, uint32_t page);  // each frame, the page shown: the key as it is bound
// the mouse over the page (page pixels): true on the label, which opens the panel on a click
bool PointAtOptionsLabel(X86Context& ctx, uint32_t page, int x, int y, bool click);
bool IsOptionsLabel(std::string_view text);  // its ~S stands for the panel's key

}  // namespace game

#pragma once
#include <cstdint>
#include <vector>

namespace app {

// the pictures default.xbe has for the Xbox's dashboard, taken from the player's own copy
void KeepGameIcon(const std::vector<uint8_t>& xbe);

// puts them on a window and its taskbar button; nothing happens without them. hwnd: an HWND
void ShowGameIcon(void* hwnd);

}  // namespace app

#pragma once
#include <cstdint>

#include "xdk/hle.h"

// asks how to drive the first mission, Paris Prelude, each time the menus start it
namespace game {

void UpdateParisDrive(X86Context& ctx, uint32_t record);  // each frame, the menus that take input
void PickParisDrive(X86Context& ctx, uint32_t page, uint32_t widget);  // a widget pressed on a page

}  // namespace game

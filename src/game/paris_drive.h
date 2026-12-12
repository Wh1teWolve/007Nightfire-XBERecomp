#pragma once
#include <cstdint>

#include "xdk/hle.h"

// asks how to drive the first mission, Paris Prelude, each time the menus start it
namespace game {

void UpdateParisDrive(X86Context& ctx, uint32_t record);  // each frame, the menus that take input
void PickParisDrive(X86Context& ctx, uint32_t page, uint32_t widget);  // a widget pressed on a page
bool ParisDriveBox(uint32_t widget);  // one of its list's, which show no box or scrollbar
int ParisDriveRowsAt(uint32_t list);  // how far down its list the mouse finds the first row, -1 for any other list

}  // namespace game

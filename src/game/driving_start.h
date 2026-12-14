#pragma once
#include <cstdint>

#include "xdk/hle.h"

// asks how to play a driving mission, each time the menus start one: which of its versions, and with what on
namespace game {

void UpdateDrivingStart(X86Context& ctx, uint32_t record, bool input);  // each frame, the menus' page and if it takes it
void PickDrivingStart(X86Context& ctx, uint32_t page, uint32_t widget);  // a widget pressed on a page
bool DrivingStartList(uint32_t widget);    // its list
bool DrivingStartBox(uint32_t widget);     // that, or its scrollbar, which show no boxes
int DrivingRowAt(uint32_t list, int y);    // the row the mouse finds at y of the page, past them all for none; -1 for any other list
// the mouse at x, y of the page: true when it clicked an arrow beside the selected row's value
bool PointAtDrivingArrows(X86Context& ctx, uint32_t page, int x, int y, bool click);

}  // namespace game

#pragma once
#include <cstdint>

#include "common/lan.h"
#include "game/bones.h"
#include "xdk/hle.h"

namespace game {

// What breaks in a match over the network, windows, vents' grates, barrels and what else explodes: broken on one copy, it
// breaks on all. The shots of the others are fired again on every copy and break most of it there by themselves; what
// they miss, a blast or a knife, a pane that had taken less, follows here. So do the screens of screen_breaks.h, told by
// their place, and the props of pc_props.h, by their number. Game thread.
void ThingBreaks(X86Context& ctx, uint32_t object, uint32_t by);  // just before it does here; by a character, 0 unknown
void ScreenBreaks(bones::V middle, int hits, float u, float v);  // one did here: how many hits, where the last was
void PropBreaks(uint32_t number);  // so did one of pc_props.h
void TakeBreak(const lan::Event& event);
void ShareBreaks(X86Context& ctx);  // each frame of the match

}  // namespace game

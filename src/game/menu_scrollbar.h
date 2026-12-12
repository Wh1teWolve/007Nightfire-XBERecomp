#pragma once
#include <cstdint>

#include "xdk/hle.h"

namespace game {

// The scrollbar of our menu pages' lists, between the arrows the game draws at its ends: shows the list's place, and
// the mouse can take hold of it.
class ScrollBar {
public:
    // on the page the record shows; rows are those the list shows at a time, of count
    void Make(X86Context& ctx, uint32_t record, int x, int y, int wide, int tall, int rows, int count);
    void Show(int top) const;
    // the mouse at x, y of the page, its button down or just pressed: true while it is on the bar or drags it
    bool Point(X86Context& ctx, uint32_t list, int x, int y, bool down, bool click);
    bool Dragged() const { return dragged_; }

private:
    int Length() const;
    int LastTop() const;
    void ScrollTo(X86Context& ctx, uint32_t list, int top) const;

    int x_ = 0, y_ = 0, wide_ = 0, tall_ = 0;
    int rows_ = 1, count_ = 1;
    uint32_t thumb_ = 0;
    bool dragged_ = false;
    int held_at_ = 0;  // how far down the part that moves
};

}  // namespace game

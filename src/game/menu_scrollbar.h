#pragma once
#include <cstdint>
#include <functional>

#include "xdk/hle.h"

namespace game {

// The scrollbar of our menu pages' lists, between the arrows the game draws at its ends: shows the list's place, and
// the mouse can take hold of it.
class ScrollBar {
public:
    // on the page the record shows; rows are those the list shows at a time, of count
    void Make(X86Context& ctx, uint32_t record, int x, int y, int wide, int tall, int rows, int count);
    void Show(int top) const;
    // the mouse at x, y of the page, its button down or just pressed: true while it is on the bar or its arrows, or
    // drags it; an arrow goes a row, and on while it is held
    bool Point(X86Context& ctx, uint32_t list, int x, int y, bool down, bool click);
    // the same for rows of another kind, top of last_top the first shown: to is told the first to show
    bool Point(int x, int y, bool down, bool click, int top, int last_top, const std::function<void(int)>& to);
    bool Moves() const { return dragged_ || arrow_; }  // the list, by the mouse

private:
    int Length() const;
    int LastTop() const;
    void ScrollTo(X86Context& ctx, uint32_t list, int top) const;

    int x_ = 0, y_ = 0, wide_ = 0, tall_ = 0;
    int rows_ = 1, count_ = 1;
    uint32_t thumb_ = 0;
    bool dragged_ = false;
    int arrow_ = 0;  // held: -1 the upper, 1 the lower
    uint32_t again_ = 0;  // when it goes the next row, ms
    int held_at_ = 0;  // how far down the part that moves
};

}  // namespace game

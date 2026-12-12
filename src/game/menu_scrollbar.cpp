#include "game/menu_scrollbar.h"

#include <algorithm>

#include "game/menu_widgets.h"
#include "game/panel_art.h"
#include "kernel/memory.h"

namespace {

using kernel::G;
using namespace game::widgets;

constexpr uint32_t kRect = 0x70;      // a widget's, s16: x, y, width, height
constexpr uint32_t kListTop = 0x534;  // the first row shown
constexpr uint32_t kSelectRow = 0x1D;
constexpr uint32_t kPlaySound = 0x730F0;
constexpr uint32_t kSoundLower = 3, kSoundHigher = 4;
constexpr int kReach = 3;  // the mouse takes hold of it this far off
constexpr int kShortest = 16;

}  // namespace

int game::ScrollBar::Length() const { return std::clamp(tall_ * rows_ / std::max(count_, 1), kShortest, tall_); }
int game::ScrollBar::LastTop() const { return std::max(count_ - rows_, 1); }

void game::ScrollBar::Make(X86Context& ctx, uint32_t record, int x, int y, int wide, int tall, int rows, int count) {
    *this = {};
    x_ = x, y_ = y, wide_ = wide, tall_ = tall, rows_ = rows, count_ = count;
    MakeImage(ctx, record, kPlainId, {x, y, wide, tall, 24}, BarTrack(wide, tall));
    thumb_ = MakeImage(ctx, record, kPlainId, {x, y, wide, Length(), 23}, BarThumb(wide, Length()));
}

void game::ScrollBar::Show(int top) const {
    if (thumb_) G<int16_t>(thumb_ + kRect + 2) = int16_t(y_ + (tall_ - Length()) * std::clamp(top, 0, LastTop()) / LastTop());
}

// the list follows its selection, which goes to the row that brings the top there
void game::ScrollBar::ScrollTo(X86Context& ctx, uint32_t list, int top) const {
    int now = int(kernel::R32(list + kListTop));
    if (top == now) return;
    Post(ctx, list, kSelectRow, uint32_t(top > now ? top + rows_ - 1 : top));
    kernel::CallGuest(ctx, kPlaySound, {top < now ? kSoundLower : kSoundHigher});
}

bool game::ScrollBar::Point(X86Context& ctx, uint32_t list, int x, int y, bool down, bool click) {
    if (!thumb_) return false;
    int length = Length(), last = LastTop();
    bool over = x >= x_ - kReach && x < x_ + wide_ + kReach && y >= y_ && y < y_ + tall_;
    if (!down) dragged_ = false;
    if (click && over) {
        int at = G<int16_t>(thumb_ + kRect + 2);
        dragged_ = true;
        held_at_ = y >= at && y < at + length ? y - at : length / 2;
    }
    if (!dragged_) return over;
    int room = std::max(tall_ - length, 1);
    ScrollTo(ctx, list, (std::clamp(y - held_at_ - y_, 0, room) * last + room / 2) / room);
    return true;
}

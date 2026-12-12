// The boxes the menus draw behind a question or a list are light grey glass, from grey pictures. They are drawn in
// dark golden brown instead, as the rest of the menus are.
#include <cstdint>
#include <vector>

#include "game/achievements_screen.h"
#include "game/cheats_screen.h"
#include "game/paris_drive.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using kernel::R16;
using kernel::R32;

// a widget's style: one of a set's
constexpr uint32_t kStyle = 0x14;     // u16
constexpr uint32_t kStyleSet = 0x16;  // u16
constexpr uint32_t kStyleOf = 0x71DB0;  // (widget): the style itself, 0 for none
constexpr uint32_t kPartCount = 0x04;   // u16
constexpr uint32_t kParts = 0x10;
constexpr uint32_t kPartSize = 0x38;  // its colour first, RGBA, 0x7F as the picture has it

constexpr uint32_t kGoldenBrown = 0x50300E00;  // a dark one, without its alpha

struct Box {
    uint32_t set;
    uint32_t style;
};
constexpr Box kGreyBoxes[] = {{0x0E, 0}, {0x03, 3}};  // a question's, a list's

// the parts of a grey box in golden brown while it is in scope
class Golden {
public:
    Golden(X86Context& ctx, uint32_t widget) {
        if (!widget) return;
        uint32_t set = R16(widget + kStyleSet), style = R16(widget + kStyle);
        bool grey = false;
        for (const Box& box : kGreyBoxes) grey |= box.set == set && box.style == style;
        uint32_t at = grey ? kernel::CallGuest(ctx, kStyleOf, {widget}) : 0;
        if (!at) return;
        parts_ = R32(at + kParts);
        was_.resize(parts_ ? R16(at + kPartCount) : 0);
        for (uint32_t i = 0; i < was_.size(); i++) {
            was_[i] = R32(parts_ + i * kPartSize);
            kernel::W32(parts_ + i * kPartSize, kGoldenBrown | (was_[i] & 0xFF));
        }
    }
    ~Golden() {
        for (uint32_t i = 0; i < was_.size(); i++) kernel::W32(parts_ + i * kPartSize, was_[i]);
    }
    Golden(const Golden&) = delete;
    Golden& operator=(const Golden&) = delete;

private:
    uint32_t parts_ = 0;
    std::vector<uint32_t> was_;
};

}  // namespace

// a widget's box in its style, cdecl (widget, pictures, x, y, width, height). The achievements' list and the cheats' do
// without, and the choice of Paris Prelude's version too, with the scrollbar's; no pictures hides them
X86_EXTERN_FUNC(__imp__sub_00071E00);
X86_FUNC(sub_00071E00) {
    uint32_t widget = R32(ctx.esp + 4);
    if (game::AchievementsList(widget) || game::CheatsList(widget)) return kernel::Return(ctx, 0, 0);
    if (game::ParisDriveBox(widget)) kernel::W32(ctx.esp + 8, 0);
    Golden golden(ctx, widget);
    __imp__sub_00071E00(ctx, base);
}

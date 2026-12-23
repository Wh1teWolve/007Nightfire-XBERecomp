#include "common/loading_circle.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "game/intros.h"
#include "game/menu_widgets.h"
#include "xdk/hle.h"

// The boot logos (EA GAMES, film 0x7370048, then MGM INTERACTIVE, 0x7380048) are the steps of screen 0x40000032, which
// opens the title screen once both films have ended. Opening it past both steps goes to the title screen at once.
// The intro film after the title screen is 0x73B0048. With Skip Intros off all three play until a press: the game skips
// only the intro film, for the menus' buttons alone and after 180 menu runs.
// The title screen (0x40000009, handler 0x854C0) with the copyright text takes no input for its first 240 menu runs
// when it opens for the first time: it locks its page and posts the "Press START" line for after that. The line's
// message keeps a pointer to the line's widget, so the wait is never begun rather than cut short.
namespace {

constexpr uint32_t kMessage = 0x10;       // the screen handler's fourth argument, from the stack pointer
constexpr uint32_t kOpened = 0x4C;        // the screen became current; the handler zeroes its step
constexpr uint32_t kUpdate = 0x50;
constexpr uint32_t kLogoStep = 0x25DDD8;  // 0 starts the EA film, then each film's end moves it on
constexpr uint32_t kLogosDone = 4;        // the next update opens the title screen without waiting on a film
constexpr uint32_t kIntroStep = 0x25DDDC;  // its update at 1 starts the intro film
constexpr uint32_t kIntroStarts = 1;
constexpr uint32_t kFilm = 0x2AE288;       // the film playing, 0 for none
constexpr uint32_t kSkippable = 0x25D7BD;  // byte, which the logos leave 0
constexpr uint32_t kSkipWait = 0x25D7C0;  // menu runs left before the playing film can be skipped
constexpr uint32_t kSkipFilm = 0x7FEA0;   // cdecl (now): stops a skippable film, now regardless of the wait
constexpr uint32_t kTitleShown = 0x25DDE1;  // byte: opened before, so it takes input and shows its line at once
constexpr uint32_t kTitleSets = 0x17D581;   // byte, which the first opening alone sets to 1
constexpr uint32_t kTitleId = 0x40000009;
constexpr uint32_t kPageId = 0x18;
constexpr uint32_t kNotice = 0x25DDE8;  // the title screen's copyright text, printed there alone
constexpr float kNoticeScale = 0.68f;
constexpr float kNoticeX = 320, kNoticeY = 399;  // toward a point below its middle, for more space under the Press line

// the screen's next update finds the film over and goes on as after its last picture
void SkipFilm(X86Context& ctx) {
    if (!kernel::R32(kFilm)) return;
    uint32_t result = ctx.eax;
    kernel::G<uint8_t>(kSkippable) = 1;
    kernel::CallGuest(ctx, kSkipFilm, {1});
    ctx.eax = result;
}

}  // namespace

bool game::TitlePressed(uint32_t page) { return kernel::R32(page + kPageId) == kTitleId && input::NewPress(); }

// the logo screen's handler, cdecl (player, screen, screen id, message, two message arguments)
X86_EXTERN_FUNC(__imp__sub_00085240);
X86_FUNC(sub_00085240) {
    uint32_t message = kernel::R32(ctx.esp + kMessage);
    __imp__sub_00085240(ctx, base);
    if (message == kOpened) {
        kernel::G<uint8_t>(kTitleShown) = 1;
        kernel::G<uint8_t>(kTitleSets) = 1;
        game::widgets::SetBlockScale(kNotice, kNoticeScale, kNoticeX, kNoticeY);
        if (game::Opt().skip_intros) kernel::W32(kLogoStep, kLogosDone);
    }
    if (message == kUpdate && kernel::R32(kFilm)) game::FirstPictureDrawn();
    if (message == kUpdate && input::NewPress()) SkipFilm(ctx);
}

// the intro film's screen handler, as the logos'; it opens the main menu once the film has ended
X86_EXTERN_FUNC(__imp__sub_000852F0);
X86_FUNC(sub_000852F0) {
    bool update = kernel::R32(ctx.esp + kMessage) == kUpdate;
    bool starts = update && kernel::R32(kIntroStep) == kIntroStarts;
    __imp__sub_000852F0(ctx, base);
    bool pressed = update && input::NewPress();
    if (pressed || (starts && game::Opt().skip_intros)) SkipFilm(ctx);
}

// a press skips the film at once
X86_EXTERN_FUNC(__imp__sub_0007FEA0);
X86_FUNC(sub_0007FEA0) {
    kernel::W32(kSkipWait, 0);
    __imp__sub_0007FEA0(ctx, base);
}

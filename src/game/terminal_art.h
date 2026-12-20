#pragma once
#include "game/paint.h"

// The pictures on the screens of the Phoenix building's computers, of its last terminal and of the space station, one for each moment, and the
// keypads': the console's own ones drawn again, sharp and moving. Next to no words, so they suit every language.
namespace game::terminal_art {

using paint::Image;

struct Scene {
    double time = 0;     // seconds, for what always moves
    float hack = -1;     // seconds since the Q-Worm was put in the computer, below 0 before
    float opened = -1;   // seconds since the mail with a lock's code was opened, below 0 when it is not
    char code[5] = {};   // that code
    int hour = 0, minute = 0;
    bool taken[2] = {};  // Industrial Espionage: Phoenix's blueprint, MI6's, is carried off by the other side
};

constexpr uint32_t kSide = 512;

Image Desktop(const Scene& m);  // the red one, which the Q-Worm takes over
Image Mail(const Scene& m);     // the one with a lock's code
Image Phoenix(const Scene& m);  // the company's sign
Image Maker(const Scene& m);    // the computers' maker's
Image Cameras(const Scene& m);  // the guards'
Image Console(const Scene& m);  // the last terminal, with the plans of Nightfire
Image Orbit(const Scene& m);    // the space station's, with the missiles it sends
Image Target(const Scene& m);   // the same station's, with the three targets
Image Keys(const Scene& m);     // a keypad on a wall, 128 by 256, still
// the computers in the two bases of every match map, which Industrial Espionage's blueprints lie on: Phoenix's red,
// MI6's blue, with the data drive the blueprint is
Image PhoenixBase(const Scene& m);
Image Mi6Base(const Scene& m);
// Sub Pen's, in its bases, 512 by 256 like the game's 256 by 128: a submarine in its berth and the sonar, in the same
// colours, drawn for the parts of them the game shows and the ways round it shows them
constexpr uint32_t kPenWide = 512, kPenTall = 256;
Image PhoenixBerth(const Scene& m);
Image Mi6Berth(const Scene& m);
Image PhoenixSonar(const Scene& m);
Image Mi6Sonar(const Scene& m);

// The page a lock's code is put in on, drawn kUnit texels for each of the menus' units; a picture's sides are the next
// powers of two, its part at the top left.
constexpr int kUnit = 4;
constexpr int kPadWide = 123, kPadTall = 191, kKeyWide = 34, kDigitWide = 22, kDigitTall = 25;
constexpr int kPadLeft = 259, kPadTop = 145;  // on the page
struct KeyPlace {
    int x, y;  // in the panel
};
constexpr KeyPlace PlaceOfKey(int digit) {  // where the game has them
    constexpr int kColumns[] = {9, 45, 80};
    return digit ? KeyPlace{kColumns[(digit - 1) % 3], 43 + (digit - 1) / 3 * 35} : KeyPlace{kColumns[1], 148};
}
enum class State { kLocked, kTyping, kWrong };

Image Pad();                          // its panel with all of the keys
Image Key(int digit, bool down);      // one lit
Image Digit(char digit, State state);  // one of the code's; '*' for none yet, '_' for the next
Image Lock(State state);              // a padlock, as large as a key

}  // namespace game::terminal_art

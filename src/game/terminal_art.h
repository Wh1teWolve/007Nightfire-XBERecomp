#pragma once
#include "game/paint.h"
#include <iterator>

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
Image FloorPlan(const Scene& m);   // Phoenix's building seen from above, where the game has its walls
Image GreenPanel(const Scene& m);  // the small green panel of a machine, a red lamp over it
Image Keys(const Scene& m);     // a keypad on a wall, 128 by 256, still
// the computers in the two bases of every match map, which Industrial Espionage's blueprints lie on: Phoenix's red,
// MI6's blue, with the data drive the blueprint is
Image PhoenixBase(const Scene& m);
Image Mi6Base(const Scene& m);
// Sub Pen's computers in its bases, as one atlas a base, kPenAtlas square, that both its textures show: a region for
// each kind of screen on the submarine's consoles, upright and the right way round, and each screen quad of the map's
// eight console models pointed at one of them (by its model and its first vertex) in place of the slice of a picture
// the game gives it.
constexpr uint32_t kPenAtlas = 1024;
enum class PenPanel : uint8_t {
    kBerth,      // the big wall monitor: the submarine in its pen, ballast and torpedo tubes
    kSonar,      // the small monitors
    kPeriscope,
    kTorpedoes,
    kBallast,
    kReactor,
    kChart,      // the desks' flat screens
    kContact,
    kDepth,      // the little panels under the monitors and on the desks
    kLevels,
    kWarning,
    kWave,
    kCourse,
    kTubes,
    kCount
};
struct PenRegion {
    const char* name;
    int x, y, w, h;  // texels of the atlas
};
inline constexpr PenRegion kPenRegions[] = {
    {"berth", 0, 0, 640, 496},        {"sonar", 0, 504, 312, 252},     {"periscope", 320, 504, 312, 252},
    {"torpedoes", 640, 504, 312, 252}, {"ballast", 0, 764, 312, 252},   {"reactor", 320, 764, 312, 252},
    {"chart", 648, 0, 376, 243},       {"contact", 648, 251, 376, 243}, {"depth", 640, 764, 120, 99},
    {"levels", 768, 764, 120, 99},     {"warning", 896, 764, 120, 99},  {"wave", 640, 871, 120, 99},
    {"course", 768, 871, 120, 99},     {"tubes", 896, 871, 120, 99},
};
static_assert(std::size(kPenRegions) == size_t(PenPanel::kCount));
struct PenScreen {
    const char* model;
    uint16_t first;  // its first vertex in the model; the quad's four are first to first + 3
    PenPanel panel;
    uint8_t corners;  // two bits a vertex, from the first: 1 at the quad's right, 2 at its foot, as one faces it
};
inline constexpr PenScreen kPenScreens[] = {
    // MI6's base: the wall console with the big monitor, the long one across from it, the two at its ends
    {"Clongsilverpanel", 594, PenPanel::kBerth, 0x1B},      {"Clongsilverpanel", 590, PenPanel::kTorpedoes, 0x1B},
    {"Clongsilverpanel", 598, PenPanel::kBallast, 0x1B},    {"Clongsilverpanel", 602, PenPanel::kTubes, 0x8D},
    {"Clongsilverpanel", 606, PenPanel::kWarning, 0x72},    {"Clongsilverpanel", 610, PenPanel::kDepth, 0x8D},
    {"Clongsilverpanel", 614, PenPanel::kLevels, 0x72},     {"Clongsilverpanel1", 475, PenPanel::kSonar, 0x1B},
    {"Clongsilverpanel1", 479, PenPanel::kChart, 0x1B},     {"Clongsilverpanel1", 483, PenPanel::kContact, 0x1B},
    {"Clongsilverpanel1", 487, PenPanel::kWave, 0x8D},      {"Clongsilverpanel1", 491, PenPanel::kCourse, 0x72},
    {"Csilverpanel", 165, PenPanel::kPeriscope, 0x1B},      {"Csilverpanel", 169, PenPanel::kCourse, 0x8D},
    {"Csilverpanel", 173, PenPanel::kDepth, 0x72},          {"Csilverpanel2", 175, PenPanel::kReactor, 0x1B},
    {"Csilverpanel2", 179, PenPanel::kLevels, 0x72},        {"Csilverpanel2", 187, PenPanel::kWarning, 0x8D},
    // Phoenix's, the same consoles mirrored
    {"b4comdesk3", 590, PenPanel::kBerth, 0x1B},            {"b4comdesk3", 622, PenPanel::kTorpedoes, 0x1B},
    {"b4comdesk3", 614, PenPanel::kBallast, 0x1B},          {"b4comdesk3", 618, PenPanel::kTubes, 0x72},
    {"b4comdesk3", 602, PenPanel::kWarning, 0x8D},          {"b4comdesk3", 606, PenPanel::kDepth, 0x72},
    {"b4comdesk3", 610, PenPanel::kLevels, 0x8D},           {"b4comdesk3", 594, PenPanel::kCourse, 0x72},
    {"b4comdesk3", 598, PenPanel::kWave, 0x8D},             {"b4comdesk2", 464, PenPanel::kSonar, 0x1B},
    {"b4comdesk2", 472, PenPanel::kChart, 0x1B},            {"b4comdesk2", 476, PenPanel::kContact, 0x1B},
    {"b4comdesk2", 480, PenPanel::kWave, 0x72},             {"b4comdesk2", 484, PenPanel::kCourse, 0x8D},
    {"b4comdesk2", 456, PenPanel::kLevels, 0x8D},           {"b4comdesk2", 460, PenPanel::kDepth, 0x72},
    {"b4comdesk2", 468, PenPanel::kWarning, 0x72},          {"b4comdesk", 165, PenPanel::kPeriscope, 0x1B},
    {"b4comdesk", 169, PenPanel::kDepth, 0x8D},             {"b4comdesk", 187, PenPanel::kCourse, 0x72},
    {"b4comdesk1", 149, PenPanel::kReactor, 0x1B},          {"b4comdesk1", 167, PenPanel::kWarning, 0x72},
    {"b4comdesk1", 171, PenPanel::kLevels, 0x8D},
};
Image PhoenixPenAtlas(const Scene& m);
Image Mi6PenAtlas(const Scene& m);

// Double Cross, in Mayhew's radio and communications rooms and the bunker's radio desk: the blue world map on a
// monitor (512 by 256 like the game's 64 by 32), the radio sets' and fax machine's green panel (256), the cyan panel of
// a tuner (128), the video recorders' window (256 by 128) and the remote's touch screen (256)
Image WorldMap(const Scene& m);
Image Receiver(const Scene& m);
Image Tuner(const Scene& m);
Image Recorder(const Scene& m);
Image Remote(const Scene& m);

// Chain Reaction: the front plate of a power unit (512 by 256) and the plan of the power station on a laptop
Image PowerPanel(const Scene& m);
Image SitePlan(const Scene& m);

// The page a lock's code is put in on, drawn kUnit texels for each of the menus' units; a picture's sides are the next
// powers of two, its part at the top left.
constexpr int kUnit = 4;
constexpr int kPadWide = 123, kPadTall = 191, kKeyWide = 34, kDigitWide = 22, kDigitTall = 25;
constexpr int kPadLeft = 259, kPadTop = 145;  // on the page
constexpr int kNoteTall = 30;  // the plate over it with a code that is known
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
Image Note(const char* code);         // that plate: four digits

}  // namespace game::terminal_art

#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "game/paint.h"

// The pictures on the screens of Bond's phone and of the Decryptor, one for each moment: gold lines on black, as the
// modern radar has them. No words but the mission's objectives and a call's, in the game's language.
namespace game::gadget_art {

// one of the mission's objectives, in the font's own letters (Plain), and someone on the map
struct Goal {
    std::string text;
    enum class State { Open, Done, Failed } state = State::Open;
};
struct Pip {
    float right = 0, ahead = 0;  // metres from the player, by the way they look
    int height = 0;              // 1 a storey above them, -1 below
    float seen = 1;              // how strongly it shows, 0 to 1
};

// a call on the phone: one that waits to be answered, or the words of one being heard
struct Call {
    enum class State { None, Waits, Speaks } state = State::None;
    std::string who, from;      // the letter in the ring, and the name below
    std::string rings, answer;  // "INCOMING CALL" and "ANSWER", in the game's language
    std::string key;            // the one that answers
    std::string words;
    // how it stands on the screen, seconds and 0 to 1
    float up = 1;    // its window opens from a line at its middle, and closes back to it
    float turn = 0;  // from the call that waits, 0, to the one that is heard, 1
    float age = 10;  // since it came up
    static constexpr float kRingMoves = 0.9f;
    bool Moves() const { return state != State::None && (up < 1 || age < kRingMoves || (state == State::Speaks && turn < 1)); }
};

struct Moment {
    double time = 0;     // seconds, for what always moves
    float on = 10;       // seconds since it was taken out
    float use = -1;      // seconds since its use began, below 0 when it is not in use
    float done = -1;     // seconds since its use ended, below 0 before one has
    int hour = 0, minute = 0;
    char code[5] = {};  // the lock's it is at work on, '*' for a digit not found yet; empty for none
    float digit = 0;    // seconds it has looked for the next of them
    float decrypted = 0;  // how much of its work on the lock is done, 0 to 1
    std::vector<Goal> goals;
    std::vector<Pip> pips;
    Call call;
    float heading = 0;  // the way the player looks, radians from north to the east
};

using paint::Image;

constexpr uint32_t kSide = 256;
constexpr uint32_t kMapWide = 482;  // what of PhoneMap our phone's screen shows (tools/gadgets/make_phone.py)
constexpr uint32_t kMapSide = 512, kMapFine = 2;  // PhoneMap's, which is read from near: so many pixels to each of its units
constexpr float kMapReach = 30;        // metres from its middle to a side

Image PhoneMap(const Moment& m);    // inside, over the keys: the objectives, and a square map of who is near or a call that waits
Image PhoneFront(const Moment& m);  // the small one, half as high: the clock
Image DecryptorFront(const Moment& m);  // the clock too, and at a lock its code
Image Decryptor(const Moment& m);   // the code it looks for
Image DecryptorLid(const Moment& m);  // lines of code as it starts, then that
Image DecryptorWhole(const Moment& m);  // our own model's one screen: all of that, twice as fine

std::string Plain(const std::string& latin1);  // in capitals, without accents

}  // namespace game::gadget_art

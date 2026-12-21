#pragma once
#include <cstdint>
#include <string>

// The tour a release's starter shaders come from (shader_store.h, tools/shader_seed.py), and the frame time checks:
// with XBE_SEED_TOUR naming a file of lines "LEVEL SECONDS KEYS" (level id in hex; keys: s turns round, f fires,
// w goes forward), the game loads each level in turn, plays it that long and ends after the last. Its place is kept in
// the file's name plus ".at", as a driving level runs in a game of its own (default.xbe hands over to Driving.xbe).
namespace tour {

struct Step {
    uint32_t level = 0;
    float seconds = 0;
    std::string keys;
};

bool On();
const Step* Current();  // null once done
void Next();
void Done();  // ends the game
// the keys it holds down, for mouse_keyboard.cpp
void Hold(int vk, bool down);
bool Held(int vk);
void LetGo();

}  // namespace tour

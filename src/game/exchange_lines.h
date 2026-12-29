#pragma once
#include <cstdint>

#include "xdk/hle.h"

// Spoken lines The Exchange's third part has loaded and never plays (exchange_lines.cpp).
namespace game {

void SawKiko(uint32_t object);           // she is drawn in her party dress
void ExchangeLinesFrame(X86Context& ctx);  // once a frame

bool AnyoneSpeaks(uint32_t except = 0);  // a line with a subtitle plays, other than this request's
bool WomansCry(uint32_t sound);  // of Mayhew's women, without words
bool UnusedLine(uint32_t sound);             // spoken, but in none of the game's tables
const char* UnusedLineWords(uint32_t sound);  // its words, ours and in English, null for any other
uint32_t AskedLine(uint32_t sound);          // the one the level asks for, if this is another take of it

}  // namespace game

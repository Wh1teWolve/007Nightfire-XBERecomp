#pragma once
#include <cstdint>

struct X86Context;

namespace game {

// Spoken lines that only the PC version has, for who has made xray\pc_lines.snd from it (tools/pc_lines, the same order).
enum class PcLine : uint32_t {
    KikoSomeoneElse,
    KikoPersistent,
    KikoMoreOfEachOther,
    MayhewWorth,
    MayhewSweeping,
    MayhewCrockery,
    MayhewBordello,
    MayhewEmperor,
    MayhewCenturies,
    MayhewDespised,
    MayhewSledgehammer,
    WaiterHelp,
    WaiterDrink,
    WaiterAnything,
    kCount
};

bool HasPcLines();
float PcLineSeconds(PcLine line);

// The next request for this sound of the level's is that line instead: its place, reach and mouth, our recording.
void SpeakNextAs(uint32_t sound, PcLine line);
void ForgetSpeakAs();                 // it was not asked for after all
bool SpeakAsWaits(uint32_t sound);    // it is still to be asked for
void SpokenLineAsked(uint32_t sound);  // each request for a sound (exchange_lines.cpp)

// what that sound says now, null and none for itself
const char* SpokenAsWords(uint32_t sound, float& seconds);
struct SpokenSample {
    uint32_t data = 0, size = 0, rate = 0;
};
SpokenSample SpokenAsSample(uint32_t sound);

// A waiter asks what he can do, one of his three lines after another. On The Exchange's party level alone, whose sounds
// they are played as. False: he says nothing (no PC lines, or someone near speaks). exchange_lines.cpp
bool WaiterOffers(X86Context& ctx, uint32_t waiter);

}  // namespace game

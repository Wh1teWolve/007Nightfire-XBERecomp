#pragma once
#include <cstdint>
#include <span>
#include <vector>

// The FAMAS's hands in Phoenix Fire. One holds it as the AIMS-20, whose hands only Countdown has: they are added to the
// levels of Phoenix Fire that have a FAMAS as those load, from xray\famas_hands.bin (tools/famas/make_hands.py)
// The phone's, which most levels have, are added to the others from xray\phone_hands.bin in the same way.
namespace game {

uint32_t FamasHandsGrowth();           // bytes the package of the level to load needs over its own, 0 for most
void AddFamasHands(uint32_t package);  // to the package that was just read
// a level that has the parts of a file in xray\ added in their place from now on, 0 for none
void AddLevelParts(const wchar_t* file, uint32_t level);

struct FamasSound {
    uint32_t id, rate;
    std::vector<uint8_t> data;  // ADPCM
};
std::span<const FamasSound> SilencerSounds();  // the silenced MP5K's shot, which no mission has, and its silencer going on and off
std::span<const FamasSound> LevelPartSounds();  // of the file AddLevelParts was given, while its level has them
std::span<const FamasSound> PhoneSounds();  // the phone's opening and closing, which some levels lack
std::span<const FamasSound> FamasSounds();  // which those levels lack as well

}  // namespace game

#pragma once
#include <cstdint>

// A chevron inside an enemy's pip on the multiplayer radar: up when their feet are a storey or more above those of the
// one whose radar it is, down when below, none when about level. The radar's list (0x9DA80) is only of those it shows.
namespace game {

// in metres, feet to feet: the chevron comes at more than kRadarStorey and goes again under kRadarLevel, so that
// stairs and jumps near the line do not make it flicker
inline constexpr float kRadarStorey = 2.5f;
inline constexpr float kRadarLevel = 2.0f;

// the slot of the one whose pip is at entry of the radar's list, but for that of the one whose radar it is; -1 for none
int RadarSlot(uint32_t seen_by, uint32_t entry);

// the radar's pip at entry of its list, drawn for view (0..3) as seen_by sees it: -1 down, 0 none, 1 up
int RadarHeight(uint32_t view, uint32_t seen_by, uint32_t entry);
void ForgetRadarHeights(uint32_t view);  // its HUD was made anew

void MarkRadarArrow(uint32_t item, int height);  // what the pip's item shows
int RadarArrow(uint32_t item);

}  // namespace game

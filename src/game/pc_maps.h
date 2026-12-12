#pragma once
#include <cstdint>
#include <string>

namespace game {

// the converted PC level that takes the place of the next level's own map, "" for none: a file name in maps\, no folder
void SetPcMap(const std::string& name);
uint32_t PcMapNumber();  // the one chosen, from 1, 0 for none: all are played as one level of the game

// the map menu's texts and rows for them: 0 for any other text, rows or level
uint32_t PcMapText(uint32_t id);
uint32_t PcMapRow(uint32_t rows, uint32_t level);

// a map's picture for the menu's dial, "" for any other id: a file from xray\, and the game's picture without it
std::string PcMapPicture(uint32_t id);
uint32_t PcMapHostPicture();

}  // namespace game

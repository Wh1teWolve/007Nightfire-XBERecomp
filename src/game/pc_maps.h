#pragma once
#include <cstdint>
#include <string>

namespace game {

// the converted PC level that takes the place of the next level's own map, "" for none: a file name in maps\, no folder
void SetPcMap(const std::string& name);
bool SetPcMapNumber(uint32_t number);  // as PcMapNumber has them; false when its file is not here
uint32_t PcMapsHere();   // whose files are there, a bit each from the first
uint32_t PcMapNumber();  // the one chosen, from 1, 0 for none: all are played as one level of the game

// the map menu's texts and rows for them: 0 for any other text, rows or level
uint32_t PcMapText(uint32_t id);
uint32_t PcMapRow(uint32_t rows, uint32_t level);

// a map's picture for the menu's dial, "" for any other id: a file from xray\, and the game's picture without it
std::string PcMapPicture(uint32_t id);
uint32_t PcMapHostPicture();

// the room that keeps the marks on a wall of a converted map which the game has as a thing in it, 0 for any other contact
uint32_t PcMapWallRoom(uint32_t contact);

}  // namespace game

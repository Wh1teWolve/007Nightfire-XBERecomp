#pragma once
#include <string>

namespace game {

// the converted PC level that takes the place of the next level's own map, "" for none: a file name in maps\, no folder
void SetPcMap(const std::string& name);

}  // namespace game

#pragma once
#include <cstdint>

#include "xdk/hle.h"

// The dossier's weapons, with those the game left out of it and those this version adds.
namespace game {

uint32_t DossierText(uint32_t id);  // the text by one of our ids, 0 for the game's own
// a weapon's picture: a file from xray\ (tools/dossier), null for any other id; and the game's picture without it
const char* DossierPicture(uint32_t id);
uint32_t DossierHostPicture(uint32_t id);

}  // namespace game

#pragma once
#include <cstdint>

#include "game/blood_pictures.h"

namespace game {

// the pieces of Equinox's panel: the station, one of its two doors, and a missile's light as the game shows it
enum class SiloPiece : uint8_t { Station, Door, Ring, Full, Crossed };

void SiloPanelMade(uint32_t slot);  // its HUD slot's items are new
SiloPiece SiloPieceOf(uint32_t item);

// Its picture at scale pixels to a texel of the game's, with kSiloMargin texels round it. The station and the doors are
// see-through themselves, so their color needs no alpha.
constexpr float kSiloMargin = 4;
float SiloTexels(SiloPiece piece);  // how far across and down its shape may reach
Picture DrawSiloPiece(SiloPiece piece, float scale);

}  // namespace game

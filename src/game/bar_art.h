#pragma once
#include <cstdint>

struct X86Context;

// The pictures of the multiplayer's line of health, read from the player's own game files.
namespace game {

enum class BarPart : uint8_t { Armour, Health, Frame };
// every one has the same size, its picture from the top left
inline constexpr uint32_t kBarArtWidth = 128, kBarArtHeight = 16;

// On the game's own thread, as it runs the game's unpacker. Reads them the first time; false when they are not there.
bool LoadBarArt(X86Context& ctx);
uint32_t BarTexture(BarPart part);  // a D3DTexture, 0 until then

}  // namespace game

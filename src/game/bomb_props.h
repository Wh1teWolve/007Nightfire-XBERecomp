#pragma once
#include <array>
#include <string>

#include "xdk/hle.h"

// Bomb Defusal's bomb, pliers and defuse kit as one sees them (bomb_mode.cpp has the rules): the bomb lying dropped or planted in the
// level, on the back of who carries it, and in the hands that plant or defuse it.
namespace game {

enum class BombAct : uint8_t { None, Plant, Defuse, Hold, Throw };  // the last two a player's here alone
inline constexpr float kHoldTakes = 0.62f;  // seconds it takes to come up into the hands
inline constexpr float kThrowRaises = 0.28f, kThrowLetsGo = 0.60f, kThrowTakes = 0.95f;  // seconds of a throw: in hand, let go, over

struct BombPlace {
    std::array<float, 3> at{};      // the ground under it
    std::array<float, 3> up{0, 1, 0};
    float turn = 0;                 // about up, radians
    float glows = 0;                // 0 to 1: faintly, to be found by, as a medic box does
};

void ReadyBombProps();              // a match of the mode is set up: its models lent
void ForgetBombProps();             // it is over, or another level came
void ShowBomb(X86Context& ctx, const BombPlace* place);  // in the level, each frame; nullptr while carried, planted yet or gone
// how a site's antenna is drawn, an object of Demolition's: as it is or as the wreck the blast leaves, and with the radio
// post beside it. False if it is to be wrecked and that model is missing
bool ShowSite(uint32_t object, bool wrecked, bool post);
bool RadioPostHere();  // its models are there
void CarryBomb(int slot);                  // on this one's back, -1 on nobody's
// up to five of 0-9, "-" and ":", wherever the bomb is seen, none for a dark one; how many of the ten lights over it are
// lit, and whether the red lamp beside it is. While it is planted the screen has the figures pressed instead, until the
// red key at two thirds of the way, two more of the lights with each, and the lamp flashes with the keys
inline constexpr int kBombLights = 10;
void SetBombScreen(const std::string& text, int lights, bool lamp);
// each frame for whoever plants or defuses: how far it is, 0 to 1, made for 3.2 and 10 seconds. For a player here the
// hands and the bomb or the pliers in view, the weapon put away until None or until it is no longer told, which may be
// midway; for others they kneel to it. The one who defuses the bomb of ShowBomb has it before their eyes, gone from where
// it lies in their view alone, its wires cut as they go and whole again if they stop. With a kit it takes 5 seconds: the
// Decryptor's leads are clipped to the wires and it finds the figures, and no wire is cut
void SetBombAct(int slot, BombAct act, float part, bool kit = false);

}  // namespace game

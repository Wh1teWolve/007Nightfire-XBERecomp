#include "game/spawn_weapons.h"

#include "game/gun_game.h"
#include "game/round_modes.h"

// Modes that set everyone's weapons go here: loadouts give way to them, and the Weapons and Loadout page shows only
// that the mode has them (weapon_sets.cpp)
const game::WeaponsMode* game::ModeWithWeapons() {
    static constexpr WeaponsMode kGunGame{"Gun Game", "Gun Game gives everyone its own weapons, one after another with each kill."};
    static constexpr WeaponsMode kInfection{"Infection", "Infection gives everyone its own weapons: a few start with knives, the rest a SPAS and a P99 with two spare clips."};
    static constexpr WeaponsMode kChamber{"One in the Chamber", "One in the Chamber gives everyone its own weapons: the Golden Gun with one round and a knife; each kill adds a round."};
    static constexpr WeaponsMode kSharpshooter{"Sharpshooter", "The same weapon for everyone, which keeps changing to another."};
    static constexpr WeaponsMode kBomb{"Bomb Defusal", "You start with 800 credits and buy weapons before each round. Wins, kills and the bomb earn more."};
    if (GunGame()) return &kGunGame;
    if (BombDefusal()) return &kBomb;
    if (Sharpshooter()) return &kSharpshooter;
    if (Infection()) return &kInfection;
    if (OneInTheChamber()) return &kChamber;
    return nullptr;
}

bool game::ModeSpawnWeapons() { return ModeWithWeapons() != nullptr; }

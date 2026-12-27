#pragma once
#include <cstdint>

struct X86Context;

// Whom a player's instruments may show in a match whose radar goes by gunfire: the radar (hud.cpp) asks this, and
// anything else that maps the players should.
namespace game {

// the match's radar, as it goes over the network: versions before Gunfire take whatever is not 0 for On
enum class RadarMode : uint32_t { Off, On, Gunfire };

// Whether other is revealed to viewer now, both by their slot in the match (match_slots.h), whatever the match's radar:
// - someone on the viewer's side always is
// - an enemy is for kRevealSeconds after a shot; a silenced one counts only within kSilencedReach, and the knife, fists,
//   what is thrown or placed and the gadgets not at all
// - an enemy within kSightReach, ahead of the viewer and with nothing of the level between them, is too
// Casts rays only for the last, no more than two each tenth of a second for each pair.
bool RevealedTo(X86Context& ctx, uint32_t viewer, uint32_t other);

inline constexpr float kRevealSeconds = 1.0f;
inline constexpr float kSilencedReach = 6.0f;  // metres
inline constexpr float kSightReach = 15.0f;

// a round is made (0x211F0), another copy's of a LAN match too: its shooter's object and its weapon's record
void NoteGunfire(uint32_t shooter, uint32_t record);

}  // namespace game

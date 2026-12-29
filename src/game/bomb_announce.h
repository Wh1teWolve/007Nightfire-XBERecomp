#pragma once

// Bomb Defusal's announcer: a voice over a radio that says what has happened.
namespace game {

enum class Said { Planted, DefusedMi6, DefusedPhoenix, PhoenixWins, Mi6Wins, HalfTime, MatchPoint, kCount };
void ReadyAnnouncer();  // reads its lines, once
void Announce(Said what);
void HushAnnouncer();   // the match was left

}  // namespace game

#pragma once
#include <cstdint>

#include "xdk/hle.h"

// A match's music (src/game/match_music.cpp): the map's own, a song at random or one chosen, from the game's tracks
// and the player's own files in custom_music\ beside the exe. The Game Rules page has its rows, and a page lists them.
namespace game {

void FadeMatchMusic(bool out);  // out as a round ends, in as the next begins
void MatchMusicFrame();  // each frame: the player's own song follows the music volume, and stops out of the match

// the Game Rules page: our rows kept up each frame, and their line in the description box
void UpdateMatchMusic(X86Context& ctx, uint32_t record, bool input);  // also the songs' page
bool ExplainMatchMusic(X86Context& ctx, uint32_t page);

// the songs' page
bool PointAtMusicBar(X86Context& ctx, uint32_t page, int x, int y, bool down, bool click);
bool MusicList(uint32_t widget);
void PickMatchSong(X86Context& ctx, uint32_t page, uint32_t widget);  // a widget pressed on a page

}  // namespace game

#pragma once
#include "common/key_pictures.h"

// Frames in the look of the game's pause menu, an orange rim round a dark red glass, drawn once each.
namespace game {

constexpr int kNoticeWide = 256, kNoticeTall = 64;       // the shape it is drawn for, in the menus' units
constexpr int kPauseFrameWide = 600, kPauseFrameTall = 436;
constexpr int kPauseHead = 62;  // down to the line under its title
constexpr int kPauseFoot = 42;  // up from its bottom, the band the legend is on

const KeyPicture* NoticePanel();  // a round picture's place at its left, a band for a heading along its top
const KeyPicture* PauseFrame();
const KeyPicture* GlassPanel(int wide, int tall);  // as the box behind the menus' lists
const KeyPicture* BarTrack(int wide, int tall);
const KeyPicture* BarThumb(int wide, int tall);

}  // namespace game

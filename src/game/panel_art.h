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
const KeyPicture* SelectedCard(int wide, int tall);  // goes behind a list's row
const KeyPicture* RowCard(int wide, int tall, bool lit);  // under a row: dark, or golden for what is there or on
const KeyPicture* SelectedOutline(int wide, int tall);    // over a RowCard
const KeyPicture* BoxPanel(int wide, int tall);          // a menu's box, behind a question or a list
const KeyPicture* HeadingLine(int wide, int tall);       // under a heading among the rows
const KeyPicture* BarTrack(int wide, int tall);
const KeyPicture* BarThumb(int wide, int tall);
const KeyPicture* SmallArrow(bool right);                // beside a value that left and right change
const KeyPicture* PipRow(int wide, int tall, int lit, int of);  // a skill, as so many of its blocks lit
const KeyPicture* SmallArrowDown();                      // beside what is open below

}  // namespace game

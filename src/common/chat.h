#pragma once
#include <cstdint>

// Text chat in a match over the network: the typing, what was said lately, and both drawn over the game. The lines
// themselves go through lan.h, which checks them. Nothing said here is ever written to the log, opened or run: it is
// letters on the screen and no more.
namespace chat {

bool Typing();  // the keys write a line, not play

// window thread: a key pressed, WM_KEYDOWN's; true when the chat has taken it. Then the letters, WM_CHAR's.
bool KeyDown(int vk, bool first_press);
void OnChar(uint32_t c);

void Frame(int player);  // game thread, each frame: which of this copy's players has the keyboard
void Draw();             // the host's interface frame (app::DrawUi)

}  // namespace chat

#pragma once
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "core/input.h"

// the keyboard and mouse as their player's actions in the game
namespace input {

constexpr size_t kActionValues = 40;  // the game's actions a player, see Keyboard

void StartMouse(void* hwnd);    // window thread, the game window is up
void OnRawInput(void* handle);  // window thread, WM_INPUT
void Settle();                  // the game lost the input: the cursor goes free, held keys wait for release
// the bound keys held now, as amounts to add to their player's kActionValues action values once the game's controller
// layout has made them from the pad; in a menu the pause key backs out instead
void Keyboard(float* values, bool menu);
// the reload and action keys as of the last Keyboard, in the game's state bits (1 held, 4 pressed): the game has one
// action value for both, so the keys answer its reads apart instead
uint8_t ReloadKey();
uint8_t ActionKey();
// raw mouse counts since the last call, scaled by the settings; false when there are none. Asked every frame in play,
// which keeps the cursor in the window.
bool TakeMouse(float& dx, float& dy, bool aim = false);
void SeenPad(const Pad& pad);  // a controller's report before the panel or keys change it
void SeenKeyboard();           // a key the image reads itself is held
bool KeyboardActive();         // keyboard or mouse used last, not a controller

// typing into the game's codename keyboard (src/game/name_entry.cpp)
void OnChar(uint32_t c);  // window thread, WM_CHAR
void UndoCapsLock();  // window thread, the key let go: one bound to play leaves capitals as they were
bool NamingUp();          // that keyboard is up
void SetTyping();         // game thread, each frame the keyboard takes input: the keys type, not play
std::string TakeTyped();  // the characters typed since the last call, Backspace and Enter among them

// the game's own menus
void SetMenu(bool menu);  // game thread, each frame: a menu is up
bool InMenu();            // a game menu is up, the pause among them
bool CursorShown();       // in a menu with the keyboard or mouse used last
// the cursor in the shown frame, 0 to 1 across and down; false while it is not shown
bool Cursor(float& x, float& y);
// Windows' own arrow over a list of ours in play, each frame it is open: where it is in the window, 0 to 1 across and
// down; false without it. It starts at from, as far across and down, when it was not there the frame before.
bool Pointer(const float (&from)[2], float& x, float& y);
bool PointerShown();
bool LeftButton();  // held in the game window
bool ClickHeld(bool second);  // the first button or the second as Windows has them, whatever they are bound to
// game thread: a frame of the menu action with that value as the keys give it, from the next frame on (a click on a
// legend's button). The menus read back before a page's update, so a press made in it would come too late.
void PressMenuAction(uint32_t value);
// game thread, each frame a menu page scrolls by the wheel itself: the notches since the last call, up more than 0.
// Meanwhile they move no menu up or down.
int TakeMenuWheel();
void TurnMenuWheel(int notches);  // window thread: the wheel turned over a menu, as the raw input has it
// the keys bound to the action with this id are held and the game has the input
bool Held(std::string_view id);
bool KeyHeld(int vk);  // the same of a key, whatever it is bound to
// Game thread, each frame a list is open over play: these keys and those of these actions are the list's alone, and do
// nothing they are bound to until each is let go after it. Held and KeyHeld still tell them.
void KeepKeys(std::vector<int> vks, std::initializer_list<std::string_view> ids);
// each image's own: its keys onto the keyboard's port's pad, while the settings panel is closed. default.xbe's keys
// join its actions instead (src\game\keyboard.cpp), Driving.xbe's are src\driving\keyboard.cpp.
void ImageKeys(Pad& pad);
// default.xbe's: the player the game reads from the keyboard's port, -1 for none (src\game\keyboard.cpp)
int KeyboardPlayer();

// actions the keyboard and mouse can be bound to, key names comma separated
// letter, digit and symbol keys bind by position as the US key there; Binding shows the player's labels
struct Action {
    const char* id;
    const char* label;
    const char* defaults;
    const char* section = nullptr;  // a heading of its own on the panel page, after the rest
};
const Action* Actions(size_t* count);
std::string Binding(size_t action);
// the first key bound to the action in upper case as legends name it, empty when none
std::string FirstKey(std::string_view id);
// slot 0 the key, 1 its alternate (the F10 panel's second box); vk 0 clears the slot. A key the other slot has moves.
void Bind(size_t action, int vk, int slot = 0);
void ResetBindings();
void LoadBindings();     // after the settings load
int PressedKey();        // a bindable key or mouse button held now, 0 for none
// any key, mouse button or controller button went down since the last call, asked every frame: one held from before the
// first call or before the game had the input does not count, nor do Alt with its combinations and the host's own keys
bool NewPress();
bool PanelKey(int vk);   // the settings panel is bound to this key and no key capture wants it
bool HudKey(int vk);     // the same for the toggle HUD key
bool ScreenshotKey(int vk);  // the screenshot key
bool PhotoKey(int vk);       // the photo mode key
bool QuickSaveKey(int vk);
bool QuickLoadKey(int vk);
bool CheckpointsKey(int vk);
bool TexturesKey(int vk);  // and the toggle HD textures key
bool ChatAllKey(int vk);   // and those that open the chat (src/common/chat.cpp)
bool ChatTeamKey(int vk);

}  // namespace input

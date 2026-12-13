#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

struct ImDrawList;
struct ImFont;
struct ImVec2;

// What is drawn over the game with ImGui besides the settings panel: the menus' letters at the sizes they are shown
// in, and the faces of multiplayer's characters. Both go in ImGui's font atlas, made again when the window's height
// changes and when the faces come.
namespace ui {

enum class Letters { Small, Body, Large, Subtitle };  // Large has no accents, Subtitle the size chosen for them

// game thread: the letters and faces are wanted from now on; without it the atlas stays as ImGui has it
struct Face {
    uint32_t character = 0;
    uint32_t side = 0;
    std::vector<uint32_t> bgra;
    float shown = 44;  // the side it is drawn at, on a display 1080 high
};
void Want();
void SetFaces(std::vector<Face> faces);
bool HasFaces();

// the renderer's, under app::UiLock
void Prepare();              // once, before it takes the atlas
bool Stale(uint32_t height);  // the atlas is to be made again for this display: nothing may be drawing with it
void Remake(uint32_t height);

// in the host's interface frame
bool Ready();
float Unit();  // a 1080th of the display's height
ImFont* Font(Letters letters);
float Size(Letters letters);
float Width(Letters letters, std::string_view text);
enum class Side { Left, Middle, Right };
// as it is, never as a format; y is the line's middle
void Text(ImDrawList* list, Letters letters, float x, float y, uint32_t colour, std::string_view text, Side side = Side::Left,
          float shadow = 0);
std::string Cut(Letters letters, const std::string& text, float width);  // ends in dots when too wide
float FaceSide();
bool DrawFace(ImDrawList* list, uint32_t character, float x, float y, uint32_t tint, float side);  // x and y its top left

std::string Utf8(std::string_view latin1);

}  // namespace ui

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

// Large has no accents, Subtitle the size chosen for them, Banner capitals alone
enum class Letters { Small, Body, Large, Subtitle, Notice, Banner };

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

// a picture of any shape kept by a name, made `high` tall on a display 1080 high (overlay_keys.cpp's keys): it is in
// the atlas from its next making on, which its coming asks for
struct Picture {
    std::string name;
    int width = 0, height = 0;
    std::vector<uint32_t> bgra;  // straight alpha, 0xAARRGGBB
    float high = 40;
};
void AddPicture(Picture picture);
bool HasPicture(const std::string& name);  // asked for, drawn or not yet

// the renderer's, under app::UiLock
void Prepare();              // once, before it takes the atlas
bool Stale(uint32_t height);  // the atlas is to be made again for this display: nothing may be drawing with it
void Remake(uint32_t height);

// in the host's interface frame
bool Ready();
float Unit();  // a 1080th of the display's height
ImFont* Font(Letters letters);
// where text starts for its figures themselves, not their line, to be in the middle of a place: for a number in a ring
ImVec2 Centred(ImFont* font, float size, const char* text, ImVec2 middle);
float Size(Letters letters);
float Width(Letters letters, std::string_view text);
enum class Side { Left, Middle, Right };
// as it is, never as a format; y is the line's middle
void Text(ImDrawList* list, Letters letters, float x, float y, uint32_t colour, std::string_view text, Side side = Side::Left,
          float shadow = 0);
std::string Cut(Letters letters, const std::string& text, float width);  // ends in dots when too wide
float FaceSide();
bool DrawFace(ImDrawList* list, uint32_t character, float x, float y, uint32_t tint, float side);  // x and y its top left
// a picture by its name, x and y its top left; false while it is not in the atlas yet
bool DrawPicture(ImDrawList* list, const std::string& name, float x, float y, float wide, float tall, uint32_t tint = 0xFFFFFFFF);

// the middle of a face, zoomed in, filling a box of any shape: as the lobby's own portraits
bool DrawFaceMiddle(ImDrawList* list, uint32_t character, float x, float y, float wide, float tall, uint32_t tint,
                    float part = 0.72f);

std::string PlainSigns(std::string_view text);  // Windows' curly quotes, dashes and the like in plain ones, still Latin-1
std::string Utf8(std::string_view latin1);

}  // namespace ui

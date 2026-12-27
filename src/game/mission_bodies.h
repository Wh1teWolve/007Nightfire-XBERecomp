#pragma once
#include <cstdint>
#include <vector>

#include "xdk/hle.h"

// The multiplayer characters, and the first-person arms of some, drawn with the missions' finer meshes of them, where
// the missions have the same character in the same clothes; and textures a level has smaller than another level has
// the same picture, drawn with the larger (mission_bodies.cpp).
namespace game {

// a mesh registered (0xDE220): notes it if it is a multiplayer character with a mission mesh, and reads that one
void NoteMissionMesh(X86Context& ctx, uint32_t mesh, uint32_t record);

// the mission's record to draw for the mesh, made the first time it is asked for; 0 to draw the mesh's own
uint32_t MissionBody(X86Context& ctx, uint32_t mesh);
bool HasMissionBody(uint32_t mesh);  // one is drawn for it, made already

// a mission character worn by a fighter of the match (pc_fighters.cpp) in place of the mesh, made the first time it is
// asked for; 0 if the skin is not drawn over that mesh
uint32_t MissionSkin(X86Context& ctx, uint32_t mesh, int skin);
bool HasMissionSkin(uint32_t mesh, int skin);  // made already
bool MissionSkinWorn(int skin);                // someone in the match wears it (pc_fighters.cpp)
bool CharacterWorn(uint32_t number);           // someone in the match is the character of that number

// round a character's draw (0x16C20, fov.cpp): the figure drawn, so a player's first-person arms can go with the
// character they play; 0 after it
void DrawingFigure(uint32_t object);
int FirstPersonCharacter();  // whose first-person figure is drawn now, by the character's number: -1 for none

// a mission's character for a level that has him not: his skinned mesh as its file has it, from its head to its palette, and
// the slots of its textures in turn, made here if the level has none of that name. False without them.
struct MissionFigure {
    std::vector<uint8_t> mesh;
    std::vector<uint16_t> slots;
};
void FetchMissionFigure(X86Context& ctx, const char* file, const char* item);  // read while the level loads, for later
bool ReadMissionFigure(X86Context& ctx, const char* file, const char* item, const char* mesh, uint32_t vertices, MissionFigure& out);

void ForgetMissionBuffers();                // every buffer and texture let go by the game (0xE7370)
void FreeMissionBodies(X86Context& ctx);     // the mesh and texture tables emptied for a level (0xE02E0)

}  // namespace game

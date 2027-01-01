#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct X86Context;

namespace lan { struct Event; }

namespace game {

// the converted PC level that takes the place of the next level's own map, "" for none: a file name in maps\, no folder
void SetPcMap(const std::string& name);
bool SetPcMapNumber(uint32_t number);  // as PcMapNumber has them; false when its file is not here
uint32_t PcMapsHere();   // whose files are there, a bit each from the first
// The player's own maps have other numbers on every PC, so other copies are told one made from the map's files, with
// lan::kOwnMap: only who has the very same files has it. The calls that take a number take these too.
uint32_t PcMapTold();    // the one chosen, for them
std::vector<uint32_t> OwnMapsTold();  // all there are here
void LookAtOwnMaps();    // makes those numbers in the background, for the files that are new or have changed
bool OwnMapsRead();      // and has
uint32_t PcMapNumber();  // the one chosen, from 1, 0 for none: all are played as one level of the game

// whether a grapple point is in sight of a view, as the game asks before it marks one
inline constexpr uint32_t kGrappleRule = 0x260068;  // of a match's setup: agents start with it. On by default (lan_screen.cpp)
inline constexpr uint32_t kExplosiveRule = 0x26006C;  // Explosive Scenery: without it a match has no barrels that go off
void SetPcMapRules();  // as a map is picked: that rule is on for the PC version's and RetroWars's
bool SeesGrapplePoint(X86Context& ctx, uint32_t point, uint32_t view, uint32_t player);
float GrappleReach();  // how far the grapple goes, in metres
bool GrapplePointAhead(uint32_t index);  // a match's player, by view, has one in reach near the middle of the view (hud.cpp)
std::string PcMapFile();  // the one chosen, as the list has it: its folder too when it is not the game's; empty for none
std::wstring PcMapBeside(const wchar_t* ending);  // the path of a file beside it, one of the player's own where its level is; empty for none
bool OnCustomMap();      // the one chosen is the player's own, from custom_maps, or one of RetroWars's
bool PcMapHere(uint32_t number);     // its file is there
bool PcMapAllowed(uint32_t number);  // the match may have it: with other copies only what the host allows (pc_content.h)
void KeepMapList(X86Context& ctx);   // while its page is up: a guest may have joined that has not got every map
bool RetroMapsHere();    // all of RetroWars's but Artifact, which few have
constexpr uint32_t kRetroOwnMapNumber = 25;  // Artifact: with other copies only while all of them have it
uint32_t RetroMadeAs();  // the number its files were made as, 0 for none
void PcMapFrame();       // tells the renderer which of a RetroWars map's walls have light of their own
void TakePlate(const lan::Event& event);  // someone of another copy stands on a plate of the game's own maps
void SharePcMapDoors(X86Context& ctx);  // each frame of a match over the network: its doors as the host has them
bool PcMapBasin();       // Bloc: all its water is a fountain's
bool PcMapPods();        // Caviar: its water is its fish farm's pods, which the renderer draws as such
float PcMapLake();       // Caviar's water level, which the renderer draws on to the hills past the map, or kNoPcWater
float PcMapColdSea();  // Beringia's sea level, or kNoPcWater: who falls in dies (pc_water.cpp)
float PcMapSea();        // Beringia's sea level, which the renderer draws out to the horizon, or kNoPcWater (pc_water.h)
bool PcMapSky(uint32_t mesh);    // a mesh of the map's sky, by its number
bool PcMapHides(uint32_t mesh);  // the map's own sheet of water, by its number, while the renderer draws the sea
void PrepareCustomMaps();  // once, at the start

// the map menu's texts and rows for them: 0 for any other text, rows or level
uint32_t PcMapText(uint32_t id);
uint32_t PcMapRow(uint32_t rows, uint32_t level);

// a map's texts and picture by its number, whether its file is here or not: 0 for no such map
struct PcMapIds {
    uint32_t name = 0, picture = 0;
};
PcMapIds PcMapOf(uint32_t number);

// a map's picture for the menu's dial, "" for any other id: a file from xray\, and the game's picture without it
std::string PcMapPicture(uint32_t id);
uint32_t PcMapHostPicture();

// the room that keeps the marks on a wall of a converted map which the game has as a thing in it, 0 for any other contact
uint32_t PcMapWallRoom(uint32_t contact);

// A contact with the unseen walls round where a RetroWars map is played, which stop people and let shots through: these
// leave no mark or puff in the air. Its thin fences of the same material leave none either.
bool PcMapUnseenWall(uint32_t contact);

// a converted map's bullet holes and prints: a room that may have got one, and all of them drawn into a view (the
// game's 0xDA890 list) once the solid things are
void PcMapMarked(uint32_t room);
void DrawPcMapMarks(X86Context& ctx, uint32_t view);

}  // namespace game

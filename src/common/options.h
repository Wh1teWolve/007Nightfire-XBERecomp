#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <string>

#include "common/gyro.h"

// the game's own settings, in the settings file through app::kGame.load and save
namespace game {

// what a player's controller port has plugged in: the keyboard and mouse, a controller, both or neither
struct PlayerPort {
    bool keyboard = false;
    int pad = -1;  // controller slot 0 to 3, -1 for none
};
inline constexpr int kPlayers = 4;  // the console's controller ports
inline constexpr float kGameDeadZone = 0.3f;  // of a stick axis, 0xE76DD
inline constexpr float kMinDeadZone = 0.1f;
inline constexpr uint32_t kMinVibration = 10;
inline constexpr uint32_t kMaxVibration = 200;
// the pistol's upgrades, a gold medal each, that the codename has won: default.xbe's, none in Driving.xbe
inline constexpr uint32_t kPistolUpgrades = 3;
uint32_t PistolUpgradesWon();
inline constexpr uint32_t kMinImpactSize = 100;  // percent, of dust and smoke already over the stock size
inline constexpr uint32_t kMaxImpactSize = 400;
inline constexpr uint32_t kMinCrosshair = 50;  // percent of the game's size
inline constexpr uint32_t kMaxCrosshair = 300;
inline constexpr uint32_t kMaxCrosshairWidth = 12;  // pixels
inline constexpr uint32_t kMinRadar = 100;  // percent of the game's size
inline constexpr uint32_t kMaxRadar = 150;
// crosshair_type
inline constexpr uint32_t kCrosshairCross = 0, kCrosshairDot = 1, kCrosshairRing = 2, kCrosshairCrossDot = 3;
inline constexpr uint32_t kCrosshairNoTop = 4;  // the cross without its top arm
inline constexpr uint32_t kCrosshairTypes = 5;
inline constexpr uint32_t kDefaultAniso = 16;  // anisotropic filtering with none saved
inline constexpr uint32_t kGameFov = 75;  // the game's 60 degrees vertical as horizontal degrees on a 4:3 frame
// the F10 DEBUG page and its cheats, debug builds only
#ifdef NDEBUG
inline constexpr bool kDebug = false;
#else
inline constexpr bool kDebug = true;
#endif
bool HasNoclip();  // each image's debug.cpp
void EndScene();  // each image's motion_vectors.cpp: the scene is drawn, TAA resolves it
// the game's language ids (0xDBE10)
enum Language : uint32_t {
    kEnglish = 0,
    kFrench = 1,
    kGerman = 2,
    kSpanish = 3,
    kItalian = 4,
    kDutch = 5,
    kAmerican = 6,  // the USA disc's English
    kSwedish = 8,
};

// surface_quality
inline constexpr uint32_t kSurfaceLow = 0, kSurfaceMedium = 1, kSurfaceHigh = 2, kSurfaceNotChosen = 3;

struct Options {
    bool skip_intros = false;  // the EA GAMES and MGM INTERACTIVE logos at boot and the intro film
    uint32_t fov = 80;  // first person play, horizontal degrees on a 4:3 frame
    uint32_t viewmodel_fov = kGameFov;  // the gun and arms
    bool fps_counter = false;
    uint32_t msaa = 0;  // samples a pixel of the screen, 0 off
    bool taa = true;  // temporal anti aliasing in place of MSAA, over the scene before the HUD
    bool fsr = false;  // AMD FSR 3 in place of TAA: the scene drawn at the render resolution and upscaled
    bool smaa = true;  // over the scene before the HUD; combines with msaa, taa and fsr
    uint32_t ambient_occlusion = 3;  // from the scene's depth: 0 off, 1 SSAO, 2 GTAO, 3 GTAO but on snow
    bool contact_shadows = true;  // small shadows under things, from the scene's depth
    bool shot_lights = true;  // muzzle flashes and explosions light the level (src/game/ambient_occlusion.cpp)
    bool bloom = true;  // bright parts of the scene glow, before the HUD
    bool water = true;  // waves, reflections and depth on the level's water (src/game/surfaces.cpp, as the next three)
    bool reflections = true;  // ice, polished floors, and wet ground in the rain mirror the scene
    bool snow = true;  // more flakes where it snows, footprints, and snow that sparkles
    uint32_t footprint_seconds = 150;  // how long a footprint stays, only in the settings file
    bool bumps = true;  // ground and walls lit as if their textures were raised
    bool surfaces_chosen = false;  // the SURFACE EFFECTS row was changed in the menu: until then the four stay on
    uint32_t surface_quality = kSurfaceNotChosen;  // of these four: kSurfaceLow and on
    bool hdr_output = true;  // HDR10 on a display with Windows HDR on
    uint32_t colour_blind = 0;  // 0 off, 1 protanopia, 2 deuteranopia, 3 tritanopia
    uint32_t fmv_scale = 0;  // the full screen films on a wider screen: 0 fill it, 1 in a 4:3 frame
    bool sharp_movies = true;  // always, no setting: the films enlarged with a sharper filter than the game's (FilmHlsl)
    bool sharp_flashes = true;  // the muzzle flashes in textures\flashes (src/gpu/texturedumper.cpp)
    bool hd_textures = true;  // the images in textures\hd (src/gpu/texturedumper.cpp)
    bool sharp_art = true;  // always, no setting: text and HUD enlarged with sharp edges (src/d3d/sharp_art.cpp)
    bool xbox_buttons = true;  // the button pictures as today's Xbox controller has them (src/d3d/button_art.cpp)
    bool tight_movement = true;  // quicker jumps and falls, faster grenades (src/game/tight_movement.cpp)
    uint32_t voice_volume = 100;  // percent of the level the game gives the spoken lines, 0 to 100
    std::string lan_address;  // a PC to look for a LAN game on besides those that answer by themselves (src/common/lan.cpp)
    std::string online_server;  // the rooms' for online play in place of ours, ws:// or wss:// (src/common/online.cpp)
    // online, no player is told this PC's address: all goes by way of the server, a little slower (src/common/online.cpp)
    bool hide_address = false;
    uint32_t host_for = 0;  // who can join the games hosted: everyone online, who has the code, or this network (src/game/lan_screen.cpp)
    bool host_pc_content = true;  // the games hosted have the PC version's maps, characters and guns, and who lacks them stays out
    bool host_retrowars = false;   // and RetroWars's, the same way
    bool check_updates = true;  // a release looks on GitHub for a newer one as it starts (src/app/update.cpp)
    bool ask_to_start = false;  // once the game's code is compiled, wait on Start or Exit instead of starting
    bool pause_on_focus_loss = true;  // the game and its sound stop while the window is in the background
    // a shot's hit (src/game/impacts.cpp): dust and smoke on every surface, at this percent of the stock size
    bool impact_effects = true;
    uint32_t impact_size = 200;
    bool blood = false;  // a bullet's hit on a character sprays blood (src/game/blood.cpp)
    uint32_t ragdolls = 1;  // not 0: the dead go limp after their death animation (src/game/ragdoll.cpp). Older settings have 2 too
    bool feet_on_ground = true;  // characters' feet follow slopes and steps (src/game/feet.cpp)
    bool hit_sound = true;  // plays resources\hitmarker.wav, if the player put one there, when player 1's shot hits a character
    bool pc_characters = false;  // the PC version's characters in place of the Xbox's, where xray\ has them (src/game/xray.cpp)
    std::atomic<bool> swap_bodies = false;  // the women's x-ray bodies without the glasses (xray.cpp); not saved, Numpad 9 flips it
    uint32_t language = 0;  // 0 the Windows display language, then English, French, German, Italian, Spanish, Dutch, Swedish
    float mouse_sensitivity = 1.8f;  // horizontal
    float mouse_vertical_sensitivity = 1.8f;
    // in manual aim or zoomed in, times the sensitivity above
    float aim_horizontal_sensitivity = 1.8f;
    float aim_vertical_sensitivity = 1.8f;
    // manual aim keeps the sight in the middle and turns the view, for every weapon, by the input in use
    bool mouse_static_aim = false;
    bool pad_static_aim = false;
    bool invert_mouse = false;  // the Y axis
    bool invert_mouse_x = false;
    // the right stick's look, then in manual aim or zoomed in times it
    float pad_horizontal_sensitivity = 1.0f;
    float pad_vertical_sensitivity = 1.0f;
    float pad_aim_horizontal_sensitivity = 1.0f;
    float pad_aim_vertical_sensitivity = 1.0f;
    bool invert_pad_x = false;  // the game's own controls have the Y axis
    float pad_dead_zone = 0.0f;  // per stick axis, 0 the game's own
    uint32_t custom_layouts = 0;  // a bit a player: the Custom controller layout, the game's own kept at NightFire
    uint32_t vibration_strength = 100;  // percent of the game's rumble, 10 to 200; the game has its own off
    gyro::Settings gyro;  // the controller's gyro turns player 1's view, beside the right stick
    std::string monitor;  // its device name, \\.\DISPLAY2; empty the primary
    std::map<std::string, std::string> keys;  // action id to key names, absent is the default
    std::map<std::string, std::string> pad_buttons;  // controller action id to button name, absent is the stock one
    std::array<PlayerPort, kPlayers> players = {{{true, 0}, {false, 1}, {false, 2}, {false, 3}}};  // by port
    bool invincibility = false;  // the debug page's
    bool infinite_ammo = false;
    bool noclip = false;
    uint32_t debug_level = 0;  // the level the debug page asked for, default.xbe's id, until default.xbe starts it
    // the pistol in missions (src/game/pistol_choice.cpp): 0 the last upgrade won, 1 the PPK, 2 the gold
    // PPK, 3 the P99, 4 the gold P99
    uint32_t mission_pistol = 0;
    bool secrets_warned = false;  // that unlocking from the cheat list skips the progression (src/game/cheats_screen.cpp)
    // the last of M's takes heard in The Exchange, plus one (src/game/exchange_lines.cpp)
    uint32_t exchange_weapons_line = 0, exchange_guards_line = 0;
    bool paris_manual = false;  // the last answer to how to drive Paris Prelude (src/game/driving_start.cpp)
    bool first_paris_played = false;  // the first codename's Paris Prelude was started, assisted without asking
    uint32_t driving_mission = 0;  // the level last started from that page, and what was chosen for it:
    uint32_t driving_cheats = 0;   // DrivingCheat (common/driving_cheats.h)
    bool two_missiles = false;  // the car's missiles two at a time though Q's upgrade for four is won (src/driving/cheats.cpp)
    // the HUD (src/game/sharp_hud.cpp, src/game/health_bar.cpp, src/game/name_colours.cpp)
    uint32_t crosshair_colour = 0;  // 0 the game's red, then green, cyan, blue, yellow, orange, pink, white, black
    uint32_t crosshair_size = 100;  // percent of the game's, 50 to 300
    uint32_t crosshair_width = 2;  // its lines', in pixels; 0 follows the size
    uint32_t health_bar = 0;  // in single player: 0 the game's wheel, 1 the multiplayer's line, 2 the modern one
    uint32_t crosshair_type = 0;  // kCrosshairCross and on
    bool crosshair_stroke = false;  // a line one pixel wide around it
    uint32_t crosshair_stroke_colour = 0;  // black, white, red, green, cyan, blue, yellow, orange, pink
    uint32_t name_colours = 1;  // over players in multiplayer: 0 the team's, 1 enemies Phoenix's red and friends MI6's blue
    uint32_t radar = 1;  // in multiplayer: 0 the game's, 1 and 2 modern, see-through: two circles, four arcs
    uint32_t radar_colour = 4;  // of either: red, green, blue, black, gold
    uint32_t radar_size = 130;  // percent of the game's, 100 to 150, either look
    uint32_t radar_dots = 1;  // the others on the radar without teams: 0 white, 1 red
    // the Custom weapon set (src/game/weapon_sets.cpp): the starting weapon, then five to find; its numbers
    std::array<uint32_t, 6> custom_weapons = {0x06, 0x14, 0x1A, 0x1C, 0x1E, 0x34};
    // the driving missions' HUD (src/driving/vehicle_hud.cpp)
    bool speedometer = true;
    bool vehicle_radar = true;  // not in the submarine
    bool dive_readouts = true;  // the submarine's depth and the remote torpedo's readouts
    bool vehicle_weapon_icons = true;  // beside the weapon's name in the driving missions
    bool vehicle_ammo = true;  // the missiles, torpedoes and the machine gun's belt over the weapon's name
    bool jeep_readouts = true;  // the armoured jeep's compass
    uint32_t radar_left = 0;  // the multiplayer radar on the left, the score and the kill feed on the right
    bool gold_shine = true;  // gold guns are metal that mirrors the scene (src/d3d/gold_hlsl.h)
    bool steel_shine = true;  // the other guns' steel mirrors it faintly
    bool glass_shine = true;  // a level's windows and glass walls mirror the room faintly
    bool shiny_cars = true;  // the driving missions' cars and ice mirror what is round them (src/d3d/paint.h)
    bool dynamic_lighting = true;  // the driving missions' moving lights, at each pixel (src/d3d/dynamic_lights.h)
    bool heat_haze = true;  // the air shimmers over fire and hot barrels
    bool better_goggles = true;  // night vision and infrared have grain, glow and a lens's edge
    bool scope_glass = true;  // a sniper scope's glass reflects (src/d3d/glass_hlsl.h), and the Micro-Camera's new view
    uint32_t health_bar_multiplayer = 1;  // 0 the game's line, 1 the modern one
    bool gadget_screens = true;  // the phone's and the Decryptor's screens move (src/game/gadget_screens.cpp)
    bool retro_looks = false;  // RetroWars's models for seven of the game's weapons (src/game/pc_guns.cpp)
    bool pc_pistol = true;  // the PC version's P99 in place of the console's (src/game/pc_pistol.cpp)
    bool modern_terminals = true;  // the computers, keypads and the Q-Worm's work (src/game/terminal_screens.cpp)
    bool weapon_auto_switch = false;  // in missions, to a better weapon picked up; a match has its own (src/game/auto_switch.cpp)
    bool hint_notifications = false;  // the phone sounds as a hint waits on it as a call (src/game/phone_calls.cpp)
    bool weapon_sway = true;  // the weapon in hand trails a little as the view turns (src/game/weapon_sway.cpp)
    bool laser_blinds = true;  // the laser watch in an enemy's face blinds them a moment (src/game/laser_blind.cpp)
    // the mission in space
    bool space_sky = true;  // sharp stars, a round sun and northern lights (src/d3d/sky.h)
    bool space_flares = true;  // the sun's flares on the lens are the renderer's (src/game/space_suit.cpp)
    bool space_visor = true;  // the helmet's visor reflects
    bool space_suit_hud = true;  // the suit's readouts
    bool damage_marker = true;  // an arc round the crosshair to who hit the player (src/game/damage_marker.cpp)
    uint32_t text_chat = 0;  // over the network: 0 on, 1 the team's only, 2 off (src/common/chat.cpp)
    bool sharp_results = true;  // a match's results in the scoreboard's look, with everyone in them (src/game/scoreboard.cpp)
    bool sharp_pickups = true;  // what was picked up, a line each (src/common/captions.cpp)
    bool sharp_subtitles = true;  // on a soft backing
    uint32_t subtitle_size = 1;   // small, medium, large
    uint32_t ammo_counter = 1;  // in missions: 0 the game's, 1 modern, 2 flat (src/game/ammo_rounds.cpp, energy_bar.cpp)
    uint32_t ammo_counter_multiplayer = 1;  // 0 the text alone, as the game has it, 1 modern, 2 flat (src/game/match_ammo.cpp)
    // a match's music (src/game/match_music.cpp): 0 the map's own, 1 a song at random, 2 the one chosen, either one of
    // the game's ("track:N", N its music number) or a file in custom_music\ beside the exe ("file:NAME")
    uint32_t match_music = 0;
    uint32_t match_music_volume = 101;  // percent, in place of the game's music volume in a match; past 100, the same as that
    std::string match_song;
    uint32_t match_supplies = 0;  // what lies on a match's places for armor (src/game/medic_box.h): 0 armor, 1 medic boxes, 2 both
    // explosions throw fire, smoke, sparks and debris that each view draws; the game's fire and smoke stand aside
    // (src/game/explosions.cpp, from 007 Nightfire Remastered)
    bool explosions = false;
    // sounds are panned by level as well as delay, dulled behind the listener and through walls, and the room around
    // the listener rings (src/game/spatial_sound.cpp and src/dsound/dsound.cpp, from 007 Nightfire Remastered)
    bool spatial_sound = false;
    // the views near an explosion shake a little, on foot and driving (common/explosion_fx.cpp)
    bool explosion_shake = true;
    // a smoke grenade's cloud is a volume each view steps through, its depth and light, in place of the game's flat
    // sprites (src/game/smoke_volume.cpp, the particles' kind 12 in d3d/particles_hlsl.h)
    bool volumetric_smoke = false;
};
Options& Opt();
inline bool g_tiled_ground = false;  // a RetroWars map is on, whose ground is drawn by what its picture is (paint.h)
inline std::atomic<bool> g_weak_gpu{false};  // the renderer's: it draws with an Intel processor's own graphics
inline bool g_snow_level = false;  // the level on is one of snow, whose white shows ambient occlusion as dirt
constexpr uint32_t kAoNotOnSnow = 3;
// RetroWars's maps always have it, but on weak graphics: their own light leaves things floating over the ground
inline uint32_t AmbientOcclusion() {
    uint32_t chosen = Opt().ambient_occlusion;
    if (chosen == kAoNotOnSnow) return g_snow_level ? 0 : 2;
    return chosen || !g_tiled_ground || g_weak_gpu ? chosen : 2;
}
// the passes over the scene's depth leave characters out, or shade them less (src/game/fov.cpp marks them)
inline bool MarksCharacters() { return AmbientOcclusion() || Opt().contact_shadows || Opt().shot_lights; }
// the draws are marked with what their textures are pictures of (src/d3d/surfaces.h), for the pass over them
inline bool MarksSurfaces() { return Opt().water || Opt().reflections || Opt().snow || Opt().bumps; }
// what each texture is a picture of is looked up
inline bool KnowsSurfaces() { return g_tiled_ground || MarksSurfaces() || Opt().gold_shine || Opt().steel_shine || Opt().glass_shine || Opt().scope_glass || Opt().space_sky; }
// the renderer is told where the scene starts and ends
inline bool SendsScene() {
    return Opt().taa || Opt().fsr || Opt().smaa || Opt().bloom || Opt().scope_glass;  // the last for its lamp
}
bool ControllerPlugged(int slot);  // game_info.cpp
int KeyboardPort();  // game_info.cpp: the port with the keyboard, -1 for none
uint32_t LanguageId(uint32_t setting);  // language.cpp: the game's language for the language setting
uint32_t BootLanguage();                // language.cpp: the game's language as this run started
uint32_t GameLanguage();  // each image's language.cpp: the language the game runs in, American as English
bool PalDisc();  // pal_disc.cpp: the Europe disc, whose films are only those for 50 Hz
inline std::atomic<float> g_fps{0};  // from the host, for the game's own counter
inline std::atomic<bool> g_hdr_display{false};  // the renderer's: the window's display has Windows HDR on
// until one is chosen, all of the effects, or on weak graphics the least
inline uint32_t SurfaceQuality() {
    uint32_t quality = Opt().surface_quality;
    return quality < kSurfaceNotChosen ? quality : g_weak_gpu ? kSurfaceLow : kSurfaceHigh;
}
// Numpad 6, for comparing: not pressed yet (-1) the VOLUMETRIC SMOKE setting, then the volume at its most steps (1) or
// the game's own smoke (0) in turn; not saved
inline std::atomic<int> g_smoke_key{-1};
inline bool VolumetricSmoke() {
    int key = g_smoke_key;
    return key < 0 ? Opt().volumetric_smoke : key == 1;
}
inline std::atomic<bool> g_hud_hidden{false};  // the toggle HUD key's, not saved
void WaitWhileUnfocused();  // focus_pause.cpp: game thread, before the present
uint64_t GuestTicks();  // focus_pause.cpp: rdtsc ticks less the focus pauses, held while one lasts
bool FocusPaused();     // focus_pause.cpp: a focus pause holds the game
inline void (*g_hold_sounds)(bool) = nullptr;  // for a sound with a voice of its own, as such a pause starts and ends
void StopRumble();      // game_info.cpp: every controller keeps still until the game sets its motors again

}  // namespace game

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <string>
#include <string_view>

#include <toml++/toml.hpp>

#include "app/app.h"
#include "app/game_icon.h"
#include "common/chat.h"
#include "common/loading_circle.h"
#include "common/match_slots.h"
#include "common/menu.h"
#include "common/monitor.h"
#include "common/mouse_keyboard.h"
#include "common/option_groups.h"
#include "common/options.h"
#include "common/pad_binds.h"
#include "common/photo_mode.h"
#include "common/resources.h"
#include "common/save_state.h"
#include "common/saved_loadouts.h"
#include "common/screenshot.h"
#include "core/input.h"
#include "image_symbols.h"
#include "kernel/memory.h"

namespace game {

namespace {

// before the game takes any memory of its own, which would go there
void ReserveSlots() {
    if (std::string_view(IMAGE_XBE) == "default.xbe") mem::ReserveImage(match_slots::kMemory, match_slots::kMemorySize);
}

constexpr intptr_t kKeyWasDown = 1 << 30;  // bit 30 of a key message's lparam: a repeat
constexpr intptr_t kAltHeld = 1 << 29;
constexpr uintptr_t kSysCommandMask = 0xFFF0;  // the low bits of a WM_SYSCOMMAND code are the system's
constexpr uint32_t kHostApplyDisplay = WM_APP + 1;  // main.cpp's kApplyDisplay

bool Take(intptr_t* result) {
    *result = 0;
    return true;
}

// the settings panel key opens and closes the panel, Escape closes it unless a key binding waits for it
bool PanelKeyDown(uint32_t msg, uintptr_t key, intptr_t lp, intptr_t* result) {
    bool first_press = !(lp & kKeyWasDown);
    // while a line is typed the keys are its own, but for those with Alt
    if ((msg == WM_KEYDOWN || key == VK_F10) && chat::KeyDown(int(key), first_press)) return Take(result);
    // a panel key bound to a letter types in the search bar, F1 to F24 still close the panel
    bool typed = app::TypingSearch() && (key < VK_F1 || key > VK_F24);
    if (first_press && !typed && input::PanelKey(int(key))) {
        app::ToggleMenu();
        return Take(result);
    }
    if (first_press && !app::MenuOpen() && input::HudKey(int(key))) {
        g_hud_hidden = !g_hud_hidden;
        return Take(result);
    }
    if (first_press && input::ScreenshotKey(int(key))) {
        RequestScreenshot();
        return Take(result);
    }
    if (first_press && !app::MenuOpen() && HasPhotoMode() && input::PhotoKey(int(key))) {
        RequestPhotoMode();
        return Take(result);
    }
    bool alt = lp & kAltHeld;  // Alt+F4 closes the game
    // in play only: in the game's menus, the pause's too, the keys do nothing (the pause has its own lines for them)
    bool in_play = !app::MenuOpen() && !input::InMenu();
    if (first_press && !alt && in_play && input::QuickSaveKey(int(key))) {
        RequestSave();
        return Take(result);
    }
    if (first_press && !alt && in_play && input::QuickLoadKey(int(key))) {
        RequestLoad();
        return Take(result);
    }
    if (first_press && !alt && !app::MenuOpen() && input::CheckpointsKey(int(key))) {
        RequestCheckpointsPage();
        return Take(result);
    }
    if (first_press && !app::MenuOpen() && key == VK_NUMPAD9) game::Opt().swap_bodies = !game::Opt().swap_bodies;
    if (first_press && !app::MenuOpen() && key == VK_NUMPAD6) game::g_smoke_key = game::VolumetricSmoke() ? 0 : 1;
    if (first_press && !app::MenuOpen() && input::TexturesKey(int(key))) {
        app::ToggleHdTextures();
        return Take(result);
    }
    // the search bar's text goes first
    if (msg == WM_KEYDOWN && key == VK_ESCAPE && app::MenuOpen() && !app::Capturing()) {
        if (!app::ClearSearch()) app::ToggleMenu();
        return Take(result);
    }
    return false;
}

// the arrow over the panel, the menu cursor over the game's menus, none in play
void* MenuCursor() {
    if (app::MenuOpen() || input::PointerShown()) return LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW
    return input::CursorShown() ? app::CursorImage() : nullptr;
}

// F10 is a system key: the window menu it would open stalls the game window's messages
bool SwallowKeyMenu(uintptr_t command, intptr_t* result) {
    if ((command & kSysCommandMask) != SC_KEYMENU) return false;
    return Take(result);
}

// the player's icon on the window and the taskbar, or the game's; the exe's own is set when it is built (CMakeLists.txt)
void WindowOpened(void* hwnd) {
    app::ShowGameIcon(hwnd);
    std::wstring file = Resource("icon.ico").wstring();
    auto set = [&](WPARAM kind, int across, int down) {
        HANDLE icon = LoadImageW(nullptr, file.c_str(), IMAGE_ICON, GetSystemMetrics(across), GetSystemMetrics(down), LR_LOADFROMFILE);
        if (icon) SendMessageW(static_cast<HWND>(hwnd), WM_SETICON, kind, LPARAM(icon));
    };
    set(ICON_BIG, SM_CXICON, SM_CYICON);
    set(ICON_SMALL, SM_CXSMICON, SM_CYSMICON);
    input::StartMouse(hwnd);
}

bool Message(void* hwnd, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result) {
    switch (msg) {
        case WM_CREATE:
            UpdateSplashMonitor();
            StartLoadingCircle(hwnd);
            // relaunched, it opens where the previous instance's window was
            if (!app::HandingOver()) UpdateWindowMonitor(hwnd);
            return false;
        case kHostApplyDisplay:
            UpdateWindowMonitor(hwnd);
            return false;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            return PanelKeyDown(msg, wp, lp, result);
        case WM_KEYUP:
            if (wp == VK_CAPITAL && !chat::Typing() && !app::MenuOpen()) input::UndoCapsLock();
            return false;
        case WM_SYSCOMMAND:
            return SwallowKeyMenu(wp, result);
        case WM_INPUT:
            input::OnRawInput(reinterpret_cast<void*>(lp));
            return false;
        case WM_CHAR:
            input::OnChar(uint32_t(wp));
            chat::OnChar(uint32_t(wp));
            return false;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) input::Settle();
            return false;
        case WM_SETCURSOR:
            // the game has no pointer of its own; the panel shows the arrow, the game's menus the menu cursor
            if (LOWORD(lp) != HTCLIENT) return false;
            SetCursor(static_cast<HCURSOR>(MenuCursor()));
            *result = TRUE;
            return true;
    }
    return false;
}

// The SDK reads and sets the controller slot numbered as the port. A player port takes the slot it is set to, so a
// slot read or set for another port goes past these hooks.
thread_local bool g_raw = false;
std::array<std::atomic<uint32_t>, kPlayers> g_motors{};  // by slot: left << 16 | right as its player last set

input::Pad RawPad(int slot) {
    g_raw = true;
    input::Pad pad = input::Poll(slot);
    g_raw = false;
    return pad;
}

void RawRumble(int slot, uint16_t left, uint16_t right) {
    g_raw = true;
    input::Rumble(slot, left, right);
    g_raw = false;
}

// not plain negation: -32768 has no positive
int16_t Flip(int16_t v) { return int16_t(-1 - v); }

// The game drops a stick axis inside 30 of its 100 (0xE76DD): the axis is moved so that zone starts where the chosen
// one does, the identity at the game's own
int16_t MoveDeadZone(int16_t value, float zone) {
    constexpr float kStickMax = 32767.0f;
    float v = std::min(std::abs(float(value)) / kStickMax, 1.0f);
    if (v <= zone) return 0;
    float out = (kGameDeadZone + (v - zone) / (1.0f - zone) * (1.0f - kGameDeadZone)) * kStickMax;
    return int16_t(std::lround(value < 0 ? -out : out));
}

void ApplyDeadZone(input::Pad& pad) {
    float zone = Opt().pad_dead_zone;
    if (zone <= 0.0f || zone == kGameDeadZone) return;
    for (int16_t* axis : {&pad.lx, &pad.ly, &pad.rx, &pad.ry}) *axis = MoveDeadZone(*axis, zone);
}

uint16_t ScaleMotor(uint16_t speed) {
    return uint16_t(std::min<uint32_t>(speed * Opt().vibration_strength / 100, 0xFFFF));
}

void InvertLook(input::Pad& pad) {
    if (Opt().invert_pad_x) pad.rx = Flip(pad.rx);
}

input::Pad SlotPad(int port, int slot, const input::Pad& own) {
    if (slot < 0) return input::Pad{};
    return slot == port ? own : RawPad(slot);
}

bool SlotOwned(int slot) {
    const auto& players = Opt().players;
    return std::any_of(players.begin(), players.end(), [slot](const PlayerPort& p) { return p.pad == slot; });
}

// the port's controller slot and, when set to, the keyboard, which is there without a controller; the game sees no
// input while the panel is open
void Pad(int port, input::Pad& pad) {
    if (g_raw || port < 0 || port >= kPlayers) return;
    PlayerPort player = Opt().players[size_t(port)];
    pad = SlotPad(port, player.pad, pad);
    ApplyDeadZone(pad);
    InvertLook(pad);
    if (player.keyboard) input::SeenPad(pad);
    if (player.keyboard) pad.connected = true;
    if (app::MenuOpen()) pad = input::Pad{.connected = pad.connected};
    else if (player.keyboard) input::ImageKeys(pad);
}

// to the port's own slot; what the SDK then sets on the slot numbered as the port is that slot's player's.
// The controller keeps still while the keyboard and mouse were used last.
void Rumble(int port, uint16_t& left, uint16_t& right) {
    if (g_raw || port < 0 || port >= kPlayers) return;
    PlayerPort player = Opt().players[size_t(port)];
    if ((player.keyboard && input::KeyboardActive()) || FocusPaused()) {
        left = 0;
        right = 0;
    }
    left = ScaleMotor(left);
    right = ScaleMotor(right);
    if (player.pad >= 0) g_motors[size_t(player.pad)] = uint32_t(left) << 16 | right;
    if (player.pad >= 0 && player.pad != port) RawRumble(player.pad, left, right);
    uint32_t motors = SlotOwned(port) ? g_motors[size_t(port)].load() : 0;
    left = uint16_t(motors >> 16);
    right = uint16_t(motors);
}

}  // namespace

// motors run until set again, and the game does not while it is held or a state is put back
void StopRumble() {
    for (int slot = 0; slot < kPlayers; slot++) {
        g_motors[size_t(slot)] = 0;
        RawRumble(slot, 0, 0);
    }
}

namespace {

std::string PortName(const PlayerPort& p) {
    std::string name = p.keyboard ? "keyboard" : "";
    if (p.pad >= 0) name += (name.empty() ? "controller" : "+controller") + std::to_string(p.pad + 1);
    return name.empty() ? "none" : name;
}

PlayerPort ParsePort(const std::string& name, PlayerPort fallback) {
    PlayerPort p;
    p.keyboard = name.find("keyboard") != std::string::npos;
    if (size_t at = name.find("controller"); at != std::string::npos && at + 10 < name.size()) {
        int n = name[at + 10] - '0';  // the digit after "controller"
        if (n >= 1 && n <= kPlayers) p.pad = n - 1;
    }
    return p.keyboard || p.pad >= 0 || name == "none" ? p : fallback;
}

std::string PlayerKey(int player) { return "player" + std::to_string(player + 1); }

// a device sits on one port only, and player 1 never has none
void LoadPlayers(const toml::table& settings, std::array<PlayerPort, kPlayers>& players) {
    for (int i = 0; i < kPlayers; i++) {
        PlayerPort& p = players[size_t(i)];
        p = ParsePort(settings[PlayerKey(i)].value_or(PortName(p)), p);
        for (int j = 0; j < i; j++) {
            if (players[size_t(j)].keyboard) p.keyboard = false;
            if (p.pad >= 0 && players[size_t(j)].pad == p.pad) p.pad = -1;
        }
    }
    auto used = [](const PlayerPort& p) { return p.keyboard || p.pad >= 0; };
    auto first = std::find_if(players.begin(), players.end(), used);
    if (first == players.end()) players[0] = PlayerPort{true, 0};
    else std::swap(players[0], *first);
}

struct FloatOption {
    const char* key;
    float Options::*value;
};
// the max frame rate is the display's refresh rate until the player sets one, not the runtime's 60
bool g_fps_cap_saved = false;
bool g_aniso_saved = false;

constexpr FloatOption kFloats[] = {
    {"mouse_sensitivity", &Options::mouse_sensitivity},
    {"mouse_vertical_sensitivity", &Options::mouse_vertical_sensitivity},
    {"aim_horizontal_sensitivity", &Options::aim_horizontal_sensitivity},
    {"aim_vertical_sensitivity", &Options::aim_vertical_sensitivity},
    {"pad_horizontal_sensitivity", &Options::pad_horizontal_sensitivity},
    {"pad_vertical_sensitivity", &Options::pad_vertical_sensitivity},
    {"pad_aim_horizontal_sensitivity", &Options::pad_aim_horizontal_sensitivity},
    {"pad_aim_vertical_sensitivity", &Options::pad_aim_vertical_sensitivity},
};

// what the options list cannot hold
void Load(const void* table) {
    const toml::table& t = *static_cast<const toml::table*>(table);
    Options& o = Opt();
    for (const FloatOption& f : kFloats) o.*f.value = float(t[f.key].value_or(double(o.*f.value)));
    // files from before the split have the one sensitivity
    if (!t["mouse_vertical_sensitivity"]) o.mouse_vertical_sensitivity = o.mouse_sensitivity;
    o.gyro.sensitivity = float(t["gyro_sensitivity"].value_or(double(o.gyro.sensitivity)));
    float zone = float(t["pad_dead_zone"].value_or(double(o.pad_dead_zone)));
    o.pad_dead_zone = zone > 0.0f ? std::clamp(zone, kMinDeadZone, 1.0f) : 0.0f;
    o.vibration_strength = std::clamp(o.vibration_strength, kMinVibration, kMaxVibration);
    o.monitor = t["monitor"].value_or(o.monitor);
    o.match_song = t["match_song"].value_or(o.match_song);
    o.lan_address = t["lan_address"].value_or(o.lan_address);
    o.online_server = t["online_server"].value_or(o.online_server);
    o.hide_address = t["hide_address"].value_or(o.hide_address);
    o.host_for = std::min(t["host_for"].value_or(o.host_for), 2u);
    o.host_pc_content = t["host_pc_content"].value_or(o.host_pc_content);
    o.host_retrowars = t["host_retrowars"].value_or(o.host_retrowars);
    if (const toml::table* keys = t["keys"].as_table())
        for (auto&& [id, value] : *keys)
            if (auto v = value.value<std::string>()) o.keys[std::string(id.str())] = *v;
    if (const toml::table* pads = t["pad_buttons"].as_table())
        for (auto&& [id, value] : *pads)
            if (auto v = value.value<std::string>()) o.pad_buttons[std::string(id.str())] = *v;
    if (const toml::array* weapons = t["custom_weapons"].as_array())
        for (size_t i = 0; i < o.custom_weapons.size() && i < weapons->size(); i++)
            o.custom_weapons[i] = (*weapons)[i].value_or(o.custom_weapons[i]);
    LoadPlayers(t, o.players);
    g_fps_cap_saved = t.contains("fps_cap");
    g_aniso_saved = t.contains("anisotropic_filtering");
    // files saved while they were off by default have them all false: on, unless the menu turned them off
    if (!o.surfaces_chosen) SetGroup(kSurfaces, true);
    EvenGroups();
}

// after the settings load, which leaves the runtime's own when there is no settings file
void Init() {
    if (!g_fps_cap_saved) app::Get().fps_cap = app::kFpsCapRefresh;
    if (!g_aniso_saved) app::Get().aniso = kDefaultAniso;
    input::LoadBindings();
    input::LoadPadBindings();
}

void Save(void* table) {
    toml::table& t = *static_cast<toml::table*>(table);
    for (const FloatOption& f : kFloats) t.insert(f.key, double(Opt().*f.value));
    t.insert("gyro_sensitivity", double(Opt().gyro.sensitivity));
    t.insert("pad_dead_zone", double(Opt().pad_dead_zone));
    t.insert("monitor", Opt().monitor);
    t.insert("match_song", Opt().match_song);
    t.insert("lan_address", Opt().lan_address);
    t.insert("online_server", Opt().online_server);
    t.insert("hide_address", Opt().hide_address);
    t.insert("host_for", Opt().host_for);
    t.insert("host_pc_content", Opt().host_pc_content);
    t.insert("host_retrowars", Opt().host_retrowars);
    toml::table keys;
    for (const auto& [id, value] : Opt().keys) keys.insert(id, value);
    t.insert("keys", keys);
    toml::table pads;
    for (const auto& [id, value] : Opt().pad_buttons) pads.insert(id, value);
    t.insert("pad_buttons", pads);
    toml::array weapons;
    for (uint32_t weapon : Opt().custom_weapons) weapons.push_back(int64_t(weapon));
    t.insert("custom_weapons", weapons);
    for (int i = 0; i < kPlayers; i++) t.insert(PlayerKey(i), PortName(Opt().players[size_t(i)]));
}

}  // namespace

Options& Opt() {
    static Options o;
    return o;
}

std::vector<uint32_t>& SavedLoadouts() {
    static std::vector<uint32_t> saved = {0, 0};
    return saved;
}

bool ControllerPlugged(int slot) { return slot >= 0 && slot < kPlayers && RawPad(slot).connected; }

input::Pad ControllerPad(int slot) { return RawPad(slot); }

int KeyboardPort() {
    for (int i = 0; i < kPlayers; i++)
        if (Opt().players[size_t(i)].keyboard) return i;
    return -1;
}

}  // namespace game

// resources\splash.png or .bmp, for the runtime, which puts the ending to it
static const std::wstring kSplash = [] {
    std::filesystem::path bitmap = game::Resource("splash.bmp");
    std::error_code ec;
    return (std::filesystem::exists(bitmap, ec) ? bitmap : game::Resource("splash.png")).replace_extension().wstring();
}();

// what the runtime asks of the game; strings must be set, hooks may stay null
const app::GameInfo app::kGame = {
    .title = L"007: Nightfire Enhanced", // window, splash and compiler
    .short_title = L"007 Nightfire",        // message boxes
    .name = L"007Nightfire",                // window classes, crash dumps, handover event
    .log = "007nightfire",                  // log file prefix
    .settings = "settings.toml",            // settings file beside the exe
    .splash = kSplash.c_str(),              // optional
    .missing = L"Put the game in the assets folder: its disc image (.iso), or default.xbe with its folders beside it.",
    .images = {{"default.xbe", "nightfire"},  // each recompiled xbe and its runtime, which nightfire.exe loads
               {"Driving.xbe", "driving"}},
    .options = {{"skip_intros", &game::Opt().skip_intros, nullptr},
                {"fps_counter", &game::Opt().fps_counter, nullptr},
                {"check_updates", &game::Opt().check_updates, nullptr},
                {"ask_to_start", &game::Opt().ask_to_start, nullptr},
                {"pause_on_focus_loss", &game::Opt().pause_on_focus_loss, nullptr},
                {"impact_effects", &game::Opt().impact_effects, nullptr},
                {"impact_size", nullptr, &game::Opt().impact_size},
                {"blood", &game::Opt().blood, nullptr},
                {"ragdolls", nullptr, &game::Opt().ragdolls},
                {"feet_on_ground", &game::Opt().feet_on_ground, nullptr},
                {"hit_sound", &game::Opt().hit_sound, nullptr},
                {"pc_characters", &game::Opt().pc_characters, nullptr},
                {"language", nullptr, &game::Opt().language},
                {"mouse_static_aim", &game::Opt().mouse_static_aim, nullptr},
                {"pad_static_aim", &game::Opt().pad_static_aim, nullptr},
                {"invert_mouse", &game::Opt().invert_mouse, nullptr},
                {"invert_mouse_x", &game::Opt().invert_mouse_x, nullptr},
                {"invert_pad_x", &game::Opt().invert_pad_x, nullptr},
                {"fov", nullptr, &game::Opt().fov},
                {"viewmodel_fov", nullptr, &game::Opt().viewmodel_fov},
                {"crosshair_type", nullptr, &game::Opt().crosshair_type},
                {"sharp_muzzle_flashes", &game::Opt().sharp_flashes, nullptr},
                {"hd_textures", &game::Opt().hd_textures, nullptr},
                {"xbox_button_pictures", &game::Opt().xbox_buttons, nullptr},
                {"crosshair_colour", nullptr, &game::Opt().crosshair_colour},
                {"crosshair_size", nullptr, &game::Opt().crosshair_size},
                {"crosshair_width", nullptr, &game::Opt().crosshair_width},
                {"crosshair_stroke", &game::Opt().crosshair_stroke, nullptr},
                {"crosshair_stroke_colour", nullptr, &game::Opt().crosshair_stroke_colour},
                {"health_bar", nullptr, &game::Opt().health_bar},
                {"health_bar_multiplayer", nullptr, &game::Opt().health_bar_multiplayer},
                {"ammo_counter", nullptr, &game::Opt().ammo_counter},
                {"ammo_counter_multiplayer", nullptr, &game::Opt().ammo_counter_multiplayer},
                {"name_colours", nullptr, &game::Opt().name_colours},
                {"radar", nullptr, &game::Opt().radar},
                {"radar_colour", nullptr, &game::Opt().radar_colour},
                {"radar_size", nullptr, &game::Opt().radar_size},
                {"radar_dots", nullptr, &game::Opt().radar_dots},
                {"radar_left", nullptr, &game::Opt().radar_left},
                {"text_chat", nullptr, &game::Opt().text_chat},
                {"sharp_pickups", &game::Opt().sharp_pickups, nullptr},
                {"sharp_subtitles", &game::Opt().sharp_subtitles, nullptr},
                {"subtitle_size", nullptr, &game::Opt().subtitle_size},
                {"speedometer", &game::Opt().speedometer, nullptr},
                {"vehicle_radar", &game::Opt().vehicle_radar, nullptr},
                {"dive_readouts", &game::Opt().dive_readouts, nullptr},
                {"vehicle_weapon_icons", &game::Opt().vehicle_weapon_icons, nullptr},
                {"vehicle_ammo", &game::Opt().vehicle_ammo, nullptr},
                {"jeep_readouts", &game::Opt().jeep_readouts, nullptr},
                {"fmv_scale", nullptr, &game::Opt().fmv_scale},
                {"hdr_output", &game::Opt().hdr_output, nullptr},
                {"colour_blind", nullptr, &game::Opt().colour_blind},
                {"voice_volume", nullptr, &game::Opt().voice_volume},
                {"vibration_strength", nullptr, &game::Opt().vibration_strength},
                {"custom_layouts", nullptr, &game::Opt().custom_layouts},
                {"gyro_aiming", &game::Opt().gyro.enabled, nullptr},
                {"gyro_axis", nullptr, &game::Opt().gyro.axis},
                {"gyro_button", nullptr, &game::Opt().gyro.button},
                {"gyro_button_mode", nullptr, &game::Opt().gyro.button_mode},
                {"gyro_recenter_button", nullptr, &game::Opt().gyro.recenter_button},
                {"msaa", nullptr, &game::Opt().msaa},
                {"taa", &game::Opt().taa, nullptr},
                {"fsr", &game::Opt().fsr, nullptr},
                {"smaa", &game::Opt().smaa, nullptr},
                {"ambient_occlusion", nullptr, &game::Opt().ambient_occlusion},
                {"contact_shadows", &game::Opt().contact_shadows, nullptr},
                {"shot_lights", &game::Opt().shot_lights, nullptr},
                {"bloom", &game::Opt().bloom, nullptr},
                {"water", &game::Opt().water, nullptr},
                {"reflections", &game::Opt().reflections, nullptr},
                {"snow", &game::Opt().snow, nullptr},
                {"footprints_last", nullptr, &game::Opt().footprint_seconds},
                {"bumps", &game::Opt().bumps, nullptr},
                {"surfaces_chosen", &game::Opt().surfaces_chosen, nullptr},
                {"surface_quality", nullptr, &game::Opt().surface_quality},
                {"gold_shine", &game::Opt().gold_shine, nullptr},
                {"steel_shine", &game::Opt().steel_shine, nullptr},
                {"glass_shine", &game::Opt().glass_shine, nullptr},
                {"shiny_cars", &game::Opt().shiny_cars, nullptr},
                {"dynamic_lighting", &game::Opt().dynamic_lighting, nullptr},
                {"heat_haze", &game::Opt().heat_haze, nullptr},
                {"explosions", &game::Opt().explosions, nullptr},
                {"spatial_sound", &game::Opt().spatial_sound, nullptr},
                {"explosion_shake", &game::Opt().explosion_shake, nullptr},
                {"volumetric_smoke", &game::Opt().volumetric_smoke, nullptr},
                {"better_goggles", &game::Opt().better_goggles, nullptr},
                {"scope_glass", &game::Opt().scope_glass, nullptr},
                {"gadget_screens", &game::Opt().gadget_screens, nullptr},
                {"modern_terminals", &game::Opt().modern_terminals, nullptr},
                {"pc_pistol", &game::Opt().pc_pistol, nullptr},
                {"retro_looks", &game::Opt().retro_looks, nullptr},
                {"weapon_auto_switch", &game::Opt().weapon_auto_switch, nullptr},
                {"hint_sound", &game::Opt().hint_notifications, nullptr},
                {"weapon_sway", &game::Opt().weapon_sway, nullptr},
                {"match_music", nullptr, &game::Opt().match_music},
                {"match_health_armor", nullptr, &game::Opt().match_supplies},
                {"match_music_volume", nullptr, &game::Opt().match_music_volume},
                {"laser_blinds", &game::Opt().laser_blinds, nullptr},
                {"space_sky", &game::Opt().space_sky, nullptr},
                {"space_flares", &game::Opt().space_flares, nullptr},
                {"space_visor", &game::Opt().space_visor, nullptr},
                {"space_suit_hud", &game::Opt().space_suit_hud, nullptr},
                {"damage_marker", &game::Opt().damage_marker, nullptr},
                {"sharp_results", &game::Opt().sharp_results, nullptr},
                {"invincibility", &game::Opt().invincibility, nullptr},
                {"infinite_ammo", &game::Opt().infinite_ammo, nullptr},
                {"noclip", &game::Opt().noclip, nullptr},
                {"mission_pistol", nullptr, &game::Opt().mission_pistol},
                {"secrets_warned", &game::Opt().secrets_warned, nullptr},
                {"exchange_weapons_line", nullptr, &game::Opt().exchange_weapons_line},
                {"exchange_guards_line", nullptr, &game::Opt().exchange_guards_line},
                {"paris_manual", &game::Opt().paris_manual, nullptr},
                {"first_paris_played", &game::Opt().first_paris_played, nullptr},
                {"driving_mission", nullptr, &game::Opt().driving_mission},
                {"driving_cheats", nullptr, &game::Opt().driving_cheats},
                {"two_missiles", &game::Opt().two_missiles, nullptr},
                {"debug_level", nullptr, &game::Opt().debug_level}},  // game settings kept in the settings file
    .load = game::Load,                     // reads more from the settings file's toml::table
    .save = game::Save,                     // writes more into it
    .init = game::Init,                     // after the settings load, before the window and boot
    .loaded = game::ReserveSlots,           // image in memory, before its entry point runs
    .window = game::WindowOpened,           // the game window is up
    .message = game::Message,               // window messages first; true takes one
    .ui = app::DrawUi,                      // ImGui drawing each frame
    .pad = game::Pad,                       // changes a polled pad
    .rumble = game::Rumble,                 // changes a rumble before it is set
};

#include <algorithm>
#include <cstring>
#include <string>
#include <unordered_map>

#include "common/key_pictures.h"
#include "common/mouse_keyboard.h"
#include "driving/prompts.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// PC prompts: while the keyboard and mouse drive Driving.xbe, its menus' button legend and the HUD's tutorial lines show
// pictures of the keys. A button's picture is taken where the game has chosen it and a copy of the key's given instead;
// its draw (0xD69A0) then finds the key's texture in the place of the buttons'.
namespace {

using kernel::G;
using kernel::R32;

// the legend's pictures on the stack at 0xDECFA, esi of them
constexpr uint32_t kPictures = 0x58;
constexpr uint32_t kMaxSlots = 7;

// the pause menu (ebp): its button pictures, by the names 0xDB5F7 looks them up with
constexpr uint32_t kSelectPicture = 0x1F8;      // A
constexpr uint32_t kBackPicture = 0x1F0;        // B
constexpr uint32_t kContinuePicture = 0x1EC;    // START
constexpr uint32_t kChangePagePicture = 0x1FC;  // dpad left and right
constexpr uint32_t kScrollPicture = 0x1E8;      // dpad up and down

// a picture: its place in the texture, the size shown, and which of its owner's textures it is in
constexpr uint32_t kPictureSize = 0x60;
constexpr uint32_t kPicturePlace = 0x30;  // left, right, top, bottom, of 1
constexpr uint32_t kPictureWidth = 0x40;
constexpr uint32_t kPictureHeight = 0x44;
constexpr uint32_t kPictureTexture = 0x4C;
constexpr uint32_t kTextures = 0x10;  // in the owner
constexpr float kLegendHeight = 20.0f;
constexpr float kOfLine = 0.6f;  // the tutorial lines' buttons are tall ones

// a texture of the game's: more of it in a part of its own, the D3DTexture there
constexpr uint32_t kTextureSize = 0x70;
constexpr uint32_t kTextureRest = 0x40;
constexpr uint32_t kTextureSelf = 0x48;
constexpr uint32_t kRestSize = 0x40;
constexpr uint32_t kRestUses = 0x04;
constexpr uint32_t kRestD3D = 0x28;

// the key doing a picture's button in the menus (src/driving/keyboard.cpp, FrontEnd.def); empty keeps the picture
std::string KeyFor(uint32_t menu, uint32_t picture) {
    if (picture == R32(menu + kSelectPicture)) return "ENTER";
    if (picture == R32(menu + kBackPicture)) return "BACKSPACE";
    if (picture == R32(menu + kContinuePicture)) return input::FirstKey("car_pause");
    if (picture == R32(menu + kChangePagePicture)) return gpu::key_art::kLeftRight;
    if (picture == R32(menu + kScrollPicture)) return gpu::key_art::kUpDown;
    return {};
}

// a key's picture, at the same address from then on, and the texture it is drawn from
struct Shown {
    uint32_t picture = 0;
    uint32_t texture = 0;
    uint32_t rest = 0;
    int32_t down = 0;  // from the button's top, to have its middle
};
std::unordered_map<std::string, Shown> g_shown;

// the key's picture in the place of a button's, or the button's if it can't be shown
uint32_t PictureOf(const std::string& key, uint32_t button) {
    if (key.empty() || !button) return button;
    const game::KeyPicture& art = game::KeyPictureOf(key);
    if (!art.texture) return button;
    Shown& shown = g_shown[key];
    if (!shown.picture) {
        shown.picture = mem::AllocSystem(kPictureSize + kTextureSize + kRestSize);
        if (!shown.picture) return button;
        shown.texture = shown.picture + kPictureSize;
        shown.rest = shown.texture + kTextureSize;
    }
    std::memcpy(kernel::HostPtr(shown.picture), kernel::HostPtr(button), kPictureSize);
    const float place[] = {0.0f, float(art.width) / float(art.texture_width), 0.0f,
                           float(art.height) / float(art.texture_height)};
    std::memcpy(kernel::HostPtr(shown.picture + kPicturePlace), place, sizeof(place));
    float stock = G<float>(button + kPictureHeight);
    float height = std::max(kLegendHeight, stock * kOfLine);
    G<float>(shown.picture + kPictureWidth) = art.Width(height);
    G<float>(shown.picture + kPictureHeight) = height;
    shown.down = int32_t(std::max(0.0f, (stock - height) / 2));
    return shown.picture;
}

// the key's texture, as the buttons' is but for the D3DTexture
uint32_t TextureLike(const Shown& shown, const std::string& key, uint32_t buttons) {
    std::memcpy(kernel::HostPtr(shown.texture), kernel::HostPtr(buttons), kTextureSize);
    std::memcpy(kernel::HostPtr(shown.rest), kernel::HostPtr(R32(buttons + kTextureRest)), kRestSize);
    kernel::W32(shown.texture + kTextureRest, shown.rest);
    kernel::W32(shown.texture + kTextureSelf, shown.texture);
    kernel::W32(shown.rest + kRestUses, 2);  // never its last
    kernel::W32(shown.rest + kRestD3D, game::KeyPictureOf(key).texture);
    return shown.texture;
}

}  // namespace

// thiscall on the owner (x, y, picture, 0)
X86_EXTERN_FUNC(__imp__sub_000D69A0);
bool driving::DrawKeyPicture(X86Context& ctx, uint8_t* base) {
    uint32_t picture = R32(ctx.esp + 0xC);
    uint32_t y = ctx.esp + 8;
    auto it = std::find_if(g_shown.begin(), g_shown.end(), [&](const auto& s) { return picture && s.second.picture == picture; });
    if (it == g_shown.end()) return false;
    uint32_t at = ctx.ecx + kTextures + R32(picture + kPictureTexture) * 4;
    uint32_t buttons = R32(at);
    kernel::W32(at, TextureLike(it->second, it->first, buttons));
    kernel::W32(y, R32(y) + uint32_t(it->second.down));
    __imp__sub_000D69A0(ctx, base);
    kernel::W32(at, buttons);
    return true;
}

// The HUD's tutorial lines: 0xDA1D0 splits a line at its first *A*, *G*, *P* or *D* (gas, gadget, fire, weapon) and its
// callers draw that button's picture between the halves.
namespace {

constexpr const char* kButtonActions[] = {"car_accelerate", "car_gadget", "car_fire", "car_fire"};
constexpr uint32_t kButtons = 4;

std::string g_line_key;  // of the line just split, empty for its button

}  // namespace

X86_EXTERN_FUNC(__imp__sub_000DA1D0);
X86_FUNC(sub_000DA1D0) {
    __imp__sub_000DA1D0(ctx, base);
    bool key = input::KeyboardActive() && ctx.eax < kButtons;
    g_line_key = key ? input::FirstKey(kButtonActions[ctx.eax]) : std::string();
}

// at 0xDDBC5 and 0xDF0F9, once the button's picture is chosen
void DrivingLinePictureEdi(X86Context& ctx, uint8_t*) { ctx.edi = PictureOf(g_line_key, ctx.edi); }
void DrivingLinePictureEsi(X86Context& ctx, uint8_t*) { ctx.esi = PictureOf(g_line_key, ctx.esi); }

void DrivingRecompLegend(X86Context& ctx);  // options_menu.cpp

void DrivingLegendKeys(X86Context& ctx, uint8_t*) {
    DrivingRecompLegend(ctx);
    if (!input::KeyboardActive()) return;
    uint32_t count = std::min(ctx.esi, kMaxSlots);
    for (uint32_t i = 0; i < count; i++) {
        uint32_t at = ctx.esp + kPictures + i * 4;
        kernel::W32(at, PictureOf(KeyFor(ctx.ebp, R32(at)), R32(at)));
    }
}

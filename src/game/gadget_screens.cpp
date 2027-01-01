// The models' screens are textures of their own, "GLASS_CellPhoneScreenA_REV1" and the like. While one of the gadgets is
// in hand its textures' headers point at larger ones of ours, which a thread draws 15 or 30 times a second; with the setting
// off they point at the game's pixels again. A level that goes takes the headers with it, ours only are kept. The
// Decryptor's small display is a part of its body's texture: while it is in hand that mesh wears a screen's texture.
#include "game/gadget_screens.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <iterator>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "common/options.h"
#include "common/save_keep.h"
#include "game/decryptor_model.h"
#include "game/drawn_texture.h"
#include "game/gadget_art.h"
#include "game/mission_time.h"
#include "game/phone_gadget.h"
#include "game/play_clock.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace {

using game::gadget_art::Image;
using game::gadget_art::Moment;
using kernel::G;
using kernel::R32;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kPlayerObjects = 0x1F6654;  // the players' objects
constexpr uint32_t kPlayerCount = 4;
constexpr uint32_t kObjectType = 0xDB;
constexpr uint8_t kLivingPlayer = 3;
constexpr uint32_t kCharacter = 0xB8;
constexpr uint32_t kWeaponInHand = 0x52;  // signed byte: the record
constexpr uint32_t kController = 0xBC;
constexpr uint32_t kControllerHand = 0x778;
constexpr uint32_t kHandState = 0xD0;
constexpr int kTakingOut = 3, kFiring = 9;
constexpr int kDecryptor = 0x56;  // and the record after it

// a lock's code as it is put in or found out
constexpr uint32_t kCodeShown = 0x1F6575;  // its four digits
constexpr uint32_t kDigitsFound = 0x1F657B;  // u8: how many are, the rest change all the time
constexpr uint32_t kCodeLength = 4;
constexpr uint32_t kDecrypting = 0x1F657C;  // u8: the Decryptor is at work on one

// the small display's own digits, a texture's id for each of '0' to '9', which would lie over ours
constexpr uint32_t kDigitTextures = 0x181AB0;
constexpr uint32_t kFirstDigitTexture = 0x02000A09;

enum Gadget { kNone = -1, kPhone, kPda, kGadgets };

// a screen: whose it is, its texture's name and what draws it
struct Kind {
    Gadget gadget;
    const char* name;
    Image (*draw)(const Moment&);
    uint32_t width, height;
    bool upside_down = false;  // as the model wears it
};
constexpr uint32_t kSide = game::gadget_art::kSide, kMapSide = game::gadget_art::kMapSide * game::gadget_art::kMapFine;
constexpr Kind kKinds[] = {
    {kPhone, "GLASS_CellPhoneScreenA_REV1", game::gadget_art::PhoneMap, kMapSide, kMapSide},
    {kPhone, "GLASS_CellPhoneScreenB_REV1", game::gadget_art::PhoneFront, kSide, kSide / 2},
    {kPda, "v_pda_screenREDUCED_A", game::gadget_art::DecryptorFront, kSide, kSide / 2},
    {kPda, "v_pda_screen2REDUCED_B", game::gadget_art::DecryptorLid, kSide, kSide, true},
};
constexpr size_t kScreens = std::size(kKinds);
constexpr size_t kMap = 0;                // the phone's, above
constexpr size_t kDisplay = 2, kLid = 3;  // and the Decryptor's
// the one screen of our own model of it, which wears the display's texture
constexpr Kind kWhole{kPda, "v_pda_screenREDUCED_A", game::gadget_art::DecryptorWhole, kSide * 2, kSide * 2};
const Kind& KindOf(size_t i) { return i == kDisplay && game::DecryptorIsOurs() ? kWhole : kKinds[i]; }

constexpr uint32_t kMeshes = 0x2A0E68;  // the loaded meshes' records
constexpr uint32_t kMeshCount = 0x800;
constexpr uint32_t kMeshMagic = 0x0645584B;  // "KXE" 6
constexpr uint32_t kNameSize = 0x20;
constexpr uint32_t kMeshVertexCount = 8, kMeshGroupCount = 0x10, kMeshName = 0x2C, kMeshGroups = 0x54, kMeshVertices = 0x60;
constexpr uint32_t kGroupSize = 12;  // the number of its texture's record first, 16 bits
constexpr uint32_t kVertexSize = 28, kVertexUV = 0x14;  // of a mesh without bones

// a part of the Decryptor that wears another texture while our screens are on
struct Part {
    const char* mesh;
    uint32_t vertices, group;
    const char* texture;  // its own
    size_t screen;        // the one it wears
    bool whole;           // four corners, which then take the whole picture
};
constexpr Part kParts[] = {
    {"polySurface8", 4, 0, "v_pda_copyREDUCED_C", kDisplay, true},
    {"polySurface7", 40, 2, "v_pda_screenREDUCED_A", kLid, false},  // under the iris, the same shape
};

// the part in the level, and the game's own words in it
struct Worn {
    uint32_t mesh = 0;
    uint16_t texture = 0;
    float uv[4][2] = {};
};
Worn g_worn[std::size(kParts)];
save::Keep g_keep_worn{g_worn};

game::FoundTexture g_found[kScreens];
save::Keep g_keep{g_found};
game::OwnPixels g_own[kScreens];  // for good

bool Find(size_t i) { return game::FindTexture(g_found[i], kKinds[i].name); }

bool IsMesh(uint32_t record, const Part& p) {
    return record >= mem::kContiguousBase && mem::IsCommitted(record) && R32(record) == kMeshMagic &&
           R32(record + kMeshVertexCount) == p.vertices && R32(record + kMeshGroupCount) > p.group &&
           !std::strncmp(&G<char>(record + kMeshName), p.mesh, kNameSize);
}

uint32_t GroupOf(uint32_t mesh, const Part& p) { return R32(mesh + kMeshGroups) + p.group * kGroupSize; }

bool Wears(uint32_t mesh, const Part& p, const char* texture) {
    uint32_t number = G<uint16_t>(GroupOf(mesh, p));
    return number < game::kTextureRecordCount && game::TextureNamed(R32(game::kTextureRecords + number * 4), texture);
}

// dresses the part in our screen's texture, or in its own again
void Wear(size_t i, bool ours) {
    const Part& p = kParts[i];
    Worn& w = g_worn[i];
    bool on = w.mesh && IsMesh(w.mesh, p) && Wears(w.mesh, p, kKinds[p.screen].name);
    if (on == ours) return;
    if (!ours) {
        G<uint16_t>(GroupOf(w.mesh, p)) = w.texture;
        for (uint32_t v = 0; p.whole && v < 4; v++)
            std::memcpy(&G<uint8_t>(w.mesh + kMeshVertices + v * kVertexSize + kVertexUV), w.uv[v], sizeof(w.uv[v]));
        w = {};
        return;
    }
    w = {};
    uint32_t screen = 0;
    while (screen < game::kTextureRecordCount && R32(game::kTextureRecords + screen * 4) != g_found[p.screen].record) screen++;
    if (screen == game::kTextureRecordCount) return;
    for (uint32_t m = 0; m < kMeshCount && !w.mesh; m++) {
        uint32_t mesh = R32(kMeshes + m * 4);
        if (IsMesh(mesh, p) && Wears(mesh, p, p.texture)) w.mesh = mesh;
    }
    if (!w.mesh) return;
    w.texture = std::exchange(G<uint16_t>(GroupOf(w.mesh, p)), uint16_t(screen));
    if (!p.whole) return;
    float low[2] = {1, 1}, high[2] = {};
    for (uint32_t v = 0; v < 4; v++) {
        std::memcpy(w.uv[v], &G<uint8_t>(w.mesh + kMeshVertices + v * kVertexSize + kVertexUV), sizeof(w.uv[v]));
        for (int a = 0; a < 2; a++) low[a] = std::min(low[a], w.uv[v][a]), high[a] = std::max(high[a], w.uv[v][a]);
    }
    for (uint32_t v = 0; v < 4; v++) {
        for (uint32_t a = 0; a < 2; a++) {
            float edge = w.uv[v][a] * 2 > low[a] + high[a] ? 0.0f : 1.0f;  // its body's picture lies the other way up
            G<float>(w.mesh + kMeshVertices + v * kVertexSize + kVertexUV + a * 4) = edge;
        }
    }
}

void ShowDigits(bool game) {
    for (uint32_t i = 0; i < 10; i++) kernel::W32(kDigitTextures + i * 4, game ? kFirstDigitTexture + i : 0);
}

// ---- the thread that draws

struct Drawn {
    std::vector<uint32_t> texels;  // every level, as the console keeps them
    bool fresh = false;
};
struct Artist {
    std::mutex lock;
    std::condition_variable wake;
    bool wanted = false;
    Gadget gadget = kNone;
    Moment moment;
    Drawn drawn[kScreens];
    std::once_flag started;
};

Artist& TheArtist() {
    static Artist* artist = new Artist;  // its thread outlives the program's own variables
    return *artist;
}

void Draw() {
    Artist& a = TheArtist();
    for (;;) {
        Gadget gadget;
        Moment moment;
        {
            std::unique_lock l(a.lock);
            a.wake.wait(l, [&] { return a.wanted; });
            gadget = a.gadget, moment = a.moment;
        }
        for (size_t i = 0; i < kScreens; i++) {
            const Kind& kind = KindOf(i);
            if (kind.gadget != gadget || (i == kLid && game::DecryptorIsOurs())) continue;
            Image image = kind.draw(moment);
            for (uint32_t y = 0; kind.upside_down && y < image.height / 2; y++) {
                auto row = image.px.begin() + y * image.width, other = image.px.end() - (y + 1) * image.width;
                std::swap_ranges(row, row + image.width, other);
            }
            std::vector<uint32_t> texels = game::Texels(std::move(image));
            std::lock_guard l(a.lock);
            a.drawn[i] = {std::move(texels), true};
        }
        std::lock_guard l(a.lock);
        a.wanted = false;
    }
}

// ---- what the gadget in hand is doing

struct Doing {
    Gadget gadget = kNone;
    bool firing = false;
    Clock::time_point out, fired, stopped;
    bool stopped_once = false;
};
Doing g_doing;
Clock::time_point g_digit;  // when it began on the digit it looks for
uint32_t g_digits = 0;     // how many it had then
Clock::time_point g_decrypted;  // when it last worked on a lock
char g_last_code[5];

Gadget InHand(uint32_t player) {
    if (!player || G<uint8_t>(player + kObjectType) != kLivingPlayer) return kNone;
    uint32_t character = R32(player + kCharacter);
    int weapon = character ? G<int8_t>(character + kWeaponInHand) : 0;
    return game::PhoneInHand(player) ? kPhone : weapon == kDecryptor || weapon == kDecryptor + 1 ? kPda : kNone;
}

int HandState(uint32_t player) {
    uint32_t controller = R32(player + kController);
    uint32_t hand = controller ? R32(controller + kControllerHand) : 0;
    return hand ? G<uint8_t>(hand + kHandState) : 0;
}

float Since(Clock::time_point then, Clock::time_point now) { return std::chrono::duration<float>(now - then).count(); }

Moment Now(int state, Gadget gadget, Clock::time_point now) {
    constexpr float kShowFound = 2.5f;
    static const Clock::time_point start = now;
    Doing& d = g_doing;
    if (d.gadget != gadget || (state == kTakingOut && Since(d.out, now) > 1.5f)) {
        d = {};
        d.gadget = gadget;
        d.out = now;
    }
    bool firing = state == kFiring;
    if (firing && !d.firing) d.fired = now;
    if (!firing && d.firing) d.stopped = now, d.stopped_once = true;
    d.firing = firing;

    Moment m;
    m.time = std::chrono::duration<double>(now - start).count();
    m.on = Since(d.out, now);
    m.use = firing ? Since(d.fired, now) : -1;
    float stopped = d.stopped_once && !firing ? Since(d.stopped, now) : -1;
    m.done = stopped >= 0 && stopped < kShowFound ? stopped : -1;
    if (gadget == kPda && G<uint8_t>(kDecrypting)) {  // at a lock: the digits it has found so far
        uint32_t found = G<uint8_t>(kDigitsFound);
        for (uint32_t i = 0; i < kCodeLength; i++) g_last_code[i] = i < found ? G<char>(kCodeShown + i) : '*';
        if (found != g_digits || Since(g_decrypted, now) > 0.5f) g_digit = now, g_digits = found;
        g_decrypted = now;
        m.digit = Since(g_digit, now);
        m.decrypted = game::DecryptedPart();
        std::memcpy(m.code, g_last_code, sizeof(m.code));
    } else if (gadget == kPda && Since(g_decrypted, now) < kShowFound) {
        std::memcpy(m.code, g_last_code, sizeof(m.code));
    }
    game::TimeOfDay shown = game::ShownTime();
    m.hour = shown.hour, m.minute = shown.minute;
    if (gadget == kPhone) game::FillPhone(m);
    return m;
}

}  // namespace

bool game::DecryptorInHand(uint32_t player) { return InHand(player) == kPda; }

void game::UpdateGadgetScreens() {
    const bool whole = DecryptorIsOurs();  // our models are there for their screens
    ShowDigits(!Opt().gadget_screens && !whole);
    if (!Opt().gadget_screens) {
        for (size_t i = 0; i < std::size(kParts); i++) Wear(i, false);
        for (size_t i = 0; i < kScreens; i++) {
            if (i != kMap && !(whole && i == kDisplay) && g_found[i].record && g_own[i].data && Find(i)) game::PointTexture(g_found[i], g_own[i], false);
        }
    }
    auto ours = [&](size_t i) { return whole && i >= kDisplay ? i == kDisplay : Opt().gadget_screens || i == kMap; };
    uint32_t which = 0;
    Gadget gadget = kNone;
    for (uint32_t i = 0; i < kPlayerCount && gadget == kNone; i++) {
        gadget = InHand(R32(kPlayerObjects + i * 4));
        which = i;
    }
    if (gadget == kNone || (gadget != kPhone && !whole && !Opt().gadget_screens)) {
        g_doing = {};
        return;
    }
    Clock::time_point now = Clock::now();
    Moment moment = Now(HandState(R32(kPlayerObjects + which * 4)), gadget, game::PlayNow());
    Artist& a = TheArtist();
    std::call_once(a.started, [] { std::thread(Draw).detach(); });
    {
        constexpr std::chrono::milliseconds kEach{33}, kEachMap{66}, kEachMove{16};  // the map is a large picture
        static Clock::time_point next, last;
        std::lock_guard l(a.lock);
        // a call's window opens and closes too fast for the map's pace
        if (gadget == kPhone && moment.call.Moves()) next = std::min(next, last + kEachMove);
        if (!a.wanted && now >= next) {
            last = now;
            next = now + (gadget == kPhone ? kEachMap : kEach);
            a.gadget = gadget, a.moment = moment, a.wanted = true;
            a.wake.notify_one();
        }
    }
    for (size_t i = 0; i < kScreens; i++) {
        if (kKinds[i].gadget != gadget || !ours(i) || !Find(i) || !game::MakePixels(g_own[i], KindOf(i).width, KindOf(i).height)) continue;
        game::PointTexture(g_found[i], g_own[i], true);
        std::lock_guard l(a.lock);
        if (std::exchange(a.drawn[i].fresh, false)) game::PutPixels(g_own[i], g_found[i], a.drawn[i].texels);
    }
    for (size_t i = 0; gadget == kPda && !whole && i < std::size(kParts); i++) {
        if (g_found[kDisplay].record && g_found[kLid].record) Wear(i, true);
    }
}

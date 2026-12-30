#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "xdk/hle.h"

namespace pcmodel {
struct Model;
}

namespace game {

// The PC version's guns in the player's hands: xray\<name>.pcg holds one with the PC's hands and animations

// round a character's draw (0x16C20, fov.cpp): while its first-person model carries one of them, the gun draws in
// place of the console's hands and parts
void BeginHeldGun(X86Context& ctx, uint32_t object);
void EndHeldGun();

// the first-person figure whose gun's muzzle flash an object is, 0 for none or a gun of the console's
uint32_t FlashOwner(uint32_t object);
// the player whose grapple gun a rope (an object) hangs from, 0 for any other thing
uint32_t RopeOwner(uint32_t object);
// round the rope's update (0xAA190, fov.cpp) for a player, the game's own or once more as it is drawn: a hook that found
// nothing to hold comes back on it
void RopeComesBack(uint32_t player, void (*update)(X86Context&, uint8_t*), X86Context& ctx, uint8_t* base, bool drawn);
// a place of the world where a player's first-person model, drawn at its own angle, has to be to show there (fov.cpp)
void PlaceForModel(X86Context& ctx, uint32_t object, float (&at)[3]);
// a point of a figure (0x13070, fov.cpp): where the gun that stands in has its muzzle or sheds its shells
void PlaceGunPoint(uint32_t object, uint32_t point, uint32_t position, uint32_t matrix);

bool HidesPart(uint32_t object);  // a part of the console gun one of them stands in for

// round the draw of a part of a figure (0xDA750, 0x68930): the gun whose parts stand in for the console's
void BeginHeldPart(X86Context& ctx, uint32_t object);

// a mesh about to draw with its matrix (0xDDE50, xray.cpp); true if it must not
bool DrawHeldGun(X86Context& ctx, uint32_t item, uint32_t matrix);

// the mesh to draw for a console gun's in others' hands or on the ground while a PC gun stands in for it, else 0
uint32_t WorldGun(X86Context& ctx, uint32_t mesh);
// the matrix to draw one of their figures in others' hands or on the ground with, scaled to sit among the console's
uint32_t WorldGunMatrix(uint32_t item, uint32_t matrix);
// where one lying about in a match is drawn: as high as what is lowest of it needs, a magazine or a grip
uint32_t LyingGunMatrix(X86Context& ctx, uint32_t mesh, uint32_t matrix);

uint32_t PcGunText(uint32_t id);  // the text by one of our ids, 0 for the game's own

// in a match's weapon set (weapon_sets.cpp) a gun is kPcGun and its number, until a console weapon's record is lent to it
constexpr size_t kPcGuns = 4;  // the P90, the silenced MP9, the minigun; and the FAMAS, which is the console's own
constexpr size_t kMinigun = 2;
constexpr size_t kFamas = 3;
// RetroWars's guns come after them (tools/retrowars), in matches only: they are there once someone imported them. Their
// numbers are the same on every PC: a new one goes after the last.
constexpr size_t kRetroGuns = 16;
constexpr size_t kAllGuns = kPcGuns + kRetroGuns;
constexpr bool IsRetroGun(int gun) { return gun >= int(kPcGuns); }
constexpr uint32_t kPcGun = 0x100;
bool PcGunsHere();     // their files are there
bool PcGunsOffered();  // and a match may have them (pc_content.h)
bool FamasHere();      // the same for the FAMAS alone
bool FamasOffered();
bool RetroGunsHere();  // and for all of RetroWars's
bool RetroGunsOffered();
// RetroWars's looks for seven of the game's weapons, whose play stays as it is (setting WEAPON MODELS)
bool RetroLooksWanted();  // the setting (pc_content.cpp)
bool KnifeLooked();
float SwayMore(uint32_t player);  // of the view of that index: RetroWars's grenades sway more (weapon_sway.cpp)       // the knife of the matches is held and swung as RetroWars's M7, its look
bool HasRetroLook(uint32_t weapon);     // a weapon record is drawn with one now
// the AI AW's models while the looks are on, else null (covert_silencer.cpp): 0 in hand, 3 its bolt, 4 what is behind it
pcmodel::Model* AiAwLook(size_t model = 0);
int GunPictureAt(uint32_t record);      // whose picture the wheel and the lists have for it (wheel::GunIcon), or -1
int GunPictureOf(uint32_t weapon);      // the same for a weapon as the sets have it: the PC's and RetroWars's by kPcGun
bool PcGunOffered(size_t gun);
uint32_t PcGunName(size_t gun);
void LendPcGuns(std::span<uint32_t> weapons);  // theirs become the records lent, none a weapon among the rest
void LendGrapple();  // in others' hands, until the guns are taken back
void TakeBackPcGuns();
uint32_t OwnWeaponWord(uint32_t weapon, uint32_t offset);  // of a record, as it is while not lent

// a player's action was read (0x6C9A0, keyboard.cpp): the minigun fires once its barrels are up to speed
void HoldFire(X86Context& ctx, uint16_t player, uint32_t action, uint32_t which);

// their sounds (pc_gun_sounds.cpp), from xray\pc_guns.snd
constexpr float kSpinUpSeconds = 1.764f;  // the minigun's barrels coming up to speed: 1.8 times 0.98 s
constexpr size_t kRetroLooks = 7;  // whose sounds come after the guns' in their file
int GunSoundsOf(size_t gun);  // whose sounds it has: its own, or those of the RetroWars look it is drawn with
bool RetroGrenades();         // the grenades are RetroWars's
enum class GunSound { kShot, kReload, kReloadEmpty, kDraw, kHolster, kSpinUp, kSpinDown, kCount };
void StartGunSound(X86Context& ctx, uint32_t player, size_t gun, GunSound kind,
                   uint32_t place);  // in place of that player's last
void PlayOthersGunSound(X86Context& ctx, size_t gun, GunSound kind, uint32_t place);  // once, from someone else's
// Bomb Defusal's, made here: the bomb's beep, a key pressed as the code goes in, and the wire cut
void PlayTakenOut(X86Context& ctx, uint32_t place);  // as the pistols sound
enum class ShopSound { Buys, Returns, Refuses };
void PlayShopSound(X86Context& ctx, ShopSound sound);
enum class BombSound { Beep, Key, Cut };
void PlayBombSound(X86Context& ctx, BombSound sound, uint32_t place);
void PlayPhoneNotice(X86Context& ctx);  // a call comes in on the phone that is put away: the radio's tone, and a buzz
void MoveGunSound(uint32_t player, uint32_t place);
void StopGunSound(uint32_t player);
void PlayClang(X86Context& ctx, uint32_t place);  // metal struck hard, from a sound of the game's own
void HandSoundsFrame();  // each frame: a hum of the gun in hand stops with its holder's death
bool PcGunsInPlay();
int PcGunAt(uint32_t record);  // the PC or RetroWars gun a weapon record is now, in a match or a mission; -1 if none
constexpr float kRedDotZoom = 1.7320508f;  // all it has: what the SG 552's scope comes up at
bool GrappleGunShown(uint32_t player);  // that player's grapple is our gun, not the phone it was
bool HasRedDot(uint32_t record);  // the weapon record is the P90 now, or the minigun
bool PcGunInPlay(size_t gun);
uint32_t PcGunRecord(size_t gun);  // the record lent to it now, 0 while not in play
enum class ScopeStyle : uint8_t;
ScopeStyle PcGunScope(size_t gun);  // what it is aimed through
float PcGunFlash(size_t gun);  // how large its flash is, of its record's
bool FliesAsRocket(uint32_t record);     // the RPG-7
bool BurstsWhereItHits(uint32_t record);  // a gun of ours with explosive rounds (explosive_rounds.cpp)
bool IsFamas(int record);  // a weapon record is the FAMAS now, in either mode
// the first-person weapon was updated (0xBCAA0, reload_cancel.cpp): a reload that takes longer than the lender's is
// played slower, and its rounds come as it ends
void SlowPcGunReload(uint32_t player);
bool FamasAt(uint32_t place);  // of the first-person weapons the one nearest there is the FAMAS
int PcGunChanging(bool up);  // the PC gun a player is raising, or putting away; -1 if none, kKnifeComingUp
constexpr int kKnifeComingUp = -2;  // the match's knife, as it is taken out
bool KnifePoking(uint32_t object);  // a player's strike with the RetroWars look's knife is its poke, not a slash
// the knife's own sounds (pc_gun_sounds.cpp): a knife's round is about to be made, by that shooter
void KnifeStrikeMade(uint32_t shooter);
void KnifeTakenOut(X86Context& ctx, uint32_t player);  // one of the four people's, at its draw
// what a player's object holds in the first-person figure, and what that figure is doing (word +0xD0)
constexpr int16_t kHandFiring = 9, kHandLoading = 6;
struct HeldGun {
    int gun = -1;  // -1 for none of the PC guns, or for an object that is no player
    int16_t state = 0;
    uint32_t pause = 0;  // between its shots, in 60ths of a second
};
HeldGun PcGunHeldBy(uint32_t object);

// the PC guns in a mission, beside the console's weapons (pc_gun_places.cpp puts them there). One has a record of its own,
// and the figure, the animations and the sounds of a console weapon the level has loaded
constexpr uint32_t kMissionShot = 0x0FE0;  // the first gun's shot, a sound of ours, and the others' after it
void LendMissionGuns(X86Context& ctx);     // the level is loaded
bool MissionGuns();                        // it has one
uint32_t MissionRecord(size_t gun);        // the one it has where it is
uint32_t MissionGunLender(size_t gun);     // the console weapon, 0 while the gun is not there
uint32_t MissionGunMesh(size_t gun);       // its mesh's resource
// the ammo panel was updated: its column of rounds is as long as that gun's clip
void ShowPcGunRounds(X86Context& ctx, uint32_t panel, uint32_t player);
// Where a round reaches a character (0x364F0) the game knows some weapons by their number: the Korsakov K5's 0x43 and
// 0x44 put the one hit to sleep, and a round of 0x46 hurts no one. A mission gun in one of those records (the silenced
// MAC-10 and the minigun in 0x46) has its round taken there for the console gun it is like, while this lives.
struct ShotAsLender {
    explicit ShotAsLender(uint32_t contact);  // what the character touched
    ~ShotAsLender();
    ShotAsLender(const ShotAsLender&) = delete;
    ShotAsLender& operator=(const ShotAsLender&) = delete;
    uint32_t record = 0;  // whose number is the lender's now
    uint16_t own = 0;
};

// the figure's bones have just been posed for its draw: its arms go where the PC's hands are
bool PosesHeldArms(uint32_t object);
void PoseHeldArms(uint32_t instance);
void PcGunShot(uint32_t shooter);  // a round left their weapon

void FreePcGuns(X86Context& ctx);  // the level's tables are about to empty
void ForgetPcGunBuffers();         // the engine let every buffer go

// from xray.cpp: the slot in the engine's table of textures of a DXT1 picture, like the record of a loaded one
uint32_t MakePictureSlot(X86Context& ctx, uint32_t width, uint32_t height, const std::vector<uint8_t>& dxt,
                         uint32_t like);
void FreeMeshBuffers(X86Context& ctx, uint32_t vertex_buffer, uint32_t index_buffer);

}  // namespace game

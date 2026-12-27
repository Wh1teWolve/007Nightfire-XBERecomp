# Weapon wheel icons

The weapon wheel's icons come from [game-icons.net](https://game-icons.net), under
[CC BY 3.0](https://creativecommons.org/licenses/by/3.0/) (see `license.txt`):

- Skoll: fist, walther-ppk, glock, desert-eagle, mp5, ak47, steyr-aug, lee-enfield, smartphone
- Delapouite: uzi, sawed-off-shotgun, missile-launcher, time-dynamite, photo-camera, watch, car-key, key-card, lighter
- Lorc: grenade, flash-grenade, anchor, key, fountain-pen, cog, power-lightning

Some are turned level or have a second icon drawn over a corner; `make_icons.py` does that and writes
`src/common/wheel_icons.h`.

To draw your own, put a square PNG in `png/` named as the icon in the script's list (`Pistol.png`, `Grapple.png`,
`CarKey.png`...): white on transparent, or white on black. It replaces that icon's SVG. After changing `svg/`, `png/`
or the list, run the script again and rebuild:

    python tools/wheel_icons/make_icons.py

## Icons from the game's own models

`game/game_icons.py` draws most icons from the weapon and gadget models in your copy of the game: it unpacks the
archives in `assets/eurocom` with the game's own unpacking code (taken from `assets/default.xbe` and built as a small
32-bit program, `game/edl.c`, with Visual Studio's C++ tools; a release brings it built), draws each model side on and
shaded, and writes `resources/wheel_icons.bin`, which the wheel reads as the game starts. It is the game's art, so git
ignores it; delete it to go back to the drawings above.

    python tools/wheel_icons/game/game_icons.py

The PC version's P90, silenced MP9 and minigun and the FAMAS are drawn the same way where `resources/xray` (or
`--pc-guns`) has their files, and the Glock 17 from the game's Glock with the parts `src/game/glock.cpp` gives it.

The first run unpacks the archives (a few minutes) and keeps the files it needs in `.local/game_icons/`. Its list of
models is `MODELS` in the script. The melee, camera, watch, grapple, key, pen and gear icons keep their drawings.
The remote mine has both: the drawing in `png/` (from `draw_gadgets.py`) and, where there is one, the game's model over it.

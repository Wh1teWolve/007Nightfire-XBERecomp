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

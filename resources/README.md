# Resources

Everything you add to the game yourself goes in this folder. All of it is optional, and git ignores it: these files are yours, the games' or a font foundry's, so don't pass them on or commit them.

The game looks for a folder named `resources` beside `nightfire.exe`, or in any folder above it. When you build from source that is this folder. With a release it is the one that comes in the zip, and the setup of the first start, which `setup.bat` opens again, makes what the table says a tool makes.

| Put here | What it does | Where to get it |
| --- | --- | --- |
| `icon.ico` | The icon of the window and the taskbar. If it is here when you build, `nightfire.exe` gets it too. Without it the window shows the game's own icon, read from your `assets`, and `nightfire.exe` has a plain 007 in gold on black. | Any Windows icon. To make one from a picture on a white background: `python tools/exe_icon/make_icon.py picture.png resources/icon.ico` |
| `fonts\conduit-itc-regular.otf` | Crisp menu and HUD letters, with Sharp Text And HUD on. Without it the game's small letters are enlarged. | ITC Conduit is the game's typeface and is sold by its foundry. Without that file the first other `.otf` or `.ttf` in `fonts` is used. |
| `xray\` and `maps\` | The PC version's characters, guns, P99 and twelve multiplayer maps. | `python tools/pc_content/make.py "PC disc.iso"` makes both from your own PC disc. |
| `xray\rw_*` and `xray\dossier_rw_*` | RetroWars' three fighters and fifteen weapons, with their sounds and pictures. Its maps go in a `retrowars_maps` folder beside `nightfire.exe`. | The setup, or `build.bat retrowars`, makes them from your own copy of its installer ([how](../README.md#optional-retrowars-content)). |
| `xray\famas.pcg` | The FAMAS one can carry. | `python tools/famas/make_famas.py` makes it from your own game files. `make_hands.py` beside it makes `famas_hands.bin`, for the one in Phoenix Fire. |
| `xray\dossier_*.xrp` | The dossier's pictures of the added weapons. | `python tools/dossier/make_pictures.py` makes them from your own game files and the guns in `xray`. |
| `xray\sharpshooter.xrp` | The picture of the Sharpshooter mode, with two rifles. Without it the picture is a plain scope. | `python tools/mode_icon/make_sharpshooter.py --xray resources/xray` makes it from your own game files and the guns in `xray`. |
| `wheel_icons.bin` | The weapon wheel's icons, drawn from the game's own models. Without it they are plain drawings. | `python tools/wheel_icons/game/game_icons.py` makes it from your own game files and the guns in `xray`. |
| `textures\hd\` | Sharper textures, with HD Textures on. | `python tools/hd_textures/make_pack.py --esrgan FOLDER` makes them from your own game files. |
| `textures\flashes\` | Sharper muzzle flashes, with Sharp Muzzle Flashes on. | `python tools/hd_textures/flashes.py` makes them from your own game files. |
| `textures\replacement\` | Your own `.png` or `.dds` pictures in place of the game's, with Texture Replacement on. | Texture Dumping saves the game's to `textures\dumps`, under the names to use. |
| `hitmarker.wav` | The sound of Hit Sound. | Any `.wav` file. |
| `cursor.png` or `cursor.dds` | The menus' mouse pointer. | Any picture, its top left corner the tip. |
| `splash.png` or `splash.bmp` | A picture shown as the game starts. | Any picture. |

A full folder looks like this:

```
resources\
    icon.ico
    hitmarker.wav
    cursor.png
    splash.png
    fonts\conduit-itc-regular.otf
    maps\
    xray\
    textures\hd\
    textures\flashes\
    textures\replacement\
```

The game's own files do not go here but in the `assets` folder, as the main README says.

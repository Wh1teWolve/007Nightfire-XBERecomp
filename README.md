# 007: Nightfire - XBE Recomp
The ultimate way to play 007: Nightfire: the original Xbox version running natively on your PC, with checkpoints, local, LAN and online multiplayer, updated visuals, new multiplayer options, and optional maps, guns and characters from the PC version of the game.

![The Nightshift level at a high resolution, with HD textures](docs/screenshots/mission.jpg)

This is a fork of [TGP482's 007: Nightfire - XBE Recomp](https://github.com/TGP482/007Nightfire-XBERecomp), the original port, which was created using the [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp) tool. It adds gameplay, graphics and menu features, many of them from [007 Nightfire Remastered](https://github.com/papand7/007-Nightfire-Remastered) by papand7 and Harry. See [Credits](#credits).

> [!NOTE]
> This project does not include any game assets. You must provide the files from your own legally acquired copy of the Xbox version to install or build. The maps, guns and characters of the PC version are optional, and are made from your own copy of that version too: see [PC Content](#pc-content-optional).

## What This Fork Adds
Running the Xbox game on a PC at all, with its renderers, widescreen, mouse and keyboard and controller support, is [TGP482's work](#credits). On top of it, this fork adds the following. Everything is described under [Features](#features).

> [!IMPORTANT]
> What is marked **`Needs PC files`** uses content from the PC version of the game, which you convert from your own copy: see [PC Content](#pc-content-optional). Everything else needs only the Xbox version, and without the PC files the game runs the same, just without those extras.

### Single player
- **[Checkpoints](#general)**: go back to the last one, or start from any part of a mission, from the pause menu.
- **Quick saves**: <kbd>F4</kbd> saves and <kbd>F5</kbd> loads, anywhere in a mission, on foot and driving.
- **36 achievements**, a photo mode, a list of every cheat, and a choice of the assisted or the manual Paris drive.

| Checkpoints | Achievements |
|---|---|
| ![The list of a mission's parts in the pause menu](docs/screenshots/checkpoints.jpg) | ![The achievements page](docs/screenshots/achievements.jpg) |

### Combat
- **Sniper shots that hit**: in the original port, a scoped shot could pass straight through its target at some frame rates. This fork fixes it.
- **Deaths without a delay**: enemies fall the moment they are killed. In the original there was a pause before the animation started.
- **Better bullet hits**: dust and smoke in the colour of the surface, a hit sound, and lights from shots and explosions.
- **Ragdolls**: bodies go limp, settle on steps and against walls, and move when shot or walked into.
- **Blood**: spray, splashes on floors and walls, and stains on characters. It is off until you turn on BLOOD in the EFFECTS settings.

| Blood on a hit | Blood and a ragdoll |
|---|---|
| ![A guard hit by a shot, with blood on the ground](docs/screenshots/blood.jpg) | ![A body against a wall, with blood on the floor and wall](docs/screenshots/blood-ragdoll.jpg) |

### Weapon wheel
Hold <kbd>Tab</kbd> and point: weapons on the outer ring, gadgets on the inner one. It was inspired by the weapon wheel in [Dokken1337's NightFire Xbox - PC Version](https://github.com/Dokken1337/NightfireXboxPCVersion), another project built on TGP482's port.

![The weapon wheel with ten weapons](docs/screenshots/weapon-wheel.jpg)

### Visuals
- **A sharp UI**: menus, text, HUD, crosshair and sniper scopes are drawn at your screen's resolution instead of being stretched from the Xbox's 640x480.
- **Snow**: more flakes, footprints that stay behind you, and snow that sparkles.
- **Reflections**: the castle's marble floors, polished wood, metal and wet ground mirror the room.
- **Golden guns**: the gold PPK, the gold P99 and the Golden Gun are polished metal that mirrors what is around them, with their ridges and engraving.
- **Water, bloom, contact shadows and bumpy surfaces**. Every effect has its own switch.
- **[HD textures](#hd-textures-optional)**: an optional pack you make from your own game files.

| Footprints in the snow | Snowfall |
|---|---|
| ![A trail of footprints in the snow](docs/screenshots/snow-footprints.jpg) | ![Guards outside the castle as it snows](docs/screenshots/snow.jpg) |
| **The castle's marble floor** | **Gold PPK, gold P99 and Golden Gun** |
| ![A painting mirrored in a marble floor](docs/screenshots/castle-marble.jpg) | ![The three golden guns in the Casino](docs/screenshots/gold-guns.jpg) |

### Crosshair and radar
Both are yours to set up, along with the health bar, name colours and score style, under HUD in the game's settings.
- **Crosshair**: cross, dot, ring, or cross and dot, in nine colours, at any size and line width, with an optional outline.
- **Multiplayer radar**: the original or two modern styles, in five colours and up to 150% in size, with white or red dots.

![The HUD options in the pause menu](docs/screenshots/hud-options.jpg)

| Crosshairs by width | Radar styles: Modern 1, Modern 2, Original |
|---|---|
| ![A cross and a ring in five widths](docs/screenshots/crosshairs.jpg) | ![The three radar styles in red](docs/screenshots/radar-styles.jpg) |

### Multiplayer
- **Split screen** with computer players, as on the Xbox, with more to set up: your own six weapons for a match, a choice of [radar](#crosshair-and-radar), and name colours for friends and enemies.
- **[LAN and online](#general)** for up to seven PCs. Online, the host gets a six-letter code and friends join with it.

> [!WARNING]
> LAN and online play are untested. They are included for you to try, but expect problems.

| Split screen | LAN and online |
|---|---|
| ![Two players in split screen on Fort Knox Grounds](docs/screenshots/split-screen.jpg) | ![The LAN and online page](docs/screenshots/lan-and-online.jpg) |

### From the PC version
**`Needs PC files`** for everything in this section. [A script](#pc-content-optional) converts it from your own copy of the PC version; none of it is included.
- **Twelve new multiplayer maps**, with working doors, lifts and computer players.
- **New weapons**: the P90, the silenced MP9 and the minigun, in their own weapon set and in your custom one.
- **The PC version's characters**, Q and Zoe among them.
- **The x-ray view**, a feature of the PC version that the Xbox version left out, brought back as a third mode of the glasses.

| Casino | Fort Knox Grounds |
|---|---|
| ![The Casino map](docs/screenshots/pc-map-casino.jpg) | ![The Fort Knox Grounds map](docs/screenshots/pc-map-fort-knox.jpg) |
| **Japanese Estate** | **Romania** |
| ![The Japanese Estate map](docs/screenshots/pc-map-japanese-estate.jpg) | ![The Romania map](docs/screenshots/pc-map-romania.jpg) |
| **The x-ray view** | **A custom weapon set with the P90** |
| ![Guards seen through the x-ray glasses](docs/screenshots/x-ray.jpg) | ![The Custom Weapons page](docs/screenshots/custom-weapons.jpg) |

## Installation
The latest version of [this fork](https://github.com/Wh1teWolve/007Nightfire-XBERecomp/releases) can be found in the Releases page. The original port has [releases of its own](https://github.com/TGP482/007Nightfire-XBERecomp/releases), without this fork's features.

- Place your game files in the `assets` folder. This can be an ISO, or the extracted data files. The USA and Europe releases are supported.
- Run `nightfire.exe`. The first start compiles the game's code for your PC, this only happens once.
- Game Settings can be adjusted in the in-game options menu while the game is running, or through the Settings overlay, which is opened with <kbd>F10</kbd> by default.

![The options in the pause menu](docs/screenshots/options.jpg)

## Features
### Display
- **Monitor** - Picks the monitor the game shows on, for Fullscreen and Borderless (and where Windowed opens). Lists every connected monitor by its Windows number and desktop resolution.
- **Display Mode** - Switch between Fullscreen, Borderless and Windowed.
- **Resolution** - Lists every mode your monitor reports and defaults to your desktop resolution, replacing the original 640x480 resolution.
- **Render Resolution** - Renders the game at 20% to 200% of the output resolution, allowing supersampling or downscaling independent of the window size.
- **Field of View** - Sets the horizontal field of view during gameplay from 45 to 140 degrees, defaulting to 80 (the game's own is 75). Cutscenes, other cameras and the zoom keep the original.
- **Viewmodel Field of View** - Adjusts the first-person weapon and arms field of view, from 45 to 140 degrees, with 75 being the game's default.
- **Max Frame Rate** - Caps the frame rate to your monitor's refresh rate or a custom value, or removes the cap entirely, replacing the Xbox's 30 FPS limiter.
- **V-Sync** - Reduces screen tearing.
- **HDR Output** - Enables HDR10 output on displays with Windows HDR turned on, detected automatically. Highlights extend up to the display's peak brightness.
- **FPS Counter** - Displays the frame rate on screen.
- **FMV Scale** - Choose between Fill, which makes the FMVs fill widescreen displays, and 4:3, which shows them in a 4:3 frame as on the original Xbox.
- **Sharp Movies** - Enlarges the FMVs with a sharper filter than the original's soft stretch.
- **Sharp Text And HUD** - Enlarges the text and the HUD with smooth, sharp edges. The magazines' rounds and the menus' pictures stay the game's own, and so do the health meters, with their circles drawn anew. The menus' letters get crisper still with a font file of your own: see [Menu Font](#menu-font-optional).
- **Modern Button Pictures** - Shows the buttons of today's Xbox controllers in prompts and menus: LB and RB for White and Black, Menu and View for Start and Back.
- **Keyboard and Mouse Pictures** - Prompts and menus show the keys and mouse buttons themselves while you play with them, and the controller's buttons while you play with one, on foot and driving.
- **Colour Blind Mode** - Adjusts the colours for Protanopia, Deuteranopia or Tritanopia.

### Graphics
- **Renderer** - Choose between DirectX 12, DirectX 11 and Vulkan, which can be switched while the game is running.
- **HD Textures** - Draws the sharper textures in the `textures\hd` folder in [resources](resources/README.md), where an HD texture pack goes. TOGGLE HD TEXTURES in the key bindings switches it as you play.
- **Ambient Occlusion** - Adds screen space ambient occlusion, creating soft contact shadows where surfaces meet. Choose between SSAO and GTAO.
- **Multisample Antialiasing (MSAA)** - Enables 2x, 4x or 8x MSAA to smooth jagged edges while preserving a sharp image, or Temporal Antialiasing (TAA).
- **Contact Shadows** - Adds small shadows right under and beside things, on foot and while driving.
- **Shot and Explosion Lights** - Muzzle flashes and explosions light up the walls and floor around them, on foot.
- **Bloom** - Bright lights, flashes and skies glow softly. The HUD is left alone.
- **Water Effects** - Waves, reflections, depth, glints and foam on water, on foot.
- **Floor Reflections** - Marble, polished floors and metal mirror the room, and so does wet ground in the rain, on foot.
- **Snow Effects** - More flakes where it snows, footprints, and snow that sparkles, on foot.
- **Bumpy Surfaces** - Stone, metal, ground and snow are lit as if their textures were raised, on foot. This and the six effects above it are on by default; turn them off first on a slow graphics card.
- **Reflective Gold Guns** - The gold PPK, the gold P99 and the Golden Gun are polished metal that mirrors the scene, in your hand and on others. On by default.
- **Subpixel Morphological Antialiasing (SMAA)** - Enables SMAA to smooth jagged edges across the whole frame with a softer image. SMAA also smooths alpha-tested edges such as fences and foliage, and can be combined with MSAA.
- **Anisotropic Filtering** - Forces the selected anisotropic filtering level on all textures.

### HUD
- **Crosshair Type** - Cross (the original), dot, ring, or cross and dot.
- **Crosshair Colour** - Red (the original), green, cyan, blue, yellow, orange, pink, white or black. In multiplayer games with teams it is the player's team's colour instead.
- **Crosshair Size** - From 50% to 300% of the original. The crosshair settings apply in single player on foot and in multiplayer; the driving missions keep their own.
- **Crosshair Width** - How thick the lines are, from 1 to 12 pixels whatever the size, or Automatic, which follows the size. 2 by default. The dot has no lines, so it follows the size alone.
- **Crosshair Stroke** - A line one pixel wide around the crosshair, so that it stands out on any background. Off by default.
- **Crosshair Stroke Colour** - Black (the default), white, red, green, cyan, blue, yellow, orange or pink.
- **Single Player Health Bar** - Choose between the wheel (the original) and the line that multiplayer uses, with its original art read from your game files. It is for the missions on foot.
- **Multiplayer Name Colours** - Team (the original) gives the names over players their team's colour. Friend or Enemy makes enemies Phoenix red and the players on your side MI6 blue, on the radar too; without teams everyone else is an enemy. Friend or Enemy by default.
- **Multiplayer Radar Style** - Original, Modern 1 or Modern 2. The last two are see-through with a beam ahead and round dots for the players: Modern 1 has a thin rim and two circles, Modern 2 a rim in four parts over a dial of ticks. Modern 1 by default.
- **Multiplayer Radar Colour** - Red (the original), green, blue, black or gold (the default), for either style.
- **Radar Match Setting** - RADAR under Player Mods turns the radar on or off for everyone in a match, split screen or LAN, in place of the choice in each codename.
- **Multiplayer Radar Size** - From 100% (the original) to 150% in steps of 5%, for every radar. 130% by default.
- **Multiplayer Radar Dots** - White (the original) or red (the default) for the other players in matches without teams. With teams they keep the team or the friend and enemy colours.
- **Multiplayer Score Style** - Team Outline (the original) draws your score with an outline in your team's colour. Shadow gives it the dark shadow the ammo has.
- The crosshair, the mark on grapple points and the sniper scopes, the opening mission's among them, are drawn at the screen's own resolution instead of being stretched from the Xbox's, so their lines stay sharp, and the whole picture is rendered at the full width of a widescreen display.

### Effects
- **Faster Deaths** - A character's fall starts on the frame they die, without the original's delay. It has no setting.
- **Impact Effects** - Bullets kick up dust and smoke in the surface's colour on every solid material, where most of them only flashed.
- **Impact Size** - Sizes the dust and smoke at a bullet's hit, from 100% (the original) to 400%.
- **Ragdolls** - A character who dies goes limp once the death animation has played, and settles on steps, railings and against walls. Bodies move when they are shot or walked into. The bodies of multiplayer players keep the animations.
- **Blood** - A bullet's hit on a character sprays blood, splashes the floor and walls and stains the character where it went in and out. The oldest splashes fade as new ones land. In multiplayer players bleed too, and a body and its blood stay until the same player or bot dies again. Turning it off also removes the blood already there. Off by default.
- **Hit Sound** - Plays a short tick when your shot hits a character. Place a `hitmarker.wav` in `resources` to replace it.

### Characters
- **Character Models** - **`Needs PC files`** Xbox or PC. PC draws the PC version's characters, with their heads and clothes, where `resources\xray` has them.
- **Feet On Slopes And Steps** - Characters bend their legs so that both feet rest on the ground under them.
- **PC Maps** - **`Needs PC files`** twelve multiplayer maps of the PC version, with working doors, lifts and ladders and routes for the computer players, after the Xbox's own in the map list, where `resources\maps` has them.
- **Q and Zoe** - **`Needs PC files`** two of the PC version's multiplayer characters, after the Xbox's own in the player and bot lists, where `resources\xray` has them.
- **PC Weapons** - **`Needs PC files`** one more weapon set for multiplayer: the PC version's P90, silenced MP9 and minigun, with their own sounds, beside the P99 and the sniper rifle, where `resources\xray` has them. The P90 also lies in The Nightshift, Chain Reaction, Phoenix Fire and Countdown, where some of Drake's guards carry it.
- **Custom weapon set** - pick a multiplayer match's six weapons yourself, from all of the console's and, with the PC files, the PC guns: choose Custom under Player Mods and confirm. The choice is kept.
- **X-Ray Skeletons** - **`Needs PC files`** The PC version's x-ray view, missing from the Xbox version, is back after night vision and infrared as the glasses' third mode. Without the files the glasses keep the Xbox's two. It shows guards see-through with a skeleton inside. Off, guards stay as they are and only their hidden guns show.
- **X-Ray Filter** - **`Needs PC files`** X-ray vision looks like x-ray film: black and white with hard contrast. Off, the scene keeps its own colours.

### Weapon Wheel
- Hold **Tab** (rebindable as WEAPON WHEEL) and point the mouse at a weapon on the outer ring or a gadget on the inner ring, then let go to take it out. The game's own switching rules apply, so the wheel doesn't open where the game wouldn't let you switch. Inspired by the wheel in [Dokken1337's NightFire Xbox - PC Version](https://github.com/Dokken1337/NightfireXboxPCVersion). Icons from [game-icons.net](https://game-icons.net) (CC BY 3.0) by Skoll, Delapouite and Lorc; see [tools/wheel_icons](tools/wheel_icons).

### Textures
- **Texture Replacement** - Replaces the game's textures with your own `.dds` or `.png` images in the `textures\replacement` folder in [resources](resources/README.md). They go before HD Textures where both have one.
- **Texture Dumping** - Saves every texture the game uses into the `textures\dumps` folder in `resources` as you play.
- **Dump Format** - Choose between PNG or DDS, which keeps the original compression and mipmaps.
- **HD texture pack** - [tools/hd_textures](tools/hd_textures/make_pack.py) makes a pack for HD Textures out of your own copy of the game: the world, people and things on foot, driving and in the PC maps, four times as large through [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN). Text, HUD and menus have their own setting, and blood and effects stay as they are.

### Input
- **Mouse and Keyboard** - Full keyboard and mouse support with raw input.
- **Controller** - Controller with SDL3 support.
- **Gyro Aiming** - Adds gyro aiming for controllers with motion sensors, such as the DualSense, DualShock 4 and Switch Pro Controller. Works together with the right stick.

### General
- **Skip Intros** - Skips the intro logos and the intro movie by itself. Off by default: they play, and any key, mouse click or controller button skips the one on screen.
- **Pause On Focus Loss** - Pauses the game and its sound while the window is in the background or minimized.
- **Audio Output** - Choose between Automatic, which follows your speakers, Mono, 2.0 Stereo and 5.1 Surround. 5.1 Surround places sounds behind you on the rear speakers.
- **Checkpoints** - The pause menu's OPTIONS tab has a CHECKPOINTS page during a mission. LAST CHECKPOINT goes back to the start of the current part of the mission with the health, armour and weapons you had there, as the retry after dying does. The mission's parts are listed below it, and picking one starts the mission from that part with its starting loadout.
- **Tighter Movement** - Jumps keep their height with a quicker rise and fall, and grenades fly faster and go off sooner. On by default; off, they are as in the original.
- **Mission Pistol** - picks the pistol you start missions with, among those your codename has won: the PPK, the gold PPK, the P99 or the gold P99. By default it is the last upgrade, as in the original. GOLD PISTOLS IN MULTIPLAYER, off, keeps both pistols plain in matches. Both take effect as the next level starts.
- **LAN And Online** - Untested so far, so expect problems. Multiplayer on up to seven PCs, from LAN AND ONLINE on the multiplayer screen, which otherwise starts a local match. One player hosts, picks the mode, map, rules and computer players as usual, and starts the match once the others are there; the others choose a team and character and wait. Each PC can bring split-screen players of its own, seven players and computer players in all at most. Hits, kills, scores, the clock and the radar setting are shared, so Arena and Team Arena are the modes it is made for: flags and other objectives are each PC's own. Everyone needs this version of the game.
  - **Online** - HOST ONLINE gives a six-letter code and copies it, ready to paste to your friends. They pick JOIN WITH A CODE, where a code they have copied is filled in already. No router settings are needed: the PCs connect to each other directly where they can, and through the room server where they cannot. PCs connected directly know each other's IP address, so share codes with people you trust. The room server this fork runs is on a free plan with a daily limit, shared by everyone, so online play may stop until the next day when it is used up. To use your own, set one up as [server/README.md](server/README.md) describes and put its address in `online_server` in `settings.toml` on every PC.
  - **On one network** - the others find the host's game in the list. Windows asks once to let the game through the firewall (UDP port 27788). Where a game isn't found by itself, put the host's address in `lan_address` in `settings.toml`.
- **Achievements** - 36 achievements, each with a picture from the game's own menus. 20 are for finishing missions, earning medals, playing on 00 Agent and finding Bond Moves; the other 16 are for Bond moments and how you play, such as cutting the castle's searchlights, three enemies with one explosion or a picture in photo mode. Winning one shows its picture and plays one of the game's own stings. They have a screen of their own, under Achievements on the main menu and in the pause menu's OPTIONS tab, which also shows what each mission's medals unlock, and are kept in `achievements.toml` beside the exe.
- **Paris Prelude, assisted or manual** - the first mission asks how to drive each time it starts: the guided version with automatic driving, scoping and slow motion, which the game only gives a new codename once, or the full one. Retries keep the answer.
- **Cheat list** - Secret Unlocks on the Codename page lists every cheat with its code and what it does while the keyboard and mouse play, with one icon for what can be earned in play and another for what only a cheat gives. They are grouped into driving, missions, upgrades and multiplayer, with what is unlocked or on in gold; left and right change the group. Selecting a row enters the code, or switches one of the driving missions' button cheats on or off. The first unlock asks first, as it skips the game's progression. A controller still opens the keypad; Y goes from one to the other.
- **Quick Save And Load** - <kbd>F4</kbd> saves anywhere in a mission, on foot or driving, and <kbd>F5</kbd> (both rebindable) goes back to that moment: place, health, ammunition, enemies and all. Both are in the pause menu's OPTIONS tab too. There is one save, kept in memory: it is gone when the game closes, and when it goes from a mission on foot to one at the wheel or back.
- **Photo Mode** - <kbd>F9</kbd> (rebindable), or PHOTO MODE in the pause menu's OPTIONS tab, pauses a mission, takes the HUD away and frees the camera. Fly with the mouse and the move keys or with a controller, and change the field of view, the exposure, the look and whether Bond is in the picture. <kbd>F12</kbd>, or Y on a controller, takes it.
- **Screenshots** - <kbd>F12</kbd> (rebindable) saves the picture without the Settings overlay to the `Screenshots` folder beside the exe.

### Miscellaneous
- **Boot Splash** - Place a `splash.png` (or `.bmp`) in `resources` to display a splash screen at launch.
- **Custom Menu Cursor** - Place a `cursor.png` (or `cursor.dds`) in `resources` to replace the Windows arrow in the game's menus.

## System Requirements
### Minimum
- **OS**
  - Windows 10 64-bit
- **CPU** with 2 cores and support for SSE4.2 and POPCNT
  - Intel Nehalem (Intel Core 1st Generation)
  - AMD Bulldozer (AMD FX series)
- **GPU** with support for Direct3D 11 or Direct3D 12
  - NVIDIA GeForce GT 630 (Kepler)
  - AMD Radeon HD 7750
  - Intel HD Graphics 510 (Skylake)
- **Memory**
  - 4 GB
- **Storage**
  - 3 GB for the game files, the compiled game code, saves and shader cache

## Building
### 1. Clone the Repository
Clone this repository using [Git](https://git-scm.com/).
```
git clone https://github.com/Wh1teWolve/007Nightfire-XBERecomp.git
```

### 2. Add the Required Game Files
Place your extracted game data files in the `assets` folder. `default.xbe` must be there, with `Driving.xbe` and the `driving` and `eurocom` folders beside it.

> [!NOTE]
> Building does not support the ISO format, so the files must be extracted. ISOs only work for playing.

### 3. Install Dependencies
Install [Visual Studio 2022](https://visualstudio.microsoft.com/downloads/) and select the following **Workloads** and **Individual components**:
- Desktop development with C++
- C++ Clang tools for Windows
- C++ CMake tools for Windows

> [!TIP]
> `build.bat` offers to install the Clang and CMake components for you if they're missing.

### 4. Build the Project
- Run `build.bat`. The first build recompiles the entire game and can take 30 to 90 minutes on weaker systems.
- When it finishes, run `out\build\release\nightfire.exe`.

## Optional Extras
None of these are needed to build or play. Everything you add goes in one folder, `resources`; [its README](resources/README.md) lists what goes where. They are your own files or made from them, and are not to be passed on.

### PC Content (optional)
The PC version's twelve multiplayer maps, its P90, silenced MP9 and minigun, its characters, Q and Zoe among them, and the x-ray view are converted from your own PC disc. It needs [Python 3](https://www.python.org/downloads/) with two packages, the build tools above, and the extracted Xbox files in `assets`:
```
pip install numpy pillow
python tools/pc_content/make.py "D:\path\to\the PC disc.iso"
```
The disc's drive or a folder with its files will do in place of the `.iso`. The guns and characters take a few minutes, the maps about an hour; `--only characters guns` leaves the maps out. They go into `resources\maps` and `resources\xray`. Without them the game runs as normal and shows only what the Xbox version has.

### HD Textures (optional)
A pack of sharper textures, made out of your own game files with [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN/releases) (the `ncnn-vulkan` download for Windows, unpacked to a folder). It needs a graphics card with Vulkan, about 2 GB of space and some patience:
```
python tools/hd_textures/make_pack.py --esrgan "C:\path\to\realesrgan"
```
It goes into `resources\textures\hd`. `--maps resources/maps` adds the PC maps' textures.

### Menu Font (optional)
The game's letters are small pictures of the ITC Conduit typeface, and enlarging them only goes so far. With a font file in `resources\fonts`, Sharp Text And HUD draws them from it. ITC Conduit is sold by its foundry and can't be included; its regular weight, as `conduit-itc-regular.otf`, gives the game's own look. Any other `.otf` or `.ttf` works too, each letter fitted to the space of the game's. Without a font the game's letters are enlarged.

### Icon (optional)
The game has a plain NF icon. To use one of your own instead, put it in `resources` as `icon.ico`: the game's window shows it, and if it is there as you build, `nightfire.exe` gets it too. `python tools/exe_icon/make_icon.py picture.png resources/icon.ico` makes one from a picture on a white background.

## Credits
- **[TGP482](https://github.com/TGP482)** made the [original port](https://github.com/TGP482/007Nightfire-XBERecomp) this is a fork of, and the [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp) tool under it, with **[Joshhhuaaa](https://github.com/Joshhhuaaa)**. The renderers, the settings overlay, widescreen, mouse and keyboard, controller support, MSAA, SMAA, HDR and much else are theirs. The Sponsor button on this page goes to them.
- **[007 Nightfire Remastered](https://github.com/papand7/007-Nightfire-Remastered)** by **papand7** and **Harry** (MIT) is where Sharp Movies, Sharp Text And HUD, Modern Button Pictures, Water and Snow Effects, Photo Mode, Ragdolls, Feet On Slopes And Steps, Tighter Movement, the network play that LAN And Online is built on and 19 of the achievements come from.
- **[NightFire Xbox - PC Version](https://github.com/Dokken1337/NightfireXboxPCVersion)** by **[Dokken1337](https://github.com/Dokken1337)** inspired the weapon wheel.
- **[game-icons.net](https://game-icons.net)**: the weapon wheel's icons, by **Skoll**, **Delapouite** and **Lorc** (CC BY 3.0).
- **[AMD FidelityFX](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK)**: FSR 3 (MIT).
- **[Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN)** enlarges the textures of the optional HD pack. It is not included.

The licences are in [THIRD_PARTY.md](THIRD_PARTY.md). This project's own code is under the [MIT License](LICENSE), as the original port's is.

007: Nightfire, its characters and its art belong to their owners. This is an unofficial fan project, not connected with or endorsed by them.

# 007: Nightfire - XBE Recomp Enhanced
The ultimate way to play 007: Nightfire: the original Xbox version running natively on your PC, with remodelled weapons and gadgets, updated visuals, checkpoints and quick saves, split screen, LAN and online multiplayer with new modes and computer players, and optional maps, guns and characters from the PC version of the game.

![The Nightshift level at a high resolution, with HD textures](docs/screenshots/mission.jpg)

This is a fork of [TGP482's 007: Nightfire - XBE Recomp](https://github.com/TGP482/007Nightfire-XBERecomp), the original port, which was created using the [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp) tool. It adds gameplay, graphics and menu features, many of them from [007 Nightfire Remastered](https://github.com/papand7/007-Nightfire-Remastered) by papand7 and Harry. See [Credits](#credits).

> [!NOTE]
> This project does not include any game assets. You must provide the files from your own legally acquired copy of the Xbox version to install or build. The maps, guns and characters of the PC version are optional, and are made from your own copy of that version too: the [first start's setup](#installation) makes it.

## What This Fork Adds
Running the Xbox game on a PC at all, with its renderers, widescreen, mouse and keyboard and controller support, is [TGP482's work](#credits). On top of it, this fork adds the following. Every setting and feature is on the [Features page](docs/FEATURES.md), and what changed in each release is in the [changelog](CHANGELOG.md).

> [!IMPORTANT]
> What is marked **`Needs PC files`** uses content from the PC version of the game, which the [first start's setup](#installation) makes from your own copy. Everything else needs only the Xbox version, and without the PC files the game runs the same, just without those extras.

### Remodelled weapons and gadgets
**New in 1.8.** Twelve weapons and gadgets have new, detailed models, made from scratch for this fork. They keep the original's shapes and animations, and their scope glass reflects what is around you. They are there in the missions and in matches.

![Ten remodelled weapons in Bond's hands, the satchel charge and the Decryptor](docs/screenshots/remodelled-weapons.jpg)

- **XM29**: takes the place of the AIMS-20's look, with six lights that count its grenades and a sight mark in the eyepiece.
- **Ruger MP9**: its second mode is a silencer that Bond screws on and off.
- **Sentinel and Scorpion**: the two rocket launchers now look different from each other. The guided one has a targeting screen.
- **Decryptor**: its screen finds the lock's real code digit by digit.
- **Bomb, pliers, medic box, keypads and proximity grenade**, new in 1.9: models of our own as well.
- **Exploding arrows**: in multiplayer the Delta Repeater can have arrows that explode just over a second after they hit.

### New gadgets
**New in 1.8**, with models of their own too.
- **Grapple gun**: based on GoldenEye's. The hook flies out on its cable, pulls you up, and comes back if it misses.
- **Bond's phone**: aim to raise it and read your objectives, with a map that shows the enemies around you. In the missions on foot, except Equinox, with <kbd>Caps Lock</kbd> as a shortcut. New in 1.9.1: hints from M, Q and Alura wait on it as calls, on every difficulty, and <kbd>F</kbd> answers.

| Grapple gun | Bond's phone |
|---|---|
| ![The grapple gun as its hook leaves for a grapple point in the snow](docs/screenshots/grapple-gun.jpg) | ![Bond's phone in the Japanese house, with the mission's objectives and a map on its screen](docs/screenshots/phone.jpg) |

### Visuals
- **A sharp UI**: menus, text, HUD, crosshair and sniper scopes are drawn at your screen's resolution instead of being stretched from the Xbox's 640x480.
- **Reflections**: marble floors, polished wood, metal, wet ground, windows, cars and scopes mirror their surroundings.
- **Guns that reflect**: the gold PPK, the gold P99 and the Golden Gun are polished metal, with their ridges and engraving. The steel of the other guns reflects faintly.
- **Snow**: more flakes, footprints that stay behind you for a while, and snow that sparkles.
- **Water and explosions**: waves, reflections and foam, shots that splash, and a column of water from a grenade. Optional explosions from 007 Nightfire Remastered throw fire, smoke and debris.
- **Volumetric smoke**: an optional smoke grenade cloud drawn as a real volume, lit by the room, that spreads from the can and that you can walk into.
- **Heat haze, better night vision and infrared, sharper muzzle flashes, bloom, contact shadows and bumpy surfaces**. Every effect has its own switch.
- **New views** from guided missiles, the small remote helicopters and tanks, and the Phoenix Ronin.
- **Fewer pauses**: shaders come with the release or are made while a level loads, and are kept between starts, so even a first play rarely stops the picture.
- **[HD textures](#hd-textures-optional)**: an optional pack you make from your own game files.

| Gold PPK, gold P99 and Golden Gun | The castle's marble floor |
|---|---|
| ![The three golden guns in the Casino](docs/screenshots/gold-guns.jpg) | ![A painting mirrored in a marble floor](docs/screenshots/castle-marble.jpg) |
| **Volumetric smoke** | **Headlight beams in Alpine Escape** |
| ![A smoke grenade's cloud hiding a player across a hall](docs/screenshots/volumetric-smoke.jpg) | ![Snowmobile headlights throwing beams over the snow at night](docs/screenshots/headlights.jpg) |
| **Footprints in the snow** | **Snowfall** |
| ![A trail of footprints in the snow](docs/screenshots/snow-footprints.jpg) | ![Guards outside the castle as it snows](docs/screenshots/snow.jpg) |

### Multiplayer
Up to eight people and eight computer players in one match, over LAN or online, or up to four people and eight computer players on one PC.

**Modes**
- **Gun Game**: every kill gets you the next weapon, from the P99 to the Golden Gun.
- **Sharpshooter**: everyone has the same random weapon, which changes for all at once every 10 to 120 seconds.
- **Infection**: the infected, with only a knife, turn whoever they kill.
- **One in the Chamber**: a Golden Gun with one bullet, and a kill gives it back.
- **Bomb Defusal**, **in beta, not thoroughly tested yet**: one side plants a bomb at A or B, the other stops it. New in 1.9.1: you earn credits and buy your weapons, armor and defuse kit before each round, an announcer calls the rounds, and the bomb can be held and thrown.

**Online**
- **[LAN and online play](docs/FEATURES.md#general)** for up to eight PCs, with a list of the games to join. A game is open to everyone online, to friends with its eight-letter code, or to your own network. With a code the PCs connect directly where they can, so the players can learn each other's IP address. OBFUSCATE MY IP hides yours, and adds lag.
- **A lobby like the original's**, with portraits, team boxes and signal bars. The host can kick a player, move one to the other team or remove a computer player, and anyone can mute a player's chat. On one PC each controller has its own cursor.
- **Matches that stay in step**, better in 1.8: weapons on the map, gun emplacements, hits, scores and objectives are the same on every PC.
- **A scoreboard** on <kbd>Caps Lock</kbd>, text chat with <kbd>Y</kbd> and <kbd>T</kbd>, and match results with your accuracy, favourite weapon and longest kill streak.

**Your match**
- **Medic boxes**, new in 1.9: the Health and Armor match setting puts armor, medic boxes or both on the map. A box gives half of your health back.
- **Radar by gunfire**, new in 1.8: enemies show when they fire, or when they are close and in sight. Silenced weapons only give you away at very close range. The [radar](#crosshair-and-radar) can also be always on, or off.
- **Gun emplacements**, new in 1.8: choose which gun the mounts have, or a random one.
- **Loadouts and weapon sets**: up to five pairs of weapons to pick from after each spawn, your own six weapons for a map, or random ones that change as you play.
- **A knife** that kills with one cut and lunges at an enemy a few steps ahead, and **a FAMAS** made from your own Xbox game files.
- **Computer players set up at once**: their number, difficulty, teams and characters on one page.
- **The missions' detailed character models**, every character open in free-for-all, and six more from the missions, each with their own first-person arms.
- **A kill feed** with weapon icons and headshots, and name colours for friends and enemies.
- **Match music**: the map's own, a random song, or one you choose, the game's or your own from a `custom_music` folder.

**Maps**
- **[Twelve maps from the PC version](#from-the-pc-version)** (**`Needs PC files`**): Casino, Fort Knox Grounds, Romania and more, with computer players.
- **[Counter-Strike map support](docs/FEATURES.md#characters)** (**`Needs PC files`**): put a `.bsp` map from Counter-Strike: Source, CS:GO, 1.6 or Condition Zero in a folder and play it here. Weapons, computer players and the menu picture are added by themselves. No Counter-Strike maps are included.

> [!WARNING]
> LAN and online play have only been tested by a few players, so you may still run into problems. Everyone in a match needs the same release: 1.9.3 does not find or join games of earlier versions.

| Scoreboard | Split screen | LAN and online |
|---|---|---|
| ![The scoreboard with eight people and eight computer players](docs/screenshots/scoreboard.jpg) | ![Two players in split screen on Fort Knox Grounds](docs/screenshots/split-screen.jpg) | ![The LAN and online page, with made-up games](docs/screenshots/lan-and-online.jpg) |

![The AI Bots page](docs/screenshots/ai-bots.jpg)

### From the PC version
**`Needs PC files`** for everything in this section. The [first start's setup](#installation) makes it from your own copy of the PC version. None of it is included.
- **Twelve new multiplayer maps**, with working doors, lifts and computer players.
- **New weapons**: the P90 and the minigun, in their own weapon set and in your custom one.
- **The PC version's characters**, Q and Zoe among them.
- **The PC version's P99**, in place of the Xbox's if you like it better.
- **The x-ray view**, which the Xbox version left out, back as a third mode of the glasses.

| Casino | Fort Knox Grounds |
|---|---|
| ![The Casino map](docs/screenshots/pc-map-casino.jpg) | ![The Fort Knox Grounds map](docs/screenshots/pc-map-fort-knox.jpg) |
| **Japanese Estate** | **Romania** |
| ![The Japanese Estate map](docs/screenshots/pc-map-japanese-estate.jpg) | ![The Romania map](docs/screenshots/pc-map-romania.jpg) |
| **The x-ray view** | **A custom weapon set with the P90** |
| ![Guards seen through the x-ray glasses](docs/screenshots/x-ray.jpg) | ![The Custom Weapons page](docs/screenshots/custom-weapons.jpg) |

### Missions
- **[Checkpoints](docs/FEATURES.md#general)**: go back to the last one, or start from any part of a mission, from the pause menu. The submarine mission starts you again at the stage you died in, not at the beginning.
- **Quick saves**: <kbd>F4</kbd> saves and <kbd>F5</kbd> loads, anywhere in a mission, on foot and driving.
- **Mission messages**, new in 1.8: objectives open in a gold box and decode themselves, and Mission Complete or Mission Failed runs across the screen, on foot and driving.
- **[A new Dossier](docs/FEATURES.md#characters)**: each mission's records and your own best runs, and its rewards as foil cards that lean toward the mouse and catch the light.
- **New mission results**: a 007 medal that slams in, your headshots and 007 tokens, and a reward card that spins into view the first time you earn it.
- **53 achievements**, with a Bond moment to find in almost every mission, a photo mode and a list of every cheat.
- **Ways to play the driving missions**: the assisted or the manual Paris drive, an SUV or a bonus race in Enemies Vanquished, and modifiers such as super bullets and double speed for all of them.
- **Loading screens with the mission's objective and a hint**, as on the PS2 and GameCube.
- **Unused voice lines**, new in 1.9.1: talk to Kiko at the party in The Exchange, shoot Mayhew's things in Double Cross, and hear more of Drake in Equinox. A few of the lines need your PC version.
- **Small touches**: the laser watch blinds enemies when its beam hits their face, and its hands tell the mission's time. Breath shows in the cold, and the grand piano in The Exchange's library plays a Bond tune.

| A new objective | Mission complete |
|---|---|
| ![The gold New Objective box over Bond's snowmobile in a driving mission](docs/screenshots/objective.jpg) | ![Mission Complete in gold across a driving mission](docs/screenshots/mission-complete.jpg) |
| **Checkpoints** | **Achievements** |
| ![The list of a mission's parts in the pause menu](docs/screenshots/checkpoints.jpg) | ![The achievements page](docs/screenshots/achievements.jpg) |

| The Dossier's rewards |
|---|
| ![The Dossier's Rewards page on four missions: the reward card in a gold frame beside the other rewards and their medals](docs/screenshots/dossier-rewards.jpg) |

### Hacking the Phoenix building
The computers, keypads and gadgets have sharp, moving screens in the original's colours. The Q-Worm takes a computer over before your eyes, the Decryptor works through a door's code, and codes are put in on a new keypad, which shows the code once you know it.

| The Q-Worm at work | The Decryptor on a door |
|---|---|
| ![A computer taken over by the Q-Worm, in four steps](docs/screenshots/q-worm.jpg) | ![The remodelled Decryptor with a door's code found and the word Unlocked](docs/screenshots/decryptor.jpg) |

### Scopes
Every scoped weapon has a sight of its own, drawn at your screen's resolution. The SG 552 and the grenade and rocket launchers had none before. Scopes that zoom show how far, their glass catches the light around you, and a shot kicks the sight up.

![Six sights: the sniper rifle, the SG 552, the grenade launcher, the Sentinel, the XM29 and the Phoenix Samurai](docs/screenshots/scopes.jpg)

### Weapon wheel
Hold <kbd>Tab</kbd> and point: weapons on the outer ring, gadgets on the inner one, with new gadget icons in 1.8. It was inspired by the weapon wheel in [Dokken1337's NightFire Xbox - PC Version](https://github.com/Dokken1337/NightfireXboxPCVersion), another project built on TGP482's port.

![The weapon wheel, with weapons on the outer ring and gadgets on the inner one](docs/screenshots/weapon-wheel.jpg)

### Driving missions
A new HUD shows your speed, a radar in the cars, the weapon you have chosen and its ammunition. The submarine has a depth scale, the remote torpedo's camera a full set of readouts, and the armoured jeep a compass. The frozen river and lake of Enemies Vanquished mirror the mountains, the trees and the cars. In Alpine Escape the snowmobiles' headlights throw real beams over the snow, and the crosshair is the one you set up.

| A car | The submarine |
|---|---|
| ![The car with its speed, radar and missiles](docs/screenshots/driving-hud.jpg) | ![The submarine with its depth scale](docs/screenshots/submarine-hud.jpg) |
| **The armoured jeep** | **The remote torpedo's camera** |
| ![The jeep with its compass and machine gun](docs/screenshots/jeep-hud.jpg) | ![The torpedo's camera with its compass, speed, range and depth](docs/screenshots/torpedo-camera.jpg) |

### Space
Equinox has sharp stars, northern lights round the Earth and softer lens flares, seen through the visor of Bond's spacesuit, with the suit's own readouts.

![The space station seen through the visor](docs/screenshots/space.jpg)

### Combat
- **Sniper shots that hit**: in the original port, a scoped shot could pass straight through its target at some frame rates. This fork fixes it.
- **Deaths without a delay**: enemies fall the moment they are killed. In the original there was a pause before the animation started.
- **Ragdolls**: bodies go limp, settle on steps and against walls, and move when shot or walked into.
- **Better bullet hits**: dust and smoke in the colour of the surface, an optional hit sound of your own, and lights from shots and explosions.
- **Blood**: spray, splashes on floors and walls, and stains on characters. It is off until you turn on BLOOD in the EFFECTS settings.

| Blood on a hit | Blood and a ragdoll |
|---|---|
| ![A guard hit by a shot, with blood on the ground](docs/screenshots/blood.jpg) | ![A body against a wall, with blood on the floor and wall](docs/screenshots/blood-ragdoll.jpg) |

### Crosshair and radar
Both are yours to set up, along with the health bars and name colours, under HUD in the game's settings. The edge of the screen also shows which side a hit came from.
- **Crosshair**: cross, dot, ring, cross and dot, or a cross without its top arm, in nine colours, at any size and line width, with an optional outline.
- **Multiplayer radar**: the original or two modern styles, in five colours and up to 150% in size, with white or red dots.

![The HUD options in the pause menu](docs/screenshots/hud-options.jpg)

| Crosshairs by width | Radar styles: Modern 1, Modern 2, Original |
|---|---|
| ![A cross and a ring in five widths](docs/screenshots/crosshairs.jpg) | ![The three radar styles in red](docs/screenshots/radar-styles.jpg) |

### Ammo counter
The rounds of each weapon drawn sharp, in the original's colours or in one pale gold, and a slimmer bar for the laser and the Phoenix Samurai. Missions and matches have a setting each, and the original stays a choice. The air and ledge-grip meter is drawn sharp too.

![The modern rounds, the flat ones and the laser's bar](docs/screenshots/ammo-counter.jpg)

## Installation
1. Download [007Nightfire-XBERecomp.zip](https://github.com/Wh1teWolve/007Nightfire-XBERecomp/releases/latest/download/007Nightfire-XBERecomp.zip) and extract all of it to a folder of its own. Nothing needs to be installed.
2. Run `nightfire.exe`. The program is not signed, so Windows may ask before it starts it: choose More info, then Run anyway.
3. The first start asks where your Xbox version is, as a disc image or a folder with its files, whether you have the PC version too, and what to make from them. The USA and Europe releases are supported. You can also place the Xbox files in the `assets` folder yourself.
4. It then compiles the game's code for your PC and makes what you ticked. That only happens once. With everything ticked that is 40 minutes on a fast PC and a few hours on a slow one, mostly for the PC maps and the HD textures: Play Now leaves the rest for the next start.

What can be ticked, all of it made on your PC out of your own games:

| | Needs | Takes about |
| --- | --- | --- |
| The FAMAS, sharper muzzle flashes, the dossier's pictures, the weapon wheel's icons, Sharpshooter's picture and the game's icon on `nightfire.exe` | the Xbox version | 2 to 5 minutes |
| The PC version's characters, guns, sounds and P99 | the PC version | 4 to 15 minutes |
| The PC version's twelve multiplayer maps | the PC version | 15 minutes to an hour |
| RetroWars' twelve maps, three fighters and sixteen weapons | [the RetroWars installer](#optional-retrowars-content), 4 GB of space meanwhile | 15 minutes to an hour |
| HD textures | a graphics card with Vulkan, 2 GB of space | 20 minutes to 3 hours |

When it is done you can let it delete the compiler files, about 300 MB, which are not needed to play. `setup.bat` asks again, for what you left out or if something went wrong. `logs\setup.log` says what did.

- Updates install themselves from 1.6 on: when a newer version is out, the game offers **Update now**, **Later** or **Skip this version** as it starts (mouse, keyboard or controller), and **See what's new** opens the release's page. Update now downloads the release from GitHub, checks it against the size and SHA-256 the release lists, puts it in place of the old files and starts the game again, which then compiles its code and makes what the new version changed in the setup's extras. Your saves, settings, achievements, custom maps and music, fonts, piano.txt and what the setup made stay as they are. If anything goes wrong, the old files are put back. From 1.5 or earlier, extract the new zip over the old folder once.
- All versions are on the [Releases page](https://github.com/Wh1teWolve/007Nightfire-XBERecomp/releases). The original port has [releases of its own](https://github.com/TGP482/007Nightfire-XBERecomp/releases), without this fork's features.
- Game Settings can be adjusted in the in-game options menu while the game is running, or through the Settings overlay, which is opened with <kbd>F10</kbd> by default. Type in its search bar to find a setting on any of its pages.

![The options in the pause menu](docs/screenshots/options.jpg)

### Optional RetroWars content
This repository contains the import scripts. RetroWars assets belong to their respective rights holders. The installer and the maps, models, textures, sounds, and animations generated from it are kept locally.

To use optional RetroWars content, the expected file is:

| | |
| --- | --- |
| Listing title | RetroWar Open Beta Installer |
| File name | `RetroWar_Installer_Beta.exe` |
| Size | 830,167,678 bytes |

Place it in the `assets` folder beside `nightfire.exe`, run `setup.bat` and tick **RetroWars maps, fighters and weapons**. The setup also asks for it on the first start, and once after an update for players who set up without it: pick the file and it is put in `assets` for you. For a [build from source](#building), place it in the repository's `assets` folder and run `build.bat retrowars`, which needs [Python 3](https://www.python.org/downloads/) with `pip install numpy pillow`.

The file is checked, then unpacked without installing RetroWars. It gives you:
- **Twelve multiplayer maps** with computer players.
- **Three characters**: Sniper, Medic and Engineer.
- **Sixteen guns**: AK-47, M4A1, G36C, MP5, MP7, TMP9, Winchester 1300, Colt, M249, AUG, L85A1, TAR-21, XM8, Dragunov SVD, AW50F and RPG-7. They come in four weapon sets, and in the lists for custom weapons and loadouts.
- **Two more Gun Game orders**: RetroWars' weapons only, or all 37 weapons of both games' orders.
- **WEAPON MODELS** in the settings, which can show seven of the game's own weapons with RetroWars' models. They play as before.

| AUG on Blue Storm | AK-47 on Cadoro |
|---|---|
| ![The AUG among the white villas of Blue Storm, a Nightfire bot ahead](docs/screenshots/retrowars-aug.jpg) | ![The AK-47 in Cadoro's walled desert town, a RetroWars bot ahead](docs/screenshots/retrowars-ak47.jpg) |
| **TAR-21 on Harbor Elia** | **RPG-7 on Beringia** |
| ![The TAR-21 in a storeroom at Harbor Elia, a Nightfire bot ahead](docs/screenshots/retrowars-tar21.jpg) | ![The RPG-7 in a corridor of a freighter on Beringia, a RetroWars bot far ahead](docs/screenshots/retrowars-rpg7.jpg) |

LAN and online matches can use it too: the host picks it in the **Extra content** row, and every PC in the match needs all of it, made by the same version of the game. Without the file the game runs as normal.

## More
- **[Features](docs/FEATURES.md)**: every setting and feature, one by one.
- **[Changelog](CHANGELOG.md)**: what changed in each release.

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
None of these are needed to build or play. With a release, the first start's setup makes them for you ([Installation](#installation)), except for the menu font and an icon of your own. When you build from source, this makes them all, with [Python 3](https://www.python.org/downloads/), `pip install numpy pillow` and Real-ESRGAN in `tools\realesrgan`:
```
python tools/setup/setup.py --parts extras pc maps hd --pc "D:\path\to\the PC disc.iso"
```
The sections below are for making one of them by hand. Everything you add goes in one folder, `resources`; [its README](resources/README.md) lists what goes where. They are your own files or made from them, and are not to be passed on.

### PC Content (optional)
The PC version's twelve multiplayer maps, its P90 and minigun, its P99, its characters, Q and Zoe among them, and the x-ray view are converted from your own PC disc. It needs [Python 3](https://www.python.org/downloads/) with two packages, the build tools above, and the extracted Xbox files in `assets`:
```
pip install numpy pillow
python tools/pc_content/make.py "D:\path\to\the PC disc.iso"
```
The disc's drive or a folder with its files will do in place of the `.iso`. The guns and characters take a few minutes, the maps about an hour; `--only characters guns` leaves the maps out, and `--esrgan "C:\path\to\realesrgan"` makes the P99's textures sharper (see [HD Textures](#hd-textures-optional)). They go into `resources\maps` and `resources\xray`. Without them the game runs as normal and shows only what the Xbox version has.

### Counter-Strike and Custom Maps (optional)
Maps from Counter-Strike: Source, CS:GO, Counter-Strike 1.6 and Condition Zero, and maps made by players for the PC version of Nightfire, can be played in local matches, and in LAN and online matches when everyone has the same files. No maps come with this project. What the game makes them ready with comes from your own PC disc, the first time only, and needs the same as [PC Content](#pc-content-optional):
```
python tools/pc_maps/custom.py --setup "D:\path\to\the PC disc.iso"
```
Then put `NAME.bsp` in a `custom_maps` folder beside `nightfire.exe` and start the game. It makes new maps ready in the background, which takes about ten minutes for a large one, and they come at the end of the map list. `custom_maps\converted` has a `NAME.failed` with the reason where one can't be. The top of [custom.py](tools/pc_maps/custom.py) says how to give a map a name, a picture and routes of your own. To play one with others, copy both the map and its files in `custom_maps\converted` from one PC to the rest, as a map made ready on each may differ.

Use only maps you may use, and don't pass on what is made from them.

### HD Textures (optional)
A pack of sharper textures, made out of your own game files with [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN/releases) (the `ncnn-vulkan` download for Windows, unpacked to a folder). It needs a graphics card with Vulkan, about 2 GB of space and some patience:
```
python tools/hd_textures/make_pack.py --esrgan "C:\path\to\realesrgan"
```
It goes into `resources\textures\hd`. `--maps resources/maps` adds the PC maps' textures.

### Muzzle Flashes (optional)
The game's own muzzle flashes, eight times as large and with finer flames, made out of your own game files in `assets`:
```
python tools/hd_textures/flashes.py
```
They go into `resources\textures\flashes`.

### FAMAS and Dossier Pictures (optional)
The FAMAS one can carry is made out of the game's mounted one, and so are the dossier's pictures of the added weapons. Make the PC content first if you want it, so that its guns get their pictures too:
```
python tools/famas/make_famas.py
python tools/famas/make_hands.py
python tools/dossier/make_pictures.py
```
All write to `resources\xray`. `make_hands.py` is for the FAMAS in Phoenix Fire.

### Menu Font (optional)
The game's letters are small pictures of the ITC Conduit typeface, and enlarging them only goes so far. With a font file in `resources\fonts`, Sharp Text And HUD draws them from it. ITC Conduit is sold by its foundry and can't be included; its regular weight, as `conduit-itc-regular.otf`, gives the game's own look. Any other `.otf` or `.ttf` works too, each letter fitted to the space of the game's. Without a font the game's letters are enlarged.

### Icon (optional)
The window and the taskbar show the game's own icon, read from your copy as it starts. `nightfire.exe` itself has a plain 007 in gold on black, as nothing of the game is included, until the setup's Xbox extras give it the game's icon. To use one of your own instead, put it in `resources` as `icon.ico`: the game's window shows it, and if it is there as you build, `nightfire.exe` gets it too. `python tools/exe_icon/make_icon.py picture.png resources/icon.ico` makes one from a picture on a white background.

## Credits
- **[TGP482](https://github.com/TGP482)** made the [original port](https://github.com/TGP482/007Nightfire-XBERecomp) this is a fork of, and the [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp) tool under it, with **[Joshhhuaaa](https://github.com/Joshhhuaaa)**. The renderers, the settings overlay, widescreen, mouse and keyboard, controller support, MSAA, SMAA, HDR and much else are theirs. The Sponsor button on this page goes to them.
- **[007 Nightfire Remastered](https://github.com/papand7/007-Nightfire-Remastered)** by **papand7** and **Harry** (MIT) is where Sharp Movies, Sharp Text And HUD, Modern Button Pictures, Water and Snow Effects, Photo Mode, Ragdolls, Feet On Slopes And Steps, Tighter Movement, Improved Explosions, 3D Sound, the network play that LAN And Online is built on and 19 of the achievements come from.
- **[NightFire Xbox - PC Version](https://github.com/Dokken1337/NightfireXboxPCVersion)** by **[Dokken1337](https://github.com/Dokken1337)** inspired the weapon wheel.
- **[game-icons.net](https://game-icons.net)**: the weapon wheel's icons, by **Skoll**, **Delapouite** and **Lorc** (CC BY 3.0).
- **[M9 Bayonet Knife](https://sketchfab.com/3d-models/m9-bayonet-knife-eb61a59f65e449d2a2eabbaef76a4a43)** by **[Michael Karel](https://sketchfab.com/michaelkarel)** (CC BY 4.0): the knife's model.
- **[Salamander Grand Piano](https://tonejs.github.io/audio/salamander/)** by **Alexander Holm** (CC BY 3.0): the library piano's notes.
- **[Pixabay](https://pixabay.com/)**: the Hit Sound and the knife's sounds (Pixabay Content License).
- **[Kokoro-82M](https://huggingface.co/hexgrad/Kokoro-82M)** by **hexgrad** (Apache 2.0): the voice of Bomb Defusal's announcer.
- **[AMD FidelityFX](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK)**: FSR 3 (MIT).
- **[Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN)** enlarges the textures of the optional HD pack. The release download includes it for the setup.

The licences are in [THIRD_PARTY.md](THIRD_PARTY.md). This project's own code is under the [MIT License](LICENSE), as the original port's is.

007: Nightfire, its characters and its art belong to their owners. This is an unofficial fan project, not connected with or endorsed by them.

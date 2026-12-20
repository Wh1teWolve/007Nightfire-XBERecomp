# 007: Nightfire - XBE Recomp
The ultimate way to play 007: Nightfire: the original Xbox version running natively on your PC, with checkpoints, local, LAN and online multiplayer, updated visuals, new multiplayer options, and optional maps, guns and characters from the PC version of the game.

![The Nightshift level at a high resolution, with HD textures](docs/screenshots/mission.jpg)

This is a fork of [TGP482's 007: Nightfire - XBE Recomp](https://github.com/TGP482/007Nightfire-XBERecomp), the original port, which was created using the [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp) tool. It adds gameplay, graphics and menu features, many of them from [007 Nightfire Remastered](https://github.com/papand7/007-Nightfire-Remastered) by papand7 and Harry. See [Credits](#credits).

> [!NOTE]
> This project does not include any game assets. You must provide the files from your own legally acquired copy of the Xbox version to install or build. The maps, guns and characters of the PC version are optional, and are made from your own copy of that version too: see [PC Content](#pc-content-optional).

## What This Fork Adds
Running the Xbox game on a PC at all, with its renderers, widescreen, mouse and keyboard and controller support, is [TGP482's work](#credits). On top of it, this fork adds the following. Everything is described under [Features](#features). What changed in each release is in the [changelog](CHANGELOG.md).

> [!IMPORTANT]
> What is marked **`Needs PC files`** uses content from the PC version of the game, which you convert from your own copy: see [PC Content](#pc-content-optional). Everything else needs only the Xbox version, and without the PC files the game runs the same, just without those extras.

### Single player
- **[Checkpoints](#general)**: go back to the last one, or start from any part of a mission, from the pause menu.
- **[Checkpoints in Deep Descent](#general)**: the submarine mission starts you again at the beginning of the stage you died in, not of the whole mission: pick LAST CHECKPOINT on the failure screen or in the pause menu.
- **Quick saves**: <kbd>F4</kbd> saves and <kbd>F5</kbd> loads, anywhere in a mission, on foot and driving.
- **[A new Dossier](#characters)**: each mission's records and your own best runs, and its rewards as foil cards that lean toward the mouse and catch the light.
- **53 achievements**, with a Bond moment to find in almost every mission, a photo mode and a list of every cheat.
- **Ways to play the driving missions**: the assisted or the manual Paris drive, an SUV or a bonus race in Enemies Vanquished, and modifiers such as super bullets and double speed for all of them.
- **The laser watch blinds enemies** for a moment when its beam hits their face.
- **Breath in the cold**, Bond's in cutscenes too.
- **Loading screens with the mission's objective and a hint**, as on the PS2 and GameCube.
- **A grand piano to play** in The Exchange's library: it plays a Bond tune when you use it.
- **Small things put right**: the laser watch shows its hands, which tell the mission's time, and a cutscene's closing fade goes all the way to black.

| Checkpoints | Achievements |
|---|---|
| ![The list of a mission's parts in the pause menu](docs/screenshots/checkpoints.jpg) | ![The achievements page](docs/screenshots/achievements.jpg) |

| The Dossier's rewards |
|---|
| ![The Dossier's Rewards page on four missions: the reward card in a gold frame beside the other rewards and their medals](docs/screenshots/dossier-rewards.jpg) |

### Scopes
Every scoped weapon now has a sight of its own, drawn at your screen's resolution. The SG 552 and the grenade and rocket launchers had none before. Scopes that zoom show how far, their glass catches the light around you, and a shot kicks the sight up.

![Six sights: the sniper rifle, the SG 552, the grenade launcher, the Sentinel, the AIMS-20 and the Phoenix Samurai](docs/screenshots/scopes.jpg)

### Hacking the Phoenix building
The computers, keypads and gadgets have sharp, moving screens in the original's colours. The Q-Worm takes a computer over before your eyes, the Decryptor finds the lock's real code digit by digit, and codes are put in on a new keypad.

![A computer taken over by the Q-Worm, in four steps](docs/screenshots/q-worm.jpg)

![The Decryptor with a door's code](docs/screenshots/decryptor.jpg)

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
- **Guns that reflect**: the gold PPK, the gold P99 and the Golden Gun are polished metal that mirrors what is around them, with their ridges and engraving, and the steel of the other guns does so faintly.
- **Windows, cars and scopes** mirror their surroundings too.
- **Heat haze, better night vision and infrared, and sharper muzzle flashes.**
- **New views** from guided missiles, the small remote helicopters and tanks, and the Phoenix Ronin.
- **Fewer pauses**: what the graphics card needs is kept between starts, so shots, blood and new places no longer stop the picture the second time round.
- **Water, bloom, contact shadows and bumpy surfaces**. Every effect has its own switch.
- **[HD textures](#hd-textures-optional)**: an optional pack you make from your own game files.

| Footprints in the snow | Snowfall |
|---|---|
| ![A trail of footprints in the snow](docs/screenshots/snow-footprints.jpg) | ![Guards outside the castle as it snows](docs/screenshots/snow.jpg) |
| **The castle's marble floor** | **Gold PPK, gold P99 and Golden Gun** |
| ![A painting mirrored in a marble floor](docs/screenshots/castle-marble.jpg) | ![The three golden guns in the Casino](docs/screenshots/gold-guns.jpg) |

### Ammo counter
The rounds of each weapon drawn sharp, in the original's colours or in one pale gold, and a slimmer bar for the laser and the Phoenix Samurai. Missions and matches have a setting each, and the original stays a choice.

![The modern rounds, the flat ones and the laser's bar](docs/screenshots/ammo-counter.jpg)

### Crosshair and radar
Both are yours to set up, along with the health bars and name colours, under HUD in the game's settings. The edge of the screen also shows which side a hit came from.
- **Crosshair**: cross, dot, ring, cross and dot, or the new cross without its top arm, in nine colours, at any size and line width, with an optional outline.
- **Multiplayer radar**: the original or two modern styles, in five colours and up to 150% in size, with white or red dots.

![The HUD options in the pause menu](docs/screenshots/hud-options.jpg)

| Crosshairs by width | Radar styles: Modern 1, Modern 2, Original |
|---|---|
| ![A cross and a ring in five widths](docs/screenshots/crosshairs.jpg) | ![The three radar styles in red](docs/screenshots/radar-styles.jpg) |

### Multiplayer
- **Gun Game**: a new mode. Every kill gets you the next weapon, from the P99 to the Golden Gun.
- **Infection and One in the Chamber**: two more modes. In Infection the infected, with only a knife, turn whoever they kill; in One in the Chamber everyone has a Golden Gun with one bullet, and a kill gives it back. Players who are out watch the others.
- **A knife** for multiplayer that kills with one cut and lunges at an enemy a few steps ahead.
- **Sixteen in a match**: up to eight people and eight computer players over LAN or online, or up to four people and eight computer players on one PC.
- **Split screen** with more to set up: your own six weapons for a match, changes to any weapon set, a choice of [radar](#crosshair-and-radar), and name colours for friends and enemies.
- **Computer players set up at once**: their number, difficulty, teams and characters on one page.
- **[LAN and online](#general)** for up to eight PCs, with a list of the games to join. A game is open to everyone online, to friends with its eight-letter code, or to your own network. With a code the PCs connect directly where they can, so the players can learn each other's IP address; OBFUSCATE MY IP hides yours, and adds lag.
- **A lobby like the original's**, with portraits, team boxes and signal bars. The host can kick a player, move one to the other team or remove a computer player, and anyone can mute a player's chat.
- **Match music**: the map's own, a random song, or one you choose, the game's or your own from a `custom_music` folder.
- **A scoreboard** on <kbd>Caps Lock</kbd>, new match results with your own accuracy, favourite weapon and longest kill streak, and text chat with <kbd>Y</kbd> and <kbd>T</kbd>.
- **A FAMAS to carry**, made from your own Xbox game files.
- **[Twelve maps from the PC version](#from-the-pc-version)** (**`Needs PC files`**): Casino, Fort Knox Grounds, Romania and more, added to the map list with computer players.
- **[Counter-Strike map support](#counter-strike-and-custom-maps-optional)** (**`Needs PC files`**): put a `.bsp` map from Counter-Strike: Source, CS:GO, 1.6 or Condition Zero in a folder and play it here. Weapons, computer players and the menu picture are added by themselves. No Counter-Strike maps are included.

> [!WARNING]
> LAN and online play are untested. They are included for you to try, but expect problems. Everyone needs 1.6 or later, which do not find or join games of earlier versions.

| Scoreboard | Split screen | LAN and online |
|---|---|---|
| ![The scoreboard with eight people and eight computer players](docs/screenshots/scoreboard.jpg) | ![Two players in split screen on Fort Knox Grounds](docs/screenshots/split-screen.jpg) | ![The LAN and online page, with made-up games](docs/screenshots/lan-and-online.jpg) |

![The AI Bots page](docs/screenshots/ai-bots.jpg)

### From the PC version
**`Needs PC files`** for everything in this section. The [first start's setup](#installation) makes it from your own copy of the PC version; none of it is included.
- **Twelve new multiplayer maps**, with working doors, lifts and computer players.
- **New weapons**: the P90, the silenced MAC-10 and the minigun, in their own weapon set and in your custom one.
- **The PC version's characters**, Q and Zoe among them.
- **The PC version's P99**, in place of the Xbox's if you like it better.
- **The x-ray view**, a feature of the PC version that the Xbox version left out, brought back as a third mode of the glasses.

| Casino | Fort Knox Grounds |
|---|---|
| ![The Casino map](docs/screenshots/pc-map-casino.jpg) | ![The Fort Knox Grounds map](docs/screenshots/pc-map-fort-knox.jpg) |
| **Japanese Estate** | **Romania** |
| ![The Japanese Estate map](docs/screenshots/pc-map-japanese-estate.jpg) | ![The Romania map](docs/screenshots/pc-map-romania.jpg) |
| **The x-ray view** | **A custom weapon set with the P90** |
| ![Guards seen through the x-ray glasses](docs/screenshots/x-ray.jpg) | ![The Custom Weapons page](docs/screenshots/custom-weapons.jpg) |

## Installation
1. Download [007Nightfire-XBERecomp.zip](https://github.com/Wh1teWolve/007Nightfire-XBERecomp/releases/latest/download/007Nightfire-XBERecomp.zip) and extract all of it to a folder of its own. Nothing needs to be installed.
2. Run `nightfire.exe`. The program is not signed, so Windows may ask before it starts it: choose More info, then Run anyway.
3. The first start asks where your Xbox version is, as a disc image or a folder with its files, whether you have the PC version too, and what to make from them. The USA and Europe releases are supported. You can also place the Xbox files in the `assets` folder yourself.
4. It then compiles the game's code for your PC and makes what you ticked. That only happens once. With everything ticked that is 40 minutes on a fast PC and a few hours on a slow one, mostly for the PC maps and the HD textures: Play Now leaves the rest for the next start.

What can be ticked, all of it made on your PC out of your own games:

| | Needs | Takes about |
| --- | --- | --- |
| The FAMAS, sharper muzzle flashes, the dossier's pictures, the weapon wheel's icons and the game's icon on `nightfire.exe` | the Xbox version | 2 to 5 minutes |
| The PC version's characters, guns, sounds and P99 | the PC version | 1 to 5 minutes |
| The PC version's twelve multiplayer maps | the PC version | 15 minutes to an hour |
| HD textures | a graphics card with Vulkan, 2 GB of space | 20 minutes to 3 hours |

When it is done you can let it delete the compiler files, about 300 MB, which are not needed to play. `setup.bat` asks again, for what you left out or if something went wrong. `logs\setup.log` says what did.

- Updates install themselves from 1.6 on: when a newer version is out, the game offers **Update now**, **Later** or **Skip this version** as it starts (mouse, keyboard or controller), and **See what's new** opens the release's page. Update now downloads the release from GitHub, checks it against the size and SHA-256 the release lists, puts it in place of the old files and starts the game again, which then compiles its code and makes what the new version changed in the setup's extras. Your saves, settings, achievements, custom maps and music, fonts, piano.txt and what the setup made stay as they are. If anything goes wrong, the old files are put back. From 1.5 or earlier, extract the new zip over the old folder once.
- All versions are on the [Releases page](https://github.com/Wh1teWolve/007Nightfire-XBERecomp/releases). The original port has [releases of its own](https://github.com/TGP482/007Nightfire-XBERecomp/releases), without this fork's features.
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
- **Sharp Movies** - Always on: enlarges the FMVs with a sharper filter than the original's soft stretch.
- **Sharp Text And HUD** - Always on: draws the letters of the menus, the HUD and the driving missions anew, and enlarges the rest of the HUD with smooth, sharp edges, the dancer of the pause menus on foot and driving too. With the HD texture pack the frame of those menus is sharp as well. The magazines' rounds and the menus' other pictures stay the game's own. With ITC Conduit's own file, which is sold and doesn't come with the game, as `fonts\conduit-itc-regular.otf` beside the exe, the letters are drawn from it. The health meters keep the game's own pictures, with their circles drawn anew.
- **End of mission screen** - The game's own page, now coming on in turn: the medal settles into place with a glint of light across it, and the score counts up.
- **Modern Button Pictures** - Shows the buttons of today's Xbox controllers in prompts and menus: LB and RB for White and Black, Menu and View for Start and Back.
- **Keyboard and Mouse Pictures** - Prompts and menus show the keys and mouse buttons themselves while you play with them, and the controller's buttons while you play with one, on foot and driving.
- **Colour Blind Mode** - Adjusts the colours for Protanopia, Deuteranopia or Tritanopia.

### Graphics
- **Renderer** - Choose between DirectX 12, DirectX 11 and Vulkan, which can be switched while the game is running.
- **HD Textures** - Draws the sharper textures in the `textures\hd` folder in [resources](resources/README.md), where an HD texture pack goes. TOGGLE HD TEXTURES in the key bindings switches it as you play.
- **Sharp Muzzle Flashes** - Draws the muzzle flashes in the `textures\flashes` folder in `resources`, the game's own with finer flames. [A script](#muzzle-flashes-optional) makes them.
- **Ambient Occlusion** - Adds screen space ambient occlusion, creating soft contact shadows where surfaces meet. Choose between SSAO and GTAO.
- **Multisample Antialiasing (MSAA)** - Enables 2x, 4x or 8x MSAA to smooth jagged edges while preserving a sharp image, or Temporal Antialiasing (TAA).
- **Contact Shadows** - Adds small shadows right under and beside people, bodies, dropped weapons and other loose things. Walls and the rest of the level cast none.
- **Shot and Explosion Lights** - Muzzle flashes and explosions light up the walls and floor around them, on foot.
- **Dynamic Vehicle Lighting** - In the driving missions, explosions, missiles and gunfire light the snow and road smoothly around them, where the original lit only the corners of each large piece of ground. In Alpine Escape the headlights of your snowmobile and of those chasing you throw real beams.
- **Bloom** - Bright lights, flashes and skies glow softly. The HUD is left alone.
- **Surface Effects** - One setting for all of these. On by default. On a slow graphics card set Surface Quality lower first, then turn this off, then the three above it.
  - **Water Effects** - Waves, reflections, depth, glints and foam on water, on foot: the missions' water, the pool of Phoenix Base and the water round Sub Pen's submarines.
  - **Floor Reflections** - Marble, polished floors and metal walls and fittings mirror the room, and so does wet ground in the rain, on foot. Metal floors, steps and gratings stay dull.
  - **Snow Effects** - More flakes where it snows, footprints that stay for ten minutes (`footprint_seconds` in settings.toml), and snow that sparkles, on foot.
  - **Bumpy Surfaces** - Stone, metal, ground and snow are lit as if their textures were raised, on foot.
  - **Surface Quality** - High by default. Medium and Low draw all four with less work: coarser reflections, fewer and nearer snowflakes, and simpler waves, foam and grain. Low is for graphics built into the processor, and what a PC with Intel's starts with.
- **Reflections** - One setting for all of these. On by default.
  - **Reflective Gold Guns** - The gold PPK, the gold P99 and the Golden Gun are polished metal that mirrors the scene, in your hand and on others.
  - **Reflective Steel Guns** - The metal of the ordinary guns, PC guns included, faintly mirrors the scene. Grips, wood and plastic, such as all of the P90 and the AIMS-20, stay as they were.
  - **Shiny Cars and Glass** - In the driving missions, paint, chrome and windows mirror a little more of the road and the sky than in the original. The frozen river and lake of Enemies Vanquished mirror the mountains, the trees and the cars, in place of a picture that slid over the ice.
  - **Glass Reflections** - The windows and glass walls of the levels, PC maps included, faintly mirror the room, more as you look along them.
- **Scopes** - On by default. The scopes on the guns have glass that mirrors what is around you, and a zoomed sniper scope catches gleams near its edge, on the side the map's lamps or sky light it from, which go round the glass as you turn. The Micro-Camera's new view goes with them: the PC version's black frame, a sharper ring, a compass, and scales for tilt and range beside the original marks. Off brings back the Xbox's frame and view.
- **Heat Haze, Goggles and Space** - One setting for all of these. On by default.
  - **Heat Haze** - The air shimmers over explosions, on foot and in the driving missions, and over a gun's barrel after a long burst.
  - **Better Goggles** - Night vision and infrared get a lens edge with a gleam, fine grain and a glow round bright lights, and turn themselves down in daylight. Their battery is drawn in the Micro-Camera's style; it lasts 45 seconds in night vision and infrared, against 30 in the original, and fills up again under x-ray or with the glasses off.
  - **Equinox in Space** - The last mission has a sharp star field with a faint Milky Way, a round sun without the black square, northern lights round the Earth's poles and softer lens flares. You see it through the visor of your spacesuit, whose clear glass bends and mirrors the view a little at the edges of the screen, under the soft shade of the helmet in its top corners, with the suit's own readouts: a compass, its seal, oxygen and power, your speed and the time. The seal is your health; oxygen and power are only for show. In multiplayer, whoever plays as Bond Spacesuit sees through the same glass, without the readouts.
- **Gadget Screens and Terminals** - One setting for both of these. On by default.
  - **Animated Gadget Screens** - The screens of Bond's phone and of the Decryptor move, with gold lines on black as the modern radar has. The phone switches on as it opens, looks for grapple points and closes in on one in view; the Decryptor's iris opens on the code it is after, whose digits are found one by one while you use it. Both show your PC's time.
  - **Modern Terminals** - In the Phoenix building, the computers, the security keypads and the last terminal with the Nightfire data have sharp moving screens in the original's colours, and a keypad's code is put in on a new panel. A computer that takes the Q-Worm is hacked before your eyes: lines of code run over it until Q's sign is up and the locks open. The space station's screens in the last mission's opening are drawn anew too.
  - **Match Map Screens** - The computers of the multiplayer maps are redrawn sharp: Industrial Espionage's show a data drive being downloaded, and a breach while the other side carries off that base's blueprint; Phoenix Base's get the station's screens; Sub Pen's show a sonar and a submarine's berth in Russian, in each base's colours.
- **Industrial Espionage Data Drive** - The flat blueprint you carry off is a gold data drive in the shape of its icon, with pins along its edge and glowing light strips. It turns, rises and falls where it lies, with a soft pulsing glow, as the console's disc did.
- **Subpixel Morphological Antialiasing (SMAA)** - Enables SMAA to smooth jagged edges across the whole frame with a softer image. SMAA also smooths alpha-tested edges such as fences and foliage, and can be combined with MSAA.
- **Anisotropic Filtering** - Forces the selected anisotropic filtering level on all textures.

### HUD
- **Crosshair Type** - Cross (the original), dot, ring, cross and dot, or cross without top: the cross with no upper arm, so nothing covers what you aim at.
- **Crosshair Colour** - Red (the original), green, cyan, blue, yellow, orange, pink, white or black. In multiplayer games with teams it is the player's team's colour instead.
- **Crosshair Size** - From 50% to 300% of the original. The crosshair settings apply on foot, in multiplayer, and in Alpine Escape, where Bond shoots while another drives. The sights of the vehicles themselves keep their own look.
- **Crosshair Width** - How thick the lines are, from 1 to 12 pixels whatever the size, or Automatic, which follows the size. 2 by default. The dot has no lines, so it follows the size alone.
- **Crosshair Outline** - A line one pixel wide around the crosshair, so that it stands out on any background: off (the default), black, white, red, green, cyan, blue, yellow, orange or pink.
- **Damage Direction Marker** - The edge of the screen fades red on the side a hit came from, the corners included, and the red goes round as you turn. Off, or for a fall, the game's own red edges show. On by default.
- **Single Player Health Bar** - The wheel (the original), the line that multiplayer uses, with its original art read from your game files, or Modern: armour over health, each in four pieces. It is for the missions on foot.
- **Multiplayer Health Bar** - The line (the original) or Modern.
- **Micro-Camera Frame** - Xbox or PC. PC frames the view through the lighter's camera as the PC version does, in black with a wide opening whose corners are cut. It needs no PC files.
- **Single Player Ammo Counter** - Modern draws the rounds of each weapon sharp, with the original's colours and glints, and the bar of the laser and the Phoenix Samurai slimmer with a thin ruler beside it. Flat draws the same shapes in one pale gold. Original keeps the game's own.
- **Multiplayer Ammo Counter** - Text Only is the original. Modern and Flat add the same rounds and bar over the number in matches.
- **Modern Results and Notices** - One setting for the modern match results, pickup notices and subtitles. Off brings back the original's. On by default.
- **Vehicle HUD** - One setting for all of these. On by default.
  - **Vehicle Speed** - The driving missions show your speed beside the health ring, in km/h in the cars and in knots in the submarine.
  - **Car Radar** - The driving missions' files have pictures of a radar the game never shows. Cars get one in the gold style of the modern multiplayer radar, with enemies in red and the objective in green.
  - **Submarine And Torpedo Readouts** - The submarine's depth on a scale that follows the curve of its aiming ring, and in the remote torpedo's camera an aiming mark, a compass, the dive's angle, the speed, the depth and the range left.
  - **Vehicle Weapon Icons** - A small picture of the chosen weapon beside its name in the driving missions.
  - **Vehicle Ammo Counter** - The missiles and torpedoes of the car, the submarine and the armoured jeep in two racks, and the machine gun's belt, above the weapon's name.
  - **Armoured Jeep Compass** - Island Infiltration's armoured jeep has a compass.
- **Multiplayer Name Colours** - Team (the original) gives the names over players their team's colour. Friend or Enemy makes enemies Phoenix red and the players on your side MI6 blue, on the radar too; without teams everyone else is an enemy. Friend or Enemy by default. The names stand over the players' heads and get smaller with distance.
- **Multiplayer Radar Style** - Original, Modern 1 or Modern 2. The last two are see-through with a beam ahead and round dots for the players: Modern 1 has a thin rim and two circles, Modern 2 a rim in four parts over a dial of ticks. Modern 1 by default.
- **Multiplayer Radar Colour** - Red (the original), green, blue, black or gold (the default), for either style.
- **Radar Match Setting** - RADAR on the Game Rules page turns the radar on or off for everyone in a match, split screen or LAN, in place of the choice in each codename.
- **Weapon Auto Switch** - Whether a better weapon is drawn as you pick it up. Off by default in both: missions have it under Gameplay in the options, and a match has WEAPON AUTO SWITCH on the Game Rules page, for everyone in it, in place of the choice in each codename.
- **Multiplayer Radar Size** - From 100% (the original) to 150% in steps of 5%, for every radar. 130% by default.
- **Multiplayer Radar Dots** - White (the original) or red (the default) for the other players in matches without teams. With teams they keep the team or the friend and enemy colours.
- **Match Clock And Mode Icons** - The time left in a match is drawn in sharp letters in the ammo's colour, and the icons of Protection, Demolition, Capture the Flag, Assassination, Uplink and GoldenEye Strike are drawn anew, sharp at any size.
- **Multiplayer Radar Side** - Right (the original) or left. On the left the score and the kill feed go to the right.
- Matches have a kill feed under the score: who killed whom with the weapon's icon, and what is done for the mode, such as a flag taken, captured or returned, a blueprint delivered or an uplink taken. Each line fades after a few seconds, in each view of split screen and in LAN and online matches.
- The winter sniper rifle, the crossbow, the scoped SG552 and the grenade and rocket launchers each have a scope view of their own. The last three had none: aiming with them now keeps the sight in the middle, and the rocket launchers zoom in.
- Every scope that zooms in and out shows how far: a row of dots along its edge lights up toward the most the gun can do, with the zoom beside it, such as 3.2X, and MAX at the end.
- The AIMS-20 has a scope in the style of the original's red sight: its light disc with the dark ring and cross, drawn sharp, with a broken ring, brackets and scales round it. Outside the circle the scene shows through a dark red.
- The Phoenix Samurai's sight keeps its two long lines and open cross, drawn sharp, with a compass on the upper line, the zoom, and how hot the laser is on the lower one.
- The last mission's panel of the station's missiles is drawn at the screen's own resolution, with bright edges on a dark ground, so it reads before the white station too.
- The view from a guided missile keeps the original's red picture, static, glowing ring and lines, redrawn at the screen's own resolution, with its speed, height, heading and remaining range set between and under those lines, and the seconds left before it breaks up.
- The views from the small helicopters and tanks driven by remote are drawn anew: a light tint in place of the strong blue, a thin sight, and a compass, speed and height scales, coordinates and the distance to you, all moving as the vehicle does. The Phoenix Ronin's has the same, with its band and eight-sided sight drawn sharp, and shows how far it is turned and raised, its rounds and what it can still take.
- The loading screens, on foot and driving, show the mission's objective and a hint, as the PS2 and GameCube versions do, and those of matches a multiplayer hint. The texts are the Xbox version's own, which it picked but never showed. LOADING and its dots sit in the same place on all of them.
- The crosshair, the mark on grapple points and the sniper scopes, the opening mission's among them, are drawn at the screen's own resolution instead of being stretched from the Xbox's, so their lines stay sharp, and the whole picture is rendered at the full width of a widescreen display.

### Scoreboard, Chat and Notices
- **Scoreboard** - Hold <kbd>Caps Lock</kbd> (rebindable) in a match to see everyone with their portraits, what the mode counts, who carries what and how each side stands, the teams side by side. You can keep moving.
- **Match results** in the same look, with everyone in them.
- **Text Chat** - In LAN and online matches <kbd>Y</kbd> writes to everyone and <kbd>T</kbd> to your team; both can be rebound. The setting is On, Team Only or Off. Names in the chat take their team's colour, or gold without teams.
- **Match Music** - MATCH MUSIC on the Game Rules page: the map's own music (the original; the PC and custom maps get a random piece), a random song each match, or one you pick from a list. The list has the game's own pieces and the songs in the `custom_music` folder beside the exe, which the game makes: mp3, wav, wma, m4a, aac or flac. They follow MUSIC VOLUME.
- **Lobby** - The LAN and online lobby looks like the original's: framed portraits and large names, one box for everyone in a free-for-all, MI6 and Phoenix boxes with their logos for teams, the chat in its own box, and signal bars for each player's connection. Right-click a player (X on a controller) for what you can do: the host can kick a player, move one to the other team or remove a computer player, and anyone can mute a player's chat. Friendly Fire, Location Damage, Team ID, Radar and Weapon Auto Switch are on the Game Rules page, and Player Mods is now Weapons and Loadout.
- **Pickup notices and subtitles** - What you pick up shows a line each, and subtitles have a soft backing, in three sizes.
- The Modern Results and Notices setting above turns the modern results, notices and subtitles on and off.

### Effects
- **Faster Deaths** - A character's fall starts on the frame they die, without the original's delay. It has no setting.
- **Impact Effects** - Bullets kick up dust and smoke in the surface's colour on every solid material, where most of them only flashed.
- **Impact Size** - Sizes the dust and smoke at a bullet's hit, from 100% (the original) to 400%.
- **Water Splashes** - Bullets that hit water throw up drops and a little mist, and rings spread over the surface and bend the water under them. A grenade or an explosion in the water, at its surface or under it, is an underwater blast: no fire, smoke or scorch, only a dull boom and a tall column of white water with a crown round its foot, drops falling back and rings of foam. It hurts as much as ever. On every map with water, the PC maps' too.
- **Snow Spray** - Shots into snow throw a spray of white flakes that fall back and fade. It needs Improved Explosions.
- **Improved Explosions** - Explosions throw fireballs, rising smoke, sparks and debris that bounce off the floor and walls, in place of the game's flat fire and smoke sprites; rockets' trails and burning characters get the new smoke and flames too. A blast near the floor blows a ring of dust along it and, on foot, leaves a scorch mark that fades after a minute. Each split-screen view draws them in its own camera, and they show on every PC of a LAN or online match. In the driving missions the cars' and missiles' explosions throw them too and light up what is round them for a moment; the game's own scorch marks stay. Off by default.
- **Explosion Shake** - The view shakes very slightly for half a second when an explosion goes off near you, on foot and driving; more the nearer and bigger it is, never enough to throw your aim. On by default.
- **Ragdolls** - A character who dies goes limp once the death animation has played, and settles on steps, railings and against walls. Bodies move when they are shot or walked into. Explosions throw them. The bodies of multiplayer players keep the animations.
- **Blood** - A bullet's hit on a character sprays blood, splashes the floor and walls and stains the character where it went in and out. The oldest splashes fade as new ones land. In multiplayer players bleed too, and a body and its blood stay until the same player or bot dies again. Turning it off also removes the blood already there. Off by default.
- **Hit Sound** - Plays a short tick when your shot hits a character. Place a `hitmarker.wav` in `resources` to replace it.

### Characters
- **Character Models** - **`Needs PC files`** Xbox or PC. PC draws the PC version's characters, with their heads and clothes, where `resources\xray` has them.
- **Feet On Slopes And Steps** - Characters bend their legs so that both feet rest on the ground under them.
- **PC Maps** - **`Needs PC files`** twelve multiplayer maps of the PC version, with working doors, lifts and ladders and routes for the computer players, after the Xbox's own in the map list, where `resources\maps` has them.
- **Q and Zoe** - **`Needs PC files`** two of the PC version's multiplayer characters, after the Xbox's own in the player and bot lists, where `resources\xray` has them.
- **PC Weapons** - **`Needs PC files`** one more weapon set for multiplayer: the PC version's P90, silenced MAC-10 (its files call it an MP9) and minigun, with their own sounds, beside the P99 and the sniper rifle, where `resources\xray` has them. In the missions the P90 lies in The Nightshift, Chain Reaction, Phoenix Fire and Countdown, where some of Drake's guards carry it. The silenced MAC-10 is in Double Cross, with some of the guards and by a sniper rifle, and the minigun lies in Countdown's last part.
- **Custom weapon set** - pick a multiplayer match's six weapons yourself, from all of the console's and, with the PC files, the PC guns: choose Custom on the Weapons and Loadout page (once Player Mods) and press E (X on a controller). The choice is kept.
- **Edit any weapon set** - choose a set on the Weapons and Loadout page and press E (X on a controller) to see its weapons and change them. Every set keeps its own changes until the game closes, and R (Y) restores the original.
- **Eight Computer Players** - A multiplayer match takes up to eight computer players instead of six, next to the one to four people who share the PC. The number starts at three as before.
- **AI Bots page** - the computer players on one page: how many, the difficulty for all of them (Default, which keeps each one's own, Easy, Hard or Mixed), the teams, and a shuffle of the characters. Each can still be set up by itself.
- **Gun Game** - one more multiplayer mode, below Team Arena in the list: everyone goes through the same seventeen weapons in the same order, bare hands and grenades among them, from the Walther P99 to the Golden Gun. Every kill gets you the next weapon, killing yourself takes you back one, and the first to get a kill with the Golden Gun wins. Computer players and network matches take part; computer players keep the P99 for the kill with bare hands. With the PC version's files its P90, FAMAS and minigun come on top.
- **Infection** - a multiplayer mode: half the players start infected with only the knife, the survivors with a SPAS-12, a P99 and the knife. Whoever an infected player kills joins the infected. The survivors win the round if any of them hold out until the time is up, 5 minutes by default. The map's vehicles are off.
- **One in the Chamber** - a multiplayer mode: everyone has a Golden Gun with one bullet and the knife. Each kill gives a bullet back and the gun stays in hand; out of bullets, the knife is drawn. The map's vehicles are off.
- **Spectating** - in Infection and One in the Chamber a player who is out watches the others, with their health and a radar centred on them. A and D, or the left stick, switch between them.
- **Counter-Strike Maps** - **`Needs PC files`** put a `.bsp` map from Counter-Strike: Source, CS:GO, Counter-Strike 1.6 or Condition Zero in a `custom_maps` folder beside the exe. The game makes it ready in the background and adds it at the end of the map list, with places to start, weapons, armour, routes for the computer players and a menu picture. Each side starts in its own base, and flags, targets and the other things the modes are played with go to the bases, the bomb sites and the places between. The sky is one of Nightfire's, and what is stuck on the walls as a decal is left out. CS2 maps don't work, as they are no `.bsp` files, and network matches leave these maps out. [How to add them](#counter-strike-and-custom-maps-optional). No maps are included: use only maps you may use, and keep what is made from them to yourself.
- **Custom Nightfire Maps** - **`Needs PC files`** maps that players have made for the PC version of Nightfire go in the same `custom_maps` folder and work the same way. The twelve maps of the PC version itself don't need it: see PC Maps above.
- **Match Stats** - Below a match's results: your own accuracy, favourite weapon and longest kill streak.
- **Cold Breath** - Breath shows in the cold: Bond's in cutscenes, and everyone's in matches on the snowy maps.
- **FAMAS** - The mounted FAMAS as a rifle to carry in multiplayer, fully automatic or in bursts of three, in the Custom set and any set you edit. One lies in the second part of Phoenix Fire too, where some of the guards carry it. [Two scripts](#famas-and-dossier-pictures-optional) make it from your Xbox files.
- **Real gun names** - Walther PPK, Desert Eagle, SPAS-12, Ruger MP9, XM-29 (the AIMS-20) and so on, in every language. The AT-600 Scorpion has a yellow band, which tells it from the AT-420 Sentinel.
- **Dossier** - Opened from the mission list, from the codename list (after Secret Unlocks) or with X from the achievements. Records shows each mission's high score, best medal, Bond Moves, upgrades and rewards, YOUR BEST from your own runs (best time, accuracy, enemies down, subdued, health left, times completed, deaths; for the driving missions crashes and damage taken), its achievements and goals. Rewards shows the mission's reward as a foil card in a gold frame that leans toward the mouse, catching the light, with the other rewards in round frames and their medals. The mission arrows take a click.
- **Dossier weapons** - The dossier also has pages for the second Desert Eagle, both the P99 and the PPK, and the added guns you have, and every gun on its weapons page is drawn side on from its own model.
- **P99 Model** - **`Needs PC files`** Xbox or PC. PC draws the PC version's P99, with its silencer, in place of the console's, with the same arms, animations and laser under the barrel, where `resources\xray` has it.
- **X-Ray View** - **`Needs PC files`** The PC version's x-ray view, missing from the Xbox version, is back after night vision and infrared as the glasses' third mode. Without the files the glasses keep the Xbox's two. Guards show see-through with a skeleton inside and their hidden guns, on black and white x-ray film; with Better Goggles it has the same lens edge and grain as the other modes.
- **Mission Models In Matches** - Bond in his combat gear, tux and space suit, Drake, Rook, Kiko, Dominique, the ninja, black ops and the elite commando are drawn with their detailed mission models in matches, and your own arms are the missions' arms, with the watch.
- **Every Character In Free-For-All** - The game let one player be of MI6 and offered everyone else Phoenix's characters only. Now everyone can pick any character.
- **Knife** - a combat knife for multiplayer, in the weapon list of Custom and of the weapon sets and in the weapon wheel: it takes the place of bare hands and kills with one cut. Strike at someone a few steps ahead and you lunge at them first, like Halo's energy sword, though never through a wall or over an edge. A player who carries it can't punch. Network matches have it.
- **Map Weapon Spawns** - turn off the weapons lying about a multiplayer map. Their ammo stays.
- **Loadouts** - up to five, each of two weapons (the second may be None), from all of the console's and the PC guns. Turn Loadouts on under Weapons and Loadout. There is one at first, the set's starting pistol alone, as is each one added; they last until the game closes. Enter (A) edits a loadout and Delete (Y) removes it. With Loadouts off, the page shows the starting weapon everyone spawns with. For 8 seconds after each spawn, B (Back on a controller; both rebindable as CHANGE LOADOUT in the settings) opens CHOOSE LOADOUT at the top left. Pick one with the arrows or 1 to 5 (the D-pad), and take it with Enter (A). Each split-screen player picks their own, computer players take one at random, and in LAN and online matches everyone has the host's loadouts. Modes with their own weapons, such as Gun Game, leave loadouts out, and Weapons and Loadout then only says the mode controls them.

### Weapon Wheel
- Hold **Tab** (rebindable as WEAPON WHEEL) and point the mouse at a weapon on the outer ring or a gadget on the inner ring, then let go to take it out. With more than eight weapons or six gadgets a ring shows only the icons, and the middle has the name. The game's own switching rules apply, so the wheel doesn't open where the game wouldn't let you switch. Inspired by the wheel in [Dokken1337's NightFire Xbox - PC Version](https://github.com/Dokken1337/NightfireXboxPCVersion). Icons from [game-icons.net](https://game-icons.net) (CC BY 3.0) by Skoll, Delapouite and Lorc; see [tools/wheel_icons](tools/wheel_icons).

### Textures
- **Texture Replacement** - Replaces the game's textures with your own `.dds` or `.png` images in the `textures\replacement` folder in [resources](resources/README.md). They go before HD Textures where both have one.
- **Texture Dumping** - Saves every texture the game uses into the `textures\dumps` folder in `resources` as you play.
- **Dump Format** - Choose between PNG or DDS, which keeps the original compression and mipmaps.
- **HD texture pack** - [tools/hd_textures](tools/hd_textures/make_pack.py) makes a pack for HD Textures out of your own copy of the game: the world, people and things on foot, driving and in the PC maps, four times as large through [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN). The pictures of the menus and the loading screens stay the game's own, all but the pause menus' frame, and so do the soft shadows and glows listed in [soft_pictures.inc](src/gpu/soft_pictures.inc), which enlarging would spoil; [prune.py](tools/hd_textures/prune.py) deletes copies of them from a pack made earlier. <kbd>F7</kbd> (rebindable) turns HD Textures on and off during play. Text and the HUD have their own setting, and blood and effects stay as they are.

### Input
- **Mouse and Keyboard** - Full keyboard and mouse support with raw input.
- **Controller** - Controller with SDL3 support, and with the game's own vibration on foot and driving, at the same length at any frame rate. VIBRATION turns it off and VIBRATION STRENGTH sets it from 10% to 200%.
- **Shift In Menus** - Shift no longer backs out of menu pages, so walking or crouching can't leave one by accident. Escape, Backspace and the right mouse button still do.
- **Clickable Keys** - Clicking a button in a menu page's key line does what its key does, on every page. The codename, character and handicap boxes take a click too.
- **Gyro Aiming** - Adds gyro aiming for controllers with motion sensors, such as the DualSense, DualShock 4 and Switch Pro Controller. Works together with the right stick.

### General
- **Skip Intros** - Skips the intro logos and the intro movie by itself. Off by default: they play, and any key, mouse click or controller button skips the one on screen. The title screen with the copyright text takes any of them at once, whatever this is set to.
- **Check For Updates** - As it starts, a release asks GitHub whether there is a newer one and offers to install it. Nothing about you is sent, and without internet the game simply starts. On by default; a game you built yourself does not look.
- **Pause On Focus Loss** - Pauses the game and its sound while the window is in the background or minimized.
- **Audio Output** - Choose between Automatic, which follows your speakers, Mono, 2.0 Stereo and 5.1 Surround. 5.1 Surround places sounds behind you on the rear speakers.
- **3D Sound** - Sounds are placed louder in the ear they are nearer, not only a little sooner, sound duller and a little quieter behind you, are muffled by a wall between you and them, and the room you stand in echoes: a long ring in a big hall, a short one in a corridor, almost none outside. Works with every Audio Output, 5.1 Surround included; in 5.1 an explosion's bass also goes to the subwoofer, on foot and driving. With more than one player on the screen, sounds are placed but not muffled and rooms do not echo. Off by default.
- **Checkpoints** - The pause menu's OPTIONS tab has a CHECKPOINTS page during a mission. LAST CHECKPOINT goes back to the start of the current part of the mission with the health, armour and weapons you had there, as the retry after dying does. The mission's parts are listed below it, and picking one starts the mission from that part with its starting loadout.
- **Laser Watch Blinds Enemies** - In missions, the laser watch's beam in someone's face blinds them for about two and a half seconds, five with the upgraded watch: they reel with their hands to their face and stop fighting, then recover. Shots hurt them as usual meanwhile. The beam reaches about four metres and has to come from in front of them. Civilians are blinded too, and blinding one fails the mission as harming one does. On by default.
- **Mission Pistol** - picks the pistol you start missions with, among those your codename has won: the PPK, the gold PPK, the P99 or the gold P99. By default it is the last upgrade, as in the original. It takes effect as the next level starts. Matches always have the plain pistols.
- **LAN And Online** - Untested between PCs so far, so expect problems. Multiplayer on up to eight PCs, from LAN AND ONLINE on the multiplayer screen, which otherwise starts a local match. One player hosts, picks the mode, map, rules and computer players as usual, and starts the match once the others are there; the others choose a team and character and wait. Each PC can bring split-screen players of its own, up to eight people in all, with up to eight computer players on top. Hits, kills, scores, the clock and the radar setting are shared, so Arena and Team Arena are the modes it is made for: flags and other objectives are each PC's own. The host chooses whether the match has the PC version's maps, characters and guns; a player without those files is told so and stays out. Everyone needs this version of the game.
  - **Online** - HOST A GAME for everyone online puts your game in the list that others see, for friends with a code gives an eight-letter code and copies it, ready to paste to them. They pick JOIN WITH A CODE, where a code they have copied is filled in already. No router settings are needed and no port is opened. Two PCs connect directly where they can, encrypted, which has the least lag; each then knows the other's IP address, so give your code only to people you trust. OBFUSCATE MY IP, off by default, sends everything through the room server instead, so that no player learns your address, and adds lag. Games hosted for everyone online always go through the server. Whoever has the code can join, so share it with people you trust. The room server this fork runs is on a free plan with a daily limit, shared by everyone, so online play may stop until the next day when it is used up. To use your own, set one up as [server/README.md](server/README.md) describes and put its address in `online_server` in `settings.toml` on every PC.
  - **On one network** - the others find the host's game in the list. Windows asks once to let the game through the firewall (UDP port 27788). Only PCs on your own network are answered. Where a game isn't found by itself, put the host's address in `lan_address` in `settings.toml`.
- **Achievements** - 53 achievements, each with a picture from the game's own menus. Y switches between the list and a grid of their pictures. 20 are for finishing missions, earning medals, playing on 00 Agent and finding Bond Moves; the other 33 are for a Bond moment in every mission but the last and for how you play, such as cutting the castle's searchlights, three enemies with one explosion or a picture in photo mode. Winning one shows its picture and plays one of the game's own stings. They have a screen of their own, under Achievements on the main menu and in the pause menu's OPTIONS tab, which also shows what each mission's medals unlock, and are kept in `achievements.toml` beside the exe.
- **Ways to play the driving missions** - picking a driving mission asks how to play it. Paris Prelude can be assisted, the guided version with automatic driving, scoping and slow motion that the game only gives a new codename once, or manual. Enemies Vanquished can be driven in the Aston Martin or an SUV, or be a bonus race, which has no weapon. Once Q's upgrade is won, the car's missiles can be fired two or four at a time. All five take modifiers: up to four times the armour, super bullets, double speed, speed trails and berserk. They count for the mission started and its retries only. These are the game's own button cheats, which still work in the pause menu on a controller.
- **Cheat list** - Secret Unlocks on the Codename page lists every code and what it unlocks while the keyboard and mouse play. They are grouped into missions, upgrades and multiplayer, with what is unlocked in gold; left and right change the group. Selecting a row enters the code. The first unlock asks first, as it skips the game's progression. A controller still opens the keypad; Y goes from one to the other.
- **Quick Save And Load** - <kbd>F4</kbd> saves anywhere in a mission, on foot or driving, and <kbd>F5</kbd> (both rebindable) goes back to that moment: place, health, ammunition, enemies and all. Both are in the pause menu's OPTIONS tab too. There is one save, kept in memory: it is gone when the game closes, and when it goes from a mission on foot to one at the wheel or back.
- **Deep Descent Checkpoints** - the submarine mission keeps a checkpoint at the start of each of its stages, so dying no longer means starting over: pick LAST CHECKPOINT on the failure screen, or in the pause menu's OPTIONS tab. They leave the quick save alone and, like it, last until the game closes.
- **Photo Mode** - <kbd>F9</kbd> (rebindable), or PHOTO MODE in the pause menu's OPTIONS tab, pauses a mission, takes the HUD away and frees the camera. Fly with the mouse and the move keys or with a controller, and change the field of view, the exposure, the look and whether Bond is in the picture. <kbd>F12</kbd>, or Y on a controller, takes it.
- **Screenshots** - <kbd>F12</kbd> (rebindable) saves the picture without the Settings overlay to the `Screenshots` folder beside the exe.

Sharp Movies, Sharp Text And HUD, Modern Button Pictures, Photo Mode, Ragdolls, Feet On Slopes And Steps, Tighter Movement, LAN And Online, Improved Explosions, 3D Sound and 19 of the achievements come from [007 Nightfire Remastered](https://github.com/papand7/007-Nightfire-Remastered) (MIT); see [third_party/nightfire_remastered](third_party/nightfire_remastered).

The knife is the [M9 Bayonet Knife](https://sketchfab.com/3d-models/m9-bayonet-knife-eb61a59f65e449d2a2eabbaef76a4a43) by [Michael Karel](https://sketchfab.com/michaelkarel) ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)); see [third_party/m9_knife](third_party/m9_knife).

The library piano's notes are from the [Salamander Grand Piano](https://tonejs.github.io/audio/salamander/) by Alexander Holm ([CC BY 3.0](https://creativecommons.org/licenses/by/3.0/)); see [third_party/salamander_piano](third_party/salamander_piano).

### Miscellaneous
- **Tighter Movement** - Always on, the same for everyone: jumps keep their height with a quicker rise and fall, and grenades fly faster and go off sooner.
- **Weapon Handling** - The silenced MP5K fires while the trigger is held (its Burst mode still fires three). The frag, stun and smoke grenades are held ready while fire is held and thrown when they are let go, further and flatter. A punch turns toward someone just off the crosshair.
- **Library Piano** - In The Exchange, use the grand piano in the library to play one of two Bond tunes, picked at random, from recorded notes of a concert grand in `sounds\piano`. The tunes are in `piano.txt` beside the exe, which you can change: `tune`, `step` and `KEY:STEPS[:LOUD]` lines, with `+` for chords.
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
None of these are needed to build or play. With a release, the first start's setup makes them for you ([Installation](#installation)), except for the menu font and an icon of your own. When you build from source, this makes them all, with [Python 3](https://www.python.org/downloads/), `pip install numpy pillow` and Real-ESRGAN in `tools\realesrgan`:
```
python tools/setup/setup.py --parts extras pc maps hd --pc "D:\path\to\the PC disc.iso"
```
The sections below are for making one of them by hand. Everything you add goes in one folder, `resources`; [its README](resources/README.md) lists what goes where. They are your own files or made from them, and are not to be passed on.

### PC Content (optional)
The PC version's twelve multiplayer maps, its P90, silenced MAC-10 and minigun, its P99, its characters, Q and Zoe among them, and the x-ray view are converted from your own PC disc. It needs [Python 3](https://www.python.org/downloads/) with two packages, the build tools above, and the extracted Xbox files in `assets`:
```
pip install numpy pillow
python tools/pc_content/make.py "D:\path\to\the PC disc.iso"
```
The disc's drive or a folder with its files will do in place of the `.iso`. The guns and characters take a few minutes, the maps about an hour; `--only characters guns` leaves the maps out, and `--esrgan "C:\path\to\realesrgan"` makes the P99's textures sharper (see [HD Textures](#hd-textures-optional)). They go into `resources\maps` and `resources\xray`. Without them the game runs as normal and shows only what the Xbox version has.

### Counter-Strike and Custom Maps (optional)
Maps from Counter-Strike: Source, CS:GO, Counter-Strike 1.6 and Condition Zero, and maps made by players for the PC version of Nightfire, can be played in local matches. No maps come with this project. What the game makes them ready with comes from your own PC disc, the first time only, and needs the same as [PC Content](#pc-content-optional):
```
python tools/pc_maps/custom.py --setup "D:\path\to\the PC disc.iso"
```
Then put `NAME.bsp` in a `custom_maps` folder beside `nightfire.exe` and start the game. It makes new maps ready in the background, which takes about ten minutes for a large one, and they come at the end of the map list. `custom_maps\converted` has a `NAME.failed` with the reason where one can't be. The top of [custom.py](tools/pc_maps/custom.py) says how to give a map a name, a picture and routes of your own.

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
The window and the taskbar show the game's own icon, read from your copy as it starts. `nightfire.exe` itself has a plain 007 in gold on black, as nothing of the game is included. To use one of your own instead, put it in `resources` as `icon.ico`: the game's window shows it, and if it is there as you build, `nightfire.exe` gets it too. `python tools/exe_icon/make_icon.py picture.png resources/icon.ico` makes one from a picture on a white background.

## Credits
- **[TGP482](https://github.com/TGP482)** made the [original port](https://github.com/TGP482/007Nightfire-XBERecomp) this is a fork of, and the [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp) tool under it, with **[Joshhhuaaa](https://github.com/Joshhhuaaa)**. The renderers, the settings overlay, widescreen, mouse and keyboard, controller support, MSAA, SMAA, HDR and much else are theirs. The Sponsor button on this page goes to them.
- **[007 Nightfire Remastered](https://github.com/papand7/007-Nightfire-Remastered)** by **papand7** and **Harry** (MIT) is where Sharp Movies, Sharp Text And HUD, Modern Button Pictures, Water and Snow Effects, Photo Mode, Ragdolls, Feet On Slopes And Steps, Tighter Movement, the network play that LAN And Online is built on and 19 of the achievements come from.
- **[NightFire Xbox - PC Version](https://github.com/Dokken1337/NightfireXboxPCVersion)** by **[Dokken1337](https://github.com/Dokken1337)** inspired the weapon wheel.
- **[game-icons.net](https://game-icons.net)**: the weapon wheel's icons, by **Skoll**, **Delapouite** and **Lorc** (CC BY 3.0).
- **[Salamander Grand Piano](https://tonejs.github.io/audio/salamander/)** by **Alexander Holm** (CC BY 3.0): the library piano's notes.
- **[AMD FidelityFX](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK)**: FSR 3 (MIT).
- **[Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN)** enlarges the textures of the optional HD pack. The release download includes it for the setup.

The licences are in [THIRD_PARTY.md](THIRD_PARTY.md). This project's own code is under the [MIT License](LICENSE), as the original port's is.

007: Nightfire, its characters and its art belong to their owners. This is an unofficial fan project, not connected with or endorsed by them.

# Third Party Work

What this repository holds of others' work, and where each licence is.

| Work | What for | Licence |
| --- | --- | --- |
| [007: Nightfire - XBE Recomp](https://github.com/TGP482/007Nightfire-XBERecomp) by TGP482 and contributors | the port this is a fork of | MIT, [LICENSE](LICENSE) |
| [007 Nightfire Remastered](https://github.com/papand7/007-Nightfire-Remastered) by papand7 and Harry | code and ideas for the features the README's credits name; the source files that have them say so at their top | MIT, [third_party/nightfire_remastered/LICENSE](third_party/nightfire_remastered/LICENSE) |
| [AMD FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) | FSR 3 | MIT, [third_party/fidelityfx/license.txt](third_party/fidelityfx/license.txt) |
| [SMAA](https://github.com/iryoku/smaa) by Jorge Jimenez and others | the SMAA filter, through the original port | MIT, at the top of [src/d3d/smaa_shader.h](src/d3d/smaa_shader.h) |
| [Salamander Grand Piano](https://tonejs.github.io/audio/salamander/) by Alexander Holm | the library piano's eight notes, shortened | CC BY 3.0, [third_party/salamander_piano/README.txt](third_party/salamander_piano/README.txt) |
| [M9 Bayonet Knife](https://sketchfab.com/3d-models/m9-bayonet-knife-eb61a59f65e449d2a2eabbaef76a4a43) by [Michael Karel](https://sketchfab.com/michaelkarel) | the match knife's model, `models/knife.pcg`, converted to the game's mesh format | CC BY 4.0, [third_party/m9_knife/README.txt](third_party/m9_knife/README.txt) |
| Hit and knife sounds from [Pixabay](https://pixabay.com/) | `hitmarker.wav`, the Hit Sound, and the match knife's draw, slash, stab and swish in `sounds/knife` | Pixabay Content License, [third_party/hitmarker/README.txt](third_party/hitmarker/README.txt), [third_party/knife_sounds/README.txt](third_party/knife_sounds/README.txt) |
| [Kokoro-82M](https://huggingface.co/hexgrad/Kokoro-82M) by hexgrad | spoke the lines of Bomb Defusal's announcer in `src/data/announcer`, which then got a radio's sound; the voice model itself is not here | Apache 2.0, [its text](https://www.apache.org/licenses/LICENSE-2.0) |
| [game-icons.net](https://game-icons.net) by Skoll, Delapouite and Lorc | icons of the weapon wheel and in Gun Game's menu picture, changed in colour, size and line | CC BY 3.0, [tools/wheel_icons/license.txt](tools/wheel_icons/license.txt) |

The build downloads the [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp) SDK by TGP482, whose `THIRD_PARTY.txt` covers what the executables get through it: toml++, Dear ImGui with stb_truetype, SDL and the DirectX Shader Compiler.

The release zip also has, for the setup of the first start:

| Work | What for | Licence |
| --- | --- | --- |
| [Python](https://www.python.org) | runs the tools | PSF, `tools/python/LICENSE.txt` |
| [NumPy](https://numpy.org) | the same | BSD 3-Clause, `tools/python/numpy-*.dist-info/LICENSE.txt`, with those of what it holds |
| [Pillow](https://python-pillow.org) | the same | MIT-CMU, `tools/python/pillow-*.dist-info/LICENSE`, with those of what it holds |
| [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) by Xintao Wang and others, and its [ncnn Vulkan program](https://github.com/xinntao/Real-ESRGAN-ncnn-vulkan) | enlarges the textures | BSD 3-Clause and MIT, `tools/realesrgan/LICENSE*.txt` |

RetroWars is not part of this repository or of the release zip. They hold only the scripts in `tools/retrowars`, which read a player's own copy of its installer. RetroWars assets belong to their respective rights holders, and what the scripts make of them, maps, characters and weapons alike, stays on the player's PC.

Nothing here is the game's. What the tools make from your own copies of it is not covered by any of these licences and is not to be passed on.

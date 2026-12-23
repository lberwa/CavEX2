# CavEX2

[Cave Explorer](https://github.com/xtreme8000/CavEX) by [xtreme8000](https://github.com/xtreme8000) is a Wii homebrew, DSi and PC game with the goal to recreate most of the core survival aspects up until Beta 1.7.3. 

*CavEX2* is a fork of [fCavEX](https://github.com/jilleb/fCavEX), by [jilleb](https://github.com/jilleb), with all kinds of changes and additions. Some additions may not be from the original game and some mechanics may be different - this fork is not aiming for a 1:1 recreation. You can copy original Minecraft worlds into the saves folder and play them, but the world generator might not generate new terrain that matches the original world.



### Changes, compared to jilleb's fCavEX

* Added Server multiplayer

* Added Mii skin option

* Added persistent saving for dropped items and entities

* Added basic Redstone functionality (visuals are accurate, though bugs remain).

* Added sheep and pigs and fixed a crash related to the auto-jump feature.

* Added local split-screen and multiplayer support
  (in the PC version, you can change the inputs in *config_pc.json* or, if installed, in *~/.cavex/input_pc.json*)

* Added a main menu with audio.

* Added a controller menu like in Mario Kart Wii

* Added a random world generator

* Added a server menu that executes Python scripts directly from the server.

* Added Creative mode (Based on the Code of [amahpour](https://github.com/amahpour/CavEX))

* Added Sneaking mechanic (A button on Wii / Shift on PC)

* Added Nether

---



### Planned features <span style="font-size: 16px; font-weight: normal;">*(in no particular order, not complete)*</span>

* Block gravity: sand and gravel drop down when there's nothing underneath them to support

* Additional controller support

* add more mobs

* All blocks from [blocks.txt](./blocks.txt)

* General bug fixes

-------------------------------



### Known issues

All bugs from [bugs.md](./bugs.md)

Feel free to report a bug, but read the bugs.md before!


## License

This project is licensed under the GNU General Public License v3.0 (GPLv3).  
See the `LICENSE` file for full details.

It also contains third-party components under GPLv2-or-later (the Homebrew
Channel boot code) and BSD-/zlib-/MIT-style licenses (libogc, LodePNG, cglm,
M\*LIB, cubiomes, parson, cNBT, …). These are all GPLv3-compatible; their
original copyright notices are retained in the respective source files and
are summarized in the `NOTICE` file.



## Texture Credits

Textures are **not** covered by the project's GPLv3 license, except where
noted. They come from freely licensed packs; every image and atlas tile is
listed with its source in [`assets/TEXTURE_SOURCES.md`](assets/TEXTURE_SOURCES.md),
the licence texts are in [`assets/licenses/`](assets/licenses/).
Files that contain CC BY-SA 4.0 parts are shared under CC BY-SA 4.0 as well.

| Source | License |
|--------|---------|
| [LibreProg](https://github.com/OpenBetaGroup/LibreProg) | [BSD 3-Clause](assets/licenses/LibreProg-BSD-3-Clause.txt) |
| [REFI Textures](https://github.com/MysticTempest/REFI_Textures) by MysticTempest | [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) |
| [Pixel Perfection CE](https://github.com/Athemis/PixelPerfectionCE) by XSSheep and contributors | [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) |
| [Pixel Perfection (Minetest)](https://github.com/minetest-texture-packs/Pixel-Perfection) by Hugh "XSSheep" Rutland | [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) |
| [VoxeLibre](https://git.minetest.land/VoxeLibre/VoxeLibre) | [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) |
| Earth & Ash (CaveWii project / CavEX ReCrafted) | [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) |
| [Brycen's Modern GUI](https://modrinth.com/resourcepack/brycens-modern-gui) by BrycenPro15 | [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) |
| [OpenGameArt "Assorted Minecraft style textures"](https://opengameart.org/node/154577) | [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) |
| Isabella II by Bonemouse (particles, via CavEX/fCavEX) | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/) |
| CavEX / CaveWii project (own drawings, e.g. `misc/pumpkin.png`) | GPLv3 |
| Homebrew Channel pointer by fail0verflow (as in the original CavEX) | GPLv2 |
| WiiBrew controller button images (as in the original CavEX) | unknown |

`tools/check_texture_sources.py` lists every texture tile changed since the
last commit and whether its entry in `TEXTURE_SOURCES.md` was updated.



## Audio Credits

Sound assets are **not** covered by the project's GPLv3 license.
Their individual licenses are listed below.

### Sound Effects

| Source | Files | License |
|--------|-------|---------|
| [quicksounds.com](https://quicksounds.com/) | click, door\_open/close, villager, eat1-3, zombie, drink, endermen/portal | [QuickSounds License Agreement](https://quicksounds.com/page/license-agreement) |
| [pixabay.com](https://pixabay.com/) | dig/sand1, pop, wood\_click | [Pixabay License](https://pixabay.com/service/license-summary/) / [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) |
| [sounddino.com](https://sounddino.com/) | ambient/cave/\*, ambient/weather/\*, damage/\*, dig/\*, fire/\*, liquid/\*, mob/\*, note/\*, portal/\*, random/\*, tile/\* | [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) |
| [opengameart.org](https://opengameart.org/content/41-snow-shoe-steps) | step/snow1-4 | [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) |
| [modrinth.com](https://modrinth.com/resourcepack/1.0.0-1.3.2-damage-sounds) | damage/fallbig, damage/fallsmall | [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) |

### Background Music

| File | Title | Composer | License |
|------|-------|----------|---------|
| bg1.mp3 | Another Feeling | Aftertune | [CC BY 3.0](http://creativecommons.org/licenses/by/3.0/) via [BreakingCopyright](https://breakingcopyright.com) |
| bg2.mp3 | Pacific | Riyhsal | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/) via [BreakingCopyright](https://breakingcopyright.com) |
| bg3.mp3 | Adrift | Hayden Folker | Free To Use (YouTube) via [BreakingCopyright](https://breakingcopyright.com) |
| bg4.mp3 | A Few Jumps Away | Arthur Vyncke | [CC BY-SA 3.0](https://creativecommons.org/licenses/by-sa/3.0/) via [BreakingCopyright](https://breakingcopyright.com) |
| bg5.mp3 | A Few Jumps Away | Arthur Vyncke | [CC BY-SA 3.0](https://creativecommons.org/licenses/by-sa/3.0/) via [BreakingCopyright](https://breakingcopyright.com) |
| bg6.mp3 | Impressionist Sky | AVBE | [Uppbeat](https://uppbeat.io/c/avbe) · License code: `AOMRMRYJ8KPKRGGD` |
| bg7.mp3 | Only You | Danijel Zambo | [Uppbeat](https://uppbeat.io/c/danijel-zambo) · License code: `QGZMYJNQJHSDMWN1` |
| bg8.mp3 | Perspectives | Kevin MacLeod | [Uppbeat](https://uppbeat.io/t/kevin-macleod/perspectives) · License code: `3HRRYKCDTLBLLYMP` |

The full source list with per-file URLs is in [`assets/sound/README`](assets/sound/README).

---

## Screenshots

![ingame0](docs/ingame0.png)

![ingame0](docs/splitscreen.png)

![ingame0](docs/main.png)

*(from the PC version)*



## Build
### Wii

```bash
sudo dkp-pacman -S wii-dev ppc-zlib
```

__Install wii-python:__
```bash
cd ~/Downloads
git clone https://github.com/lberwa/wii-cpython.git
cd wii-cpython
make build-host -j$(nproc)
make py -j$(nproc)
sudo make install DEVKITPRO="/PATH/devkitpro" DEVKITPPC="/PATH/devkitpro/devkitPPC"
```
-> see [wii-python](https://github.com/lberwa/wii-cpython) for more information


__Install bt-embedded__
```bash
cd ~/Downloads
git clone https://github.com/embedded-game-controller/bt-embedded.git
cd bt-embedded
mkdir -p build && cd build 
cmake -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/Wii.cmake -DDKP_OGC_PLATFORM_LIBRARY=libogc ..
make -j$(nproc)
sudo -E make install
```

__Build wpad2 (wiiuse-bte)__
```bash
cd ~/Downloads
git clone https://github.com/mardy/wiiuse-bte.git
cd wiiuse-bte && mkdir -p build && cd build
cmake -DCMAKE_TOOLCHAIN_FILE=$DEVKITPRO/cmake/Wii.cmake \
      -DDKP_OGC_PLATFORM_LIBRARY=libogc ..
make -j$(nproc)
W=~/Downloads/wiiuse-bte
D=~/wii-libs/wiiuse-bte
mkdir -p $D/lib $D/include/wiiuse $D/include/bte
cp $W/build/wiiuse/libwiiuse.a $W/build/bte/libbte.a \
   $W/build/embedded-game-controller/embedded-game-controller/libembedded-game-controller.a \
   $W/build/bt-embedded/bt-embedded/libbt-embedded.a $D/lib/
cp $W/wiiuse/wpad.h $W/wiiuse/wiiuse.h $W/build/wiiuse/features.h $D/include/wiiuse/
cp $W/bte/bte.h $D/include/bte/
```

__clone CavEX2__
```bash
cd ~/Downloads
git clone https://github.com/lberwa/CavEX2.git
cd CavEX2
```

-------------------

__Build:__
```bash
make wii -j$(nproc) IS_PC_BUILD=0
```

__clean:__
```bash
make clean IS_PC_BUILD=0
```

------------------------------



### Linux PC:

#### for Linux

__first install the libarys:__

```bash
sudo apt install cmake zlib1g-dev libasound2-dev libglfw3-dev libglew-dev libmpg123-dev libmbedtls-dev
```

----------------

__Build:__

```bash
make pc -j$(nproc) IS_PC_BUILD=1
```

__install:__
```bash
sudo make pc-install IS_PC_BUILD=1
```


__clean:__
```bash
make pc-clean IS_PC_BUILD=1
```

#### for Windows

__first install the libarys:__
```bash
sudo apt install mingw-w64 gcc-mingw-w64-x86-64 g++-mingw-w64-x86-64
```
```bash
cd ~/Downloads
git clone https://github.com/microsoft/vcpkg.git
cd vcpkg
./bootstrap-vcpkg.sh
./vcpkg install glfw3 glew zlib mpg123 mbedtls --triplet x64-mingw-static
rm -rf ~/Downloads/vcpkg/downloads/* ~/Downloads/vcpkg/buildtrees/* ~/Downloads/vcpkg/packages/*
sudo mv ~/Downloads/vcpkg /opt/vcpkg
```

__Build:__
```bash
make win -j$(nproc) IS_PC_BUILD=1
```

__clean:__
```bash
make win-clean IS_PC_BUILD=1
```

## Run
### PC:

```bash
cavex2
```

------------------



### Wii:
you can Download a ready Homebrew-App from [here](https://cavexplorer.duckdns.org). To copy the game to your `apps/` folder, it needs to look like this:

```apps/cavex2/
cavex2
├── assets
│   ├── terrain.png
│   ├── particles.png
│   └── ...
├── saves
│   ├── world
│   └── ...
├── boot.dol
├── config_wii.json
├── icon.png
├── meta.xml
└── init.py
```

## Contributing

Contributions, issues, and feature requests are welcome!
If you find a bug, please open an [issue](https://github.com/lberwa/CavEX2/issues).
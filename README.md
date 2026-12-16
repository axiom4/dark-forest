# Dark Forest

A first-person horror shooter in a haunted forest, written in C with SDL2 and
OpenGL 3.3 core (all graphics calls go through src/gfx.c). Free the souls and find the portal.

- Seven levels, from the Path of Crows to the Heart of the Forest
- Monster hordes in every level
- Ghouls, brutes, zombie dogs, wraiths, crows and vampire bats
- Axe, pistol and double-barrel shotgun
- Keyboard and mouse, or any game controller (sticks, triggers, d-pad, rumble), hot-plugged; full screen is F11 / Alt+Enter, and Ctrl+Cmd+F on the Mac
- Dynamic weather: fog, rain, storms and snow
- Sounds and music are WAV files in assets/audio (made by `make audio` from the synthesizer in tools/audio_synth.c), played with spatial audio
- Maps and monsters are plain text files you can edit

## Build

The target platform is detected from the compiler. The binary is created in the
project root.

### macOS

```sh
brew install sdl2
make run
```

### Linux (Debian/Ubuntu)

```sh
sudo apt install build-essential libsdl2-dev libgl-dev zlib1g-dev
make run
```

### Windows (MSYS2 MINGW64 shell)

```sh
pacman -S make mingw-w64-x86_64-{gcc,SDL2,zlib}
make
./dark-forest.exe
```

To cross-compile, with the mingw-w64 builds of SDL2 and zlib installed:

```sh
make CC=x86_64-w64-mingw32-gcc
```

To distribute the Windows build, ship `SDL2.dll`, `zlib1.dll` and the `assets/`
folder next to `dark-forest.exe`.

## Controls

| Key | Action |
|-----|--------|
| `W` `A` `S` `D` / arrows | Move |
| Mouse | Look |
| Left click / `Ctrl` | Attack |
| `Shift` | Sprint |
| `Space` | Jump |
| `R` | Reload; restart after death or victory |
| `1` `2` `3` / mouse wheel | Switch weapon |
| `H` | Call / dismiss a will-o'-the-wisp that leads to the nearest monster, then to the exit |
| `Esc` | Pause menu |
| `F11` / `Alt`+`Enter` | Toggle fullscreen |
| `F10` | Change resolution |

## Menu

The title and pause screens are menus: move with the arrows and `Enter`, or with
the mouse. `Esc` goes back.
Quitting the game (menu, `Esc` on the title or closing the window) asks for
confirmation first: only `YES, QUIT` quits. `Cmd+Q` or closing the window again
goes back to where you were.

Save the game from the pause menu and load it from the pause or title menu.
There are five slots (`save1.sav` to `save5.sav`, next to the binary); writing
over a used one takes a second press.

| Settings page | Options |
|---------------|---------|
| Video | Display mode, resolution, brightness, field of view, V-Sync, FPS limit, FPS counter |
| Effects | Antialiasing (applied at next start), bloom, shaders, water reflections (refraction comes with shaders), fog, blending effects (mist, glows, particles, ghosts) |
| Audio | Master, sound effects, music and ambience volume |
| Controls | Mouse sensitivity, invert Y |
| Game | Difficulty (easy, normal, hard: monster speed, attack rate and damage), weather (lasts until you quit) |

## Options

```sh
./dark-forest --fullscreen
./dark-forest --window --res 1280x720
./dark-forest --weather storm          # clear, fog, rain, storm or snow
```

Video and audio settings are saved in `settings.cfg`. Set `FOREST_NOSHADER=1` to disable
shaders.

## Development

```sh
make test      # physics, model reader, PNG, weather, audio and settings tests
make models    # regenerate hands (needs Python 3); props, trees, plants, textures and weapons: Blender, tools/gen_props.py, gen_trees.py, gen_plants.py, gen_hd_textures.py, gen_weapons_blend.py
make clean
```

| Folder | Content |
|--------|---------|
| `src/`, `include/` | Game code |
| `assets/` | Maps, models, textures and fonts |
| `tools/` | Asset generators and tests |

The map format is described in [assets/maps/README.md](assets/maps/README.md).

## License

[BSD 3-Clause](LICENSE). The fonts in `assets/fonts/` are under the SIL Open
Font License; see the license files next to them.

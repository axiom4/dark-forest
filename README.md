# Dark Forest

A first-person horror shooter in a haunted forest, written in C with SDL3.
All graphics calls go through src/gfx.c, which drives one of two backends: OpenGL 3.3 core (OpenGL ES 3.0 on
Android) or the SDL3 GPU API (Metal, Vulkan). It also runs on the Meta Quest 3 in VR. Free the souls and find the portal.

- Eight levels, from the Path of Crows to the Heart of the Forest and, indoors, the Hollow Church
- Monster hordes in every level
- Ghouls, brutes, zombie dogs, wraiths, crows and vampire bats
- Axe, pistol, double-barrel shotgun and Winchester 1300 Defender (pump action, 8+1 shells, loaded one by one: the trigger stops the loading)
- Keyboard and mouse, or any game controller (sticks, triggers, d-pad, rumble), hot-plugged; full screen is F11 / Alt+Enter, and Ctrl+Cmd+F on the Mac
- Dynamic weather: fog, rain, storms and snow
- Sounds and music are WAV files in assets/audio (made by `make audio` from the synthesizer in tools/audio_synth.c), played with spatial audio
- Maps and monsters are plain text files you can edit

## Build

The target platform is detected from the compiler. The binary is created in the
project root.

### macOS

```sh
brew install sdl3
make run
```

### Linux (Debian/Ubuntu)

```sh
sudo apt install build-essential libsdl3-dev libgl-dev zlib1g-dev
make run
```

### Windows (MSYS2 MINGW64 shell)

```sh
pacman -S make mingw-w64-x86_64-{gcc,SDL3,zlib}
make
./dark-forest.exe
```

To cross-compile, with the mingw-w64 builds of SDL3 and zlib installed:

```sh
make CC=x86_64-w64-mingw32-gcc
```

To distribute the Windows build, ship `SDL3.dll`, `zlib1.dll` and the `assets/`
folder next to `dark-forest.exe`.

From any machine with Docker, `make windows` does the whole cross-build and puts the
ready-to-copy folder in `dist/windows/`.

The other platforms have the same kind of target, with the output in `dist/`: `make linux` (Docker),
`make android` and `make quest` (APKs, see below), `make ios` (simulator build, see below), `make app` (macOS bundle); `make bundles` builds all of them.

### Graphics backend

The default is the SDL3 GPU backend (Metal) on macOS and iOS, OpenGL elsewhere. To pick one explicitly (`opengl` or `gpu`; `gpu` is Metal on macOS, Vulkan elsewhere), run:

```sh
FOREST_BACKEND=gpu ./dark-forest
```

It loads the compiled shaders from `assets/shaders/`, which are checked into the repository. After you change a
shader in `src/gfx_gl.c`, `src/gfx.c` or `src/world.c`, rebuild them with `make shaders`. That needs `glslang`
and `spirv-cross` (`brew install glslang spirv-cross`, or your package manager). For Direct3D 12 on Windows the
script also needs `dxc` (DirectXShaderCompiler, on `PATH` or in `$DXC`) and writes `assets/shaders/*.dxil`. Without
those files the `gpu` backend uses Vulkan on Windows; with them it uses Direct3D 12. The Direct3D 12 path has not
been run yet.

### Android: phones, tablets and Meta Quest 3

The Gradle project in `android/` has two flavors. Both use OpenGL ES 3.0. You need JDK 21, the Android SDK with
NDK 28.2.13676358, and the third-party sources in `deps/` (ignored by git):

```sh
git clone --depth 1 -b release-3.4.22 https://github.com/libsdl-org/SDL deps/SDL
git clone --depth 1 -b release-1.1.65 https://github.com/KhronosGroup/OpenXR-SDK deps/OpenXR-SDK   # Quest only
android/build.sh assembleMobileDebug    # phones and tablets (touch), org.darkforest.mobile
android/build.sh assembleQuestDebug     # Meta Quest 3 (OpenXR, Touch controllers), org.darkforest.quest
adb install -r android/app/build/outputs/apk/mobile/debug/app-mobile-debug.apk
```

The first build downloads Gradle and the Android build tools. The game unpacks its assets from the APK into the
app's storage on first start. The log is in `files/stderr.log`, for example
`adb shell run-as org.darkforest.mobile cat files/stderr.log`.

The mobile build has been tried on the Android 35 tablet emulator, not on a real device. The Quest build has been
started on the emulator, which has no OpenXR runtime, and never on a headset.

#### Meta Quest 3: what the headset build does

- The right controller aims and holds the weapon; the crosshair is drawn where the shot lands. The shot follows the
  controller, the view follows the head.
- Left stick moves, right stick turns (30° steps, or smooth turning). *MOVE WITH LEFT HAND* makes the stick move
  where the left controller points. These and *VR COMFORT VIGNETTE* (darkens the edge of the view while moving) are
  in the Controls menu, headset only.
- It asks for 90 Hz and the sustained CPU/GPU levels when the headset has them, draws the scene with 4x MSAA
  (`GL_EXT_multisampled_render_to_texture`), and starts with bloom and water reflections off.
- Menus hang in the world and follow your gaze only when you turn well away; the HUD during play stays on the view.
- *VR FOVEATION (RESTART)* (0 = off, the default; 1-3) lowers the resolution at the edge of the view
  (`XR_FB_foveation`). It draws each eye straight into the swapchain image, and nothing can copy the framebuffer
  (foveation makes it unreadable). The water's reflection is drawn straight into its own texture. What else copied it has a stand-in: the water is
  blended over the scene instead of refracting it, the low-health blur is a pulsing red frame, and the bloom is
  replaced by wider halos on the lanterns and souls. If the headset lacks the extensions the game logs it and draws
  as usual.
- *VR LEFT HAND* (on by default): the left hand follows the left controller (open hand, a fist when you squeeze the
  grip). The weapon's own left hand (shotgun forend, reloading) is then not drawn. How the hand mesh sits on the
  controller is a guess (see the `shortcut` comment in `drawViewModel`) and needs adjusting on a headset.
- *VR MULTIVIEW (RESTART)* (off by default) draws both eyes in one pass (`GL_OVR_multiview2`): one swapchain image
  with two layers, every program has a twin that projects each vertex for both views (`u_pd[gl_ViewID_OVR]`, built
  in src/gfx.c from the two eyes' fields of view and the second eye's shift from the first). Lighting is computed
  in the first eye's space for both. Like foveation it draws the reflection into its own texture (one view, not two) and uses the same stand-ins for
  refraction, the low-health blur and the bloom. Before using it the game checks the extension, that every program has its twin and
  that the driver accepts the framebuffer; if not it logs why (`adb logcat | grep xr:`) and draws two passes as usual.
  It has never run on a headset: if the picture is wrong, turn it off in the menu.
- Bare hands (`XR_EXT_hand_interaction`, when the controllers are put down): the right hand aims, the right index
  pinch fires, the left pinch walks forward, a left fist closes the left hand. The menu is not driven by hands.
  The manifest asks for the hand tracking permission (optional).
- Menus are pointed at: the right hand or controller casts a ray at the panel, the item under it is selected (a dot
  shows where it lands) and the trigger or index pinch presses it.
- *VR ROOM IN MENUS* (off by default, so the menus show the game; needs `XR_FB_passthrough`): in the title and pause menus the scene is not drawn
  and the room shows behind the panel; playing, the forest is back. The manifest asks for the passthrough feature
  as optional.
- Still not done: nothing known; none of the headset code has run on a headset.
- `tools/test_xrmath.c` checks the signs and axes of the pose maths on the desktop (`make test`). Everything else
  of the headset build is checked only by compiling it: the weapon's offset in the hand, the vignette strength and
  the frame rate need a headset.

### iPhone and iPad

CMake makes an Xcode project that draws with Metal (the SDL3 GPU backend). It needs Xcode and `deps/SDL`:

```sh
cmake -S ios -B build/ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build build/ios --config Debug -- CODE_SIGNING_ALLOWED=NO
```

For a device, use `-DCMAKE_OSX_SYSROOT=iphoneos` and your team's ID, with Developer Mode on in the phone's settings:

```sh
cmake -S ios -B build/ios-device -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos -DCMAKE_OSX_ARCHITECTURES=arm64
xcodebuild -project build/ios-device/darkforest.xcodeproj -scheme darkforest -configuration Debug \
  -destination 'id=<device id>' -allowProvisioningUpdates DEVELOPMENT_TEAM=<team id> build
xcrun devicectl device install app --device <device id> build/ios-device/Debug-iphoneos/darkforest.app
```

(or open the project in Xcode and choose the team under Signing & Capabilities). The first run asks you to trust
your certificate in Settings > General > VPN & Device Management. It has run on one iPhone, with Metal; the iPad
is untested. The simulator cannot show the game: SDL refuses Metal there (hardware check), and the OpenGL ES
fallback is a software renderer too slow to finish a frame.

The app icon is `ios/Assets.xcassets`; Android's is in `android/app/src/main/res/mipmap-*`. Both come from
`python3 tools/make_icon.py` (needs Pillow), which draws the picture; edit the script to change it.

On the desktop, `FOREST_STEREO=1 ./dark-forest` shows the stereo view side by side, to test the VR rendering
without a headset.

### Touch controls

On phones and tablets two pads, one per thumb, do everything during play. Nothing is drawn for them until a
thumb lands: the pad then appears under it and follows it.

- **Left:** drag to walk (past the ring, run); a quick tap jumps.
- **Right:** drag to look, turning while the stick is held away from the centre like a pad's right stick, at the
  speed set by the mouse sensitivity option; a quick tap fires.

A row of buttons along the top has RELOAD, NEXT (change weapon), H (the guide) and II (pause). They act when the
finger lifts on them, so a thumb that slides across one does not press it. Android's back button pauses and goes
back. The status bar and the controls keep inside the screen's safe area (notch, rounded corners, home bar). The menus work by tapping. Touch screens on the desktop get the same controls; set `FOREST_TOUCH=1` to see
them with a mouse.

## Controls

| Key | Action |
|-----|--------|
| `W` `A` `S` `D` / arrows | Move |
| Mouse | Look |
| Left click / `Ctrl` | Attack |
| `Shift` | Sprint |
| `Space` | Jump |
| `R` | Reload; restart after death or victory |
| `1` `2` `3` `4` / mouse wheel | Switch weapon |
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
There are five slots (`save1.sav` to `save5.sav`, in the user data folder: `~/Library/Application Support/dark-forest/dark-forest/` on macOS, `%APPDATA%\dark-forest\dark-forest\` on Windows, `~/.local/share/dark-forest/dark-forest/` on Linux); writing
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

Video and audio settings are saved in `settings.cfg`, in the same folder. On the first start the old files next to the binary are copied there (and left in place). Environment variables for
debugging: `FOREST_BACKEND` (`opengl` or `gpu`), `FOREST_STEREO`, `FOREST_GLERR` and `FOREST_GPUDBG`.
Two more switches: `FOREST_MULTI=1` lets several copies of the game run at once (by default a second one quits), and
`FOREST_ABSMOUSE=1` is for a virtual machine that gives the game only an absolute pointer: the view then follows the
cursor steps and keeps turning near the window edge. (With Parallels, setting the mouse to "Optimize for games" gives
real relative motion and needs neither.)

## Development

```sh
make test      # physics, model reader, PNG, weather, audio and settings tests
make models    # regenerate hands (needs Python 3); props, trees, plants, textures and weapons: Blender, tools/gen_props.py, gen_trees.py, gen_plants.py, gen_hd_textures.py, gen_weapons_blend.py; hero and dog fight: gen_hero_grips.py, gen_hero_actions.py, gen_dog_fight.py (scene assets/models/scenes/dog_fight.blend), then gen_hero_blend.py and gen_anim_dog.py export
make shaders   # rebuild assets/shaders for the GPU backend
python3 tools/make_icon.py   # redraw the app icons (iOS and Android)
make clean
```

| Folder | Content |
|--------|---------|
| `src/`, `include/` | Game code |
| `assets/` | Maps, models, textures, fonts, audio and compiled shaders |
| `android/` | Gradle project: phone/tablet and Quest APKs |
| `ios/` | CMake project for the iPhone and iPad app, with the icon catalog |
| `tools/` | Asset generators and tests |

The map format is described in [assets/maps/README.md](assets/maps/README.md).

## License

The hero's body, clothes, hair and base textures come from MakeHuman (CC0): see
`assets/models/player/SOURCES.md`.

[BSD 3-Clause](LICENSE). The fonts in `assets/fonts/` are under the SIL Open
Font License; see the license files next to them.

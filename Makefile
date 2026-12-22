# DARK FOREST — mini horror FPS
# make        = build
# make run    = build and run
# make test   = test physics, model reader, PNG, weather and spatial audio
# make models = regenerate the static models in assets/models (hands, arm from the ground)
# make clean  = remove build/ and the binary

# The target is taken from the compiler:
#   macOS    brew install sdl3                          make
#   Linux    apt install build-essential libsdl3-dev libgl-dev zlib1g-dev ; make
#   Windows  MSYS2 MINGW64 shell: pacman -S make mingw-w64-x86_64-{gcc,SDL3,zlib} ; make
#   cross    make CC=x86_64-w64-mingw32-gcc
# On Windows ship SDL3.dll and zlib1.dll next to the .exe, with the assets/ folder.

TARGET := $(shell $(CC) -dumpmachine)
CFLAGS  = -O2 -Wall -Wextra -Iinclude
SAN     = -fsanitize=address,undefined
ifneq (,$(findstring darwin,$(TARGET)))
  CFLAGS += -I/opt/homebrew/include
  LDFLAGS = -L/opt/homebrew/lib
  GL      = -framework OpenGL
  LIBS    = -lSDL3 $(GL) -framework Cocoa -lm -lz
else ifneq (,$(findstring mingw,$(TARGET)))
  EXE     = .exe
  SAN     =
  GL      = -lopengl32
  LIBS    = -lmingw32 -lSDL3 $(GL) -lm -lz -static-libgcc -mwindows   # GUI app: no console window (SDL_main.h supplies WinMain)
else
  GL      = -lGL
  LIBS    = -lSDL3 $(GL) -lm -lz
endif

BIN     = dark-forest$(EXE)
O       = build/$(TARGET)
SRC     = $(wildcard src/*.c)
OBJ     = $(patsubst src/%.c,$(O)/%.o,$(SRC))
DEP     = $(patsubst src/%.c,$(O)/%.d,$(SRC))

all: $(BIN)

ifneq (,$(findstring mingw,$(TARGET)))        # the icon of the .exe
OBJ += $(O)/icon.o
$(O)/icon.o: assets/icon.rc assets/icon/icon.ico | $(O)
	$(subst gcc,windres,$(CC)) $< -o $@
endif

$(BIN): $(OBJ)
	$(CC) $(OBJ) -o $@ $(LDFLAGS) $(LIBS)

$(O)/%.o: src/%.c | $(O)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

build $(O):
	mkdir -p $@

run: $(BIN)
	./$(BIN)

models: | build
	$(CC) -O2 -Wall -Wextra -Iinclude tools/gen_hands.c -o build/gen_hands -lm && ./build/gen_hands
	python3 tools/gen_grasp_hand.py

# Windows from any host with Docker: dist/windows/ (exe + DLLs + assets)
windows:
	./tools/build_windows.sh

# Other platforms (output in dist/): linux needs Docker; android, quest and ios need the toolchains of the README
linux:
	./tools/build_linux.sh

android:
	android/build.sh assembleMobileDebug
	mkdir -p dist/android && cp android/app/build/outputs/apk/mobile/debug/app-mobile-debug.apk dist/android/

quest:
	android/build.sh assembleQuestDebug
	mkdir -p dist/quest && cp android/app/build/outputs/apk/quest/debug/app-quest-debug.apk dist/quest/

ios:                          # simulator build, unsigned; for a device see the README
	cmake -S ios -B build/ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64
	cmake --build build/ios --config Debug -- CODE_SIGNING_ALLOWED=NO
	mkdir -p dist/ios && rm -rf dist/ios/darkforest.app && cp -R build/ios/Debug-iphonesimulator/darkforest.app dist/ios/

# every bundle: macOS .app, Windows, Linux, Android, Quest, iOS (slow: ~15 min; `make -k bundles` goes on after a failure)
bundles: app windows linux android quest ios
	mkdir -p dist/macos && rm -rf dist/macos/DarkForest.app && cp -R DarkForest.app dist/macos/
	@echo "bundles in dist/: macos windows linux android quest ios"

# macOS: DarkForest.app with assets, icon and its own copy of SDL3
SDLLIB = $(shell otool -L $(BIN) 2>/dev/null | awk '/libSDL3/{print $$1}')
app: $(BIN)
	$(RM) -r DarkForest.app
	mkdir -p DarkForest.app/Contents/MacOS DarkForest.app/Contents/Resources DarkForest.app/Contents/Frameworks
	cp $(BIN) DarkForest.app/Contents/MacOS/
	cp -R assets DarkForest.app/Contents/Resources/
	cp assets/icon/icon.icns DarkForest.app/Contents/Resources/
	cp -L $(SDLLIB) DarkForest.app/Contents/Frameworks/libSDL3.0.dylib
	install_name_tool -change $(SDLLIB) @executable_path/../Frameworks/libSDL3.0.dylib DarkForest.app/Contents/MacOS/$(BIN)
	install_name_tool -id @rpath/libSDL3.0.dylib DarkForest.app/Contents/Frameworks/libSDL3.0.dylib
	cp tools/Info.plist DarkForest.app/Contents/Info.plist
	codesign --force --deep -s - DarkForest.app

clean:
	rm -rf build dark-forest dark-forest.exe DarkForest.app dist

# physics and OBJ reader test, without a window
test: | build
	$(CC) $(CFLAGS) tools/test_physics.c src/physics.c src/legs.c src/gfx.c src/gfx_gl.c src/gfx_gpu.c $(LDFLAGS) -lSDL3 $(GL) -o build/test_physics -lm $(TESTLIBS)
	./build/test_physics
	$(CC) $(CFLAGS) $(SAN) tools/test_model.c src/iqm.c src/ragdoll.c src/gfx.c src/gfx_gl.c src/gfx_gpu.c $(LDFLAGS) -lSDL3 $(GL) -o build/test_model -lm $(TESTLIBS)
	./build/test_model
	$(CC) $(CFLAGS) $(SAN) tools/test_png.c src/png.c -o build/test_png -lz $(TESTLIBS)
	./build/test_png
	$(CC) $(CFLAGS) $(SAN) tools/test_weather.c -o build/test_weather -lm $(TESTLIBS)
	./build/test_weather
	$(CC) $(CFLAGS) $(SAN) tools/test_audio.c -o build/test_audio -lm $(TESTLIBS)
	./build/test_audio
	$(CC) $(CFLAGS) -fsanitize=undefined tools/test_input.c -o build/test_input $(LDFLAGS) $(LIBS)
	./build/test_input
	$(CC) $(CFLAGS) $(SAN) tools/test_settings.c -o build/test_settings $(TESTLIBS)
	./build/test_settings
	$(CC) $(CFLAGS) $(SAN) tools/test_maps.c src/map.c -o build/test_maps -lm $(TESTLIBS)
	./build/test_maps
	$(CC) $(CFLAGS) $(SAN) tools/test_save.c src/save.c src/map.c -o build/test_save -lm $(TESTLIBS)
	./build/test_save
	$(CC) $(CFLAGS) $(SAN) tools/test_defender.c $(filter-out src/main.c src/game.c,$(SRC)) -o build/test_defender $(LDFLAGS) $(LIBS)
	./build/test_defender
	$(CC) $(CFLAGS) $(SAN) tools/test_single.c src/single.c -o build/test_single $(LDFLAGS) -lSDL3 $(TESTLIBS)
	./build/test_single
	$(CC) $(CFLAGS) -fsanitize=undefined tools/test_xrmath.c -o build/test_xrmath -lm
	./build/test_xrmath

# the WAV files of assets/audio/, rendered by the synthesizer of tools/audio_synth.c (the game only plays them)
audio: | build
	$(CC) $(CFLAGS) -Itools tools/export_audio.c -o build/export_audio -lm $(TESTLIBS)
	./build/export_audio assets/audio

.PHONY: bundles app linux android quest ios windows models all run clean test audio

-include $(DEP)
shaders:
	python3 tools/build_shaders.py
.PHONY: shaders

# DARK FOREST — mini horror FPS
# make        = build
# make run    = build and run
# make test   = test physics, model reader, PNG, weather and spatial audio
# make models = regenerate the static models in assets/models (props, hands, arm from the ground)
# make clean  = remove build/ and the binary

CC      = clang
CFLAGS  = -O2 -Wall -Wextra -Iinclude -I/opt/homebrew/include
LDFLAGS = -L/opt/homebrew/lib
LIBS    = -lSDL2 -framework OpenGL -framework Cocoa -lm -lz

BIN     = dark-forest
SRC     = $(wildcard src/*.c)
OBJ     = $(patsubst src/%.c,build/%.o,$(SRC))
DEP     = $(patsubst src/%.c,build/%.d,$(SRC))

all: $(BIN)

$(BIN): $(OBJ)
	$(CC) $(OBJ) -o $@ $(LDFLAGS) $(LIBS)

build/%.o: src/%.c | build
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

build:
	mkdir -p build

run: $(BIN)
	./$(BIN)

models: | build
	$(CC) -O2 -Wall -Wextra tools/gen_props.c -o build/gen_props -lm && ./build/gen_props
	$(CC) -O2 -Wall -Wextra -Iinclude tools/gen_hands.c -o build/gen_hands -lm && ./build/gen_hands
	python3 tools/gen_grasp_hand.py

clean:
	rm -rf build $(BIN)

# physics and OBJ reader test, without a window
test: | build
	$(CC) $(CFLAGS) tools/test_physics.c src/physics.c src/legs.c -framework OpenGL -o build/test_physics -lm
	./build/test_physics
	$(CC) $(CFLAGS) -fsanitize=address,undefined tools/test_model.c -framework OpenGL -o build/test_model -lm
	./build/test_model
	$(CC) $(CFLAGS) -fsanitize=address,undefined tools/test_png.c src/png.c -o build/test_png -lz
	./build/test_png
	$(CC) $(CFLAGS) -fsanitize=address,undefined tools/test_weather.c -o build/test_weather -lm
	./build/test_weather
	$(CC) $(CFLAGS) -fsanitize=address,undefined tools/test_audio.c -o build/test_audio -lm
	./build/test_audio

.PHONY: models all run clean test

-include $(DEP)
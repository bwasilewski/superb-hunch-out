CC ?= gcc
CFLAGS ?= -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
BUILD := ../build/port
OBJ := $(BUILD)/obj
EMU := ../emu
GEN := $(wildcard gen/*.c)

CORE_OBJS := $(OBJ)/emu_cpu.o $(OBJ)/emu_spc700.o $(OBJ)/emu_dsp.o $(OBJ)/emu_snes.o $(OBJ)/emu_ppu.o $(OBJ)/emu_ppu_render.o \
             $(OBJ)/runtime.o $(patsubst gen/%.c,$(OBJ)/gen_%.o,$(GEN))
SDL_CFLAGS := $(shell pkg-config --cflags sdl2 2>/dev/null)
SDL_LIBS := $(shell pkg-config --libs sdl2 2>/dev/null) -lm

all: $(BUILD)/spo $(BUILD)/runner_recomp

$(BUILD)/spo: $(OBJ)/main.o $(OBJ)/input.o $(OBJ)/colors.o $(OBJ)/menu.o $(OBJ)/settings.o $(OBJ)/aspect.o $(OBJ)/audio.o $(OBJ)/hooks.o $(OBJ)/turbo.o $(OBJ)/filter.o $(OBJ)/rewind.o $(OBJ)/png.o $(OBJ)/touch.o $(OBJ)/fio.o $(OBJ)/sha1.o $(CORE_OBJS)
	$(CC) -o $@ $^ $(SDL_LIBS)

$(BUILD)/runner_recomp: $(OBJ)/runner_r.o $(CORE_OBJS)
	$(CC) -o $@ $^ -lm

$(OBJ)/emu_%.o: $(EMU)/%.c
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<
$(OBJ)/runner_r.o: $(EMU)/runner.c
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -DUSE_RECOMP -MMD -MP -c -o $@ $<
# one rule for every front-end object (SDL's and the emulator's include paths are harmless where unused)
$(OBJ)/%.o: %.c
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -I$(EMU) -MMD -MP -c -o $@ $<
$(OBJ)/gen_%.o: gen/%.c
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

# differential test of every generated block against the interpreter
$(BUILD)/block_fuzz: tests/block_fuzz.c $(EMU)/cpu.c $(GEN) recomp.h
	@mkdir -p $(BUILD)
	$(CC) -O1 -Wall -Wno-unused-function -o $@ tests/block_fuzz.c $(EMU)/cpu.c $(GEN)
fuzz: $(BUILD)/block_fuzz
	$(BUILD)/block_fuzz ../baserom/spo_usa.sfc 40

clean:
	rm -rf $(BUILD)
.PHONY: all clean fuzz

-include $(wildcard $(OBJ)/*.d)

# unit test of the controls rebinding logic (fake keyboard, no window)
$(BUILD)/input_capture_test: tests/input_capture_test.c input.c input.h fio.c fio.h
	@mkdir -p $(BUILD)
	$(CC) -Wall -I. $(SDL_CFLAGS) -o $@ tests/input_capture_test.c fio.c $(SDL_LIBS)
test-input: $(BUILD)/input_capture_test
	$(BUILD)/input_capture_test
.PHONY: test-input

# rewind history test against the real emulator (skips if the ROM is missing)
$(BUILD)/rewind_test: tests/rewind_test.c rewind.c rewind.h $(EMU)/cpu.c $(EMU)/spc700.c $(EMU)/dsp.c $(EMU)/snes.c $(EMU)/ppu.c $(EMU)/ppu_render.c
	@mkdir -p $(BUILD)
	$(CC) -O2 -Wall -Wno-unused-function -I. -I$(EMU) -o $@ tests/rewind_test.c rewind.c $(EMU)/cpu.c $(EMU)/spc700.c $(EMU)/dsp.c $(EMU)/snes.c $(EMU)/ppu.c $(EMU)/ppu_render.c -lm
test-rewind: $(BUILD)/rewind_test
	$(BUILD)/rewind_test ../baserom/spo_usa.sfc
.PHONY: test-rewind

# audio options test: volume/width/low-pass maths and the interpolation modes against the real emulator (skips if the ROM is missing)
$(BUILD)/audio_test: tests/audio_test.c audio.c audio.h fio.c fio.h $(EMU)/cpu.c $(EMU)/spc700.c $(EMU)/dsp.c $(EMU)/snes.c $(EMU)/ppu.c $(EMU)/ppu_render.c
	@mkdir -p $(BUILD)
	$(CC) -O2 -Wall -Wno-unused-function -I. -I$(EMU) -o $@ tests/audio_test.c audio.c fio.c $(EMU)/cpu.c $(EMU)/spc700.c $(EMU)/dsp.c $(EMU)/snes.c $(EMU)/ppu.c $(EMU)/ppu_render.c -lm
test-audio: $(BUILD)/audio_test
	$(BUILD)/audio_test ../baserom/spo_usa.sfc
.PHONY: test-audio

# cheats / hooks test: config parsing, and infinite stamina against the real emulator (skips if the ROM is missing)
$(BUILD)/hooks_test: tests/hooks_test.c hooks.c hooks.h fio.c fio.h $(EMU)/cpu.c $(EMU)/spc700.c $(EMU)/dsp.c $(EMU)/snes.c $(EMU)/ppu.c $(EMU)/ppu_render.c
	@mkdir -p $(BUILD)
	$(CC) -O2 -Wall -Wno-unused-function -I. -I$(EMU) -o $@ tests/hooks_test.c hooks.c fio.c $(EMU)/cpu.c $(EMU)/spc700.c $(EMU)/dsp.c $(EMU)/snes.c $(EMU)/ppu.c $(EMU)/ppu_render.c -lm
test-hooks: $(BUILD)/hooks_test
	$(BUILD)/hooks_test ../baserom/spo_usa.sfc
.PHONY: test-hooks

# turbo and macro logic test (no SDL, no ROM)
$(BUILD)/turbo_test: tests/turbo_test.c turbo.c turbo.h fio.c fio.h
	@mkdir -p $(BUILD)
	$(CC) -O1 -Wall -Wextra -Wno-unused-parameter -I. -o $@ tests/turbo_test.c turbo.c fio.c
test-turbo: $(BUILD)/turbo_test
	$(BUILD)/turbo_test
.PHONY: test-turbo

# file helpers and SHA-1 (no SDL; checks the ROM's hash too if the ROM is there)
$(BUILD)/fio_test: tests/fio_test.c fio.c fio.h sha1.c sha1.h
	@mkdir -p $(BUILD)
	$(CC) -O1 -Wall -Wextra -Wno-unused-parameter -o $@ tests/fio_test.c fio.c sha1.c
test-fio: $(BUILD)/fio_test
	$(BUILD)/fio_test ../baserom/spo_usa.sfc ../baserom/spo_usa.sha1
.PHONY: test-fio

# core: save-state validation and the NMI flag (no SDL, no ROM)
$(BUILD)/core_test: tests/core_test.c $(EMU)/cpu.c $(EMU)/spc700.c $(EMU)/dsp.c $(EMU)/snes.c $(EMU)/ppu.c $(EMU)/ppu_render.c $(EMU)/snes.h
	@mkdir -p $(BUILD)
	$(CC) -O1 -Wall -Wno-unused-function -I$(EMU) -o $@ tests/core_test.c $(EMU)/cpu.c $(EMU)/spc700.c $(EMU)/dsp.c $(EMU)/snes.c $(EMU)/ppu.c $(EMU)/ppu_render.c -lm
test-core: $(BUILD)/core_test
	$(BUILD)/core_test
.PHONY: test-core

# touch controls with synthetic finger events (SDL's dummy video driver, no window)
$(BUILD)/touch_test: tests/touch_test.c touch.c touch.h font5x7.h settings.h
	@mkdir -p $(BUILD)
	$(CC) -O1 -Wall -I. $(SDL_CFLAGS) -o $@ tests/touch_test.c touch.c $(SDL_LIBS)
test-touch: $(BUILD)/touch_test
	SDL_VIDEODRIVER=dummy $(BUILD)/touch_test
.PHONY: test-touch

# the aspect-ratio choice (no SDL)
$(BUILD)/aspect_test: tests/aspect_test.c aspect.c aspect.h
	@mkdir -p $(BUILD)
	$(CC) -O1 -Wall -I. -o $@ tests/aspect_test.c aspect.c -lm
test-aspect: $(BUILD)/aspect_test
	$(BUILD)/aspect_test
.PHONY: test-aspect

# the front end must tell the touch controls the window size (a headless run, with the ROM): their layout depends on it
test-touch-size: $(BUILD)/spo
	@if [ -f ../baserom/spo_usa.sfc ]; then \
	  d=$$(mktemp -d); \
	  out=$$(SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy $(BUILD)/spo ../baserom/spo_usa.sfc --frames 3 --mute --video-config $$d/v --audio-config $$d/a --cheats-config $$d/c --turbo-config $$d/t --input-config $$d/i --colors-config $$d/co 2>&1); \
	  rm -rf $$d; \
	  if echo "$$out" | grep -q "size never set"; then echo "touch size test: FAILED (touch_set_size is not being called)"; exit 1; fi; \
	  echo "touch size test: ok"; \
	else echo "touch size test: skipped (no ROM)"; fi
.PHONY: test-touch-size

# everything that can run here: the tests that need the ROM or the downloaded vectors skip or are separate targets
test-all: test-touch-size test-aspect test-input test-turbo test-fio test-core test-touch test-rewind test-audio test-hooks fuzz
.PHONY: test-all

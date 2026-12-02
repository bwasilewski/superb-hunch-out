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

$(BUILD)/spo: $(OBJ)/main.o $(OBJ)/input.o $(OBJ)/colors.o $(OBJ)/menu.o $(OBJ)/settings.o $(OBJ)/audio.o $(OBJ)/hooks.o $(OBJ)/turbo.o $(OBJ)/filter.o $(OBJ)/rewind.o $(OBJ)/png.o $(OBJ)/touch.o $(OBJ)/fio.o $(OBJ)/sha1.o $(CORE_OBJS)
	$(CC) -o $@ $^ $(SDL_LIBS)

$(BUILD)/runner_recomp: $(OBJ)/runner_r.o $(CORE_OBJS)
	$(CC) -o $@ $^ -lm

$(OBJ)/emu_%.o: $(EMU)/%.c
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<
$(OBJ)/runner_r.o: $(EMU)/runner.c
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -DUSE_RECOMP -MMD -MP -c -o $@ $<
$(OBJ)/main.o: main.c
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -MMD -MP -c -o $@ $<
$(OBJ)/input.o: input.c
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -MMD -MP -c -o $@ $<
$(OBJ)/colors.o: colors.c
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -I$(EMU) -MMD -MP -c -o $@ $<
$(OBJ)/menu.o: menu.c font5x7.h
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -I$(EMU) -MMD -MP -c -o $@ $<
$(OBJ)/settings.o: settings.c
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<
$(OBJ)/audio.o: audio.c audio.h
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -I$(EMU) -MMD -MP -c -o $@ $<
$(OBJ)/hooks.o: hooks.c hooks.h
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<
$(OBJ)/turbo.o: turbo.c turbo.h
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<
$(OBJ)/filter.o: filter.c
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<
$(OBJ)/rewind.o: rewind.c rewind.h
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<
$(OBJ)/touch.o: touch.c touch.h font5x7.h
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -MMD -MP -c -o $@ $<
$(OBJ)/fio.o: fio.c fio.h
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<
$(OBJ)/sha1.o: sha1.c sha1.h
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<
$(OBJ)/png.o: png.c png.h
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<
$(OBJ)/runtime.o: runtime.c
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<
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
$(BUILD)/touch_test: tests/touch_test.c touch.c touch.h font5x7.h
	@mkdir -p $(BUILD)
	$(CC) -O1 -Wall -I. $(SDL_CFLAGS) -o $@ tests/touch_test.c touch.c $(SDL_LIBS)
test-touch: $(BUILD)/touch_test
	SDL_VIDEODRIVER=dummy $(BUILD)/touch_test
.PHONY: test-touch

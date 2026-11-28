CC ?= gcc
CFLAGS ?= -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
BUILD := ../build/port
EMU := ../emu
GEN := $(wildcard gen/*.c)

all: $(BUILD)/runner_recomp

$(BUILD)/runner_recomp: $(EMU)/runner.c $(EMU)/snes.c $(EMU)/cpu.c $(EMU)/ppu.c $(EMU)/ppu_render.c runtime.c $(GEN) recomp.h runtime.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -DUSE_RECOMP -o $@ $(EMU)/runner.c $(EMU)/snes.c $(EMU)/cpu.c $(EMU)/ppu.c $(EMU)/ppu_render.c runtime.c $(GEN)

clean:
	rm -rf $(BUILD)
.PHONY: all clean

# differential test of every generated block against the interpreter
$(BUILD)/block_fuzz: tests/block_fuzz.c $(EMU)/cpu.c $(GEN) recomp.h
	@mkdir -p $(BUILD)
	$(CC) -O1 -Wall -Wno-unused-function -o $@ tests/block_fuzz.c $(EMU)/cpu.c $(GEN)
fuzz: $(BUILD)/block_fuzz
	$(BUILD)/block_fuzz ../baserom/spo_usa.sfc 40
.PHONY: fuzz

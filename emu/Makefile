CC ?= gcc
CFLAGS ?= -O2 -g -Wall -Wextra -Wno-unused-parameter
BUILD := ../build/emu

all: $(BUILD)/runner

$(BUILD)/runner: runner.c snes.c cpu.c ppu.c ppu_render.c spc700.c dsp.c spc700.h dsp.h cpu.h ppu.h snes.h optable.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ runner.c snes.c cpu.c ppu.c ppu_render.c spc700.c dsp.c -lm

clean:
	rm -rf $(BUILD)
.PHONY: all clean

# CPU conformance: fetches a sample of SingleStepTests/65816 into build/sst (needs network once)
test: $(BUILD)/cpu_sst
	@[ -d $(BUILD)/sst ] || python3 -I ../tools/fetch_sst.py $(BUILD)/sst
	$(BUILD)/cpu_sst $(BUILD)/sst/*.txt
$(BUILD)/cpu_sst: tests/cpu_sst.c cpu.c cpu.h cpu_ops.h optable.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ tests/cpu_sst.c cpu.c
.PHONY: test

$(BUILD)/spc_sst: tests/spc_sst.c spc700.c spc700.h
	@mkdir -p $(BUILD)
	$(CC) -O2 -o $@ tests/spc_sst.c spc700.c
test-spc: $(BUILD)/spc_sst
	@[ -d $(BUILD)/spcsst ] || python3 -I ../tools/fetch_spc_sst.py $(BUILD)/spcsst
	$(BUILD)/spc_sst $(BUILD)/spcsst/*.txt
.PHONY: test-spc

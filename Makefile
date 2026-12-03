CC65_BIN := tools/cc65/bin
AS := $(CC65_BIN)/ca65
LD := $(CC65_BIN)/ld65
TARGET := build/spo.sfc
SRCS := src/main.s
OBJS := $(SRCS:src/%.s=build/%.o)

.PHONY: all compare clean test
# Everything that runs without a ROM or generated code: the CPU / SPC700 conformance tests (they download the vectors once) and
# the port's own tests (the ones that need the ROM, or the recompiled code, skip themselves or are built only with it).
test:
	$(MAKE) -C emu test test-spc
	$(MAKE) -C port test-input test-turbo test-fio test-core test-touch
all: $(TARGET)
build/%.o: src/%.s $(wildcard src/*.s) baserom/spo_usa.sfc
	@mkdir -p build
	$(AS) --cpu 65816 -I include -o $@ $<
$(TARGET): $(OBJS) src/spo.cfg
	$(LD) -C src/spo.cfg -o $@ $(OBJS)
compare: $(TARGET)
	@echo "$$(cat baserom/spo_usa.sha1)  $(TARGET)" | sha1sum -c -
clean:
	rm -rf build

CC65_BIN := tools/cc65/bin
AS := $(CC65_BIN)/ca65
LD := $(CC65_BIN)/ld65
TARGET := build/spo.sfc
SRCS := src/main.s
OBJS := $(SRCS:src/%.s=build/%.o)

.PHONY: all compare clean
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

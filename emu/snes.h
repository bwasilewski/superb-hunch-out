#pragma once
#include <stddef.h>
#include "cpu.h"
#include "ppu.h"
#include "spc700.h"
#include "dsp.h"

/* Headless SNES: 65816 + LoROM bus + enough hardware behaviour to run game
 * logic (DMA, timing/NMI/IRQ, multiply/divide, joypads, SPC IPL handshake).
 * Video and audio output are not emulated yet. */

typedef struct Snes {
    Cpu cpu;
    const uint8_t *rom;
    size_t rom_size;
    uint8_t wram[0x20000];
    uint8_t sram[0x8000];
    Ppu ppu;

    /* CPU-side registers */
    uint8_t nmitimen, wrio, mdr;
    uint16_t htime, vtime;
    uint8_t wmadd_l, wmadd_m, wmadd_h;
    uint8_t mpyl, mpyh, wrdivl, wrdivh, rddivl, rddivh, rdmpyl, rdmpyh;
    uint8_t memsel, mdmaen, hdmaen;
    uint8_t dmar[8][16];        /* $43x0-$43xF per channel */
    bool nmi_flag, irq_flag;
    uint8_t joy_strobe;
    uint16_t joy[2];            /* buttons for the auto-read result */
    uint16_t joy_shift[2];

    /* PPU bits the game's logic can observe */

    /* fake SPC700 */
    uint8_t apu_in[4], apu_out[4];
    int apu_pending;            /* IPL command byte written, not yet processed */
    int apu_state;              /* 0 boot, 1 transfer, 2 running */
    uint8_t apu_expect;
    uint16_t apu_addr;
    uint8_t apu_ram[0x10000];
    Spc spc;
    Dsp dsp;
    struct { uint8_t target, stage1, stage2; int cyc; } tmr[3];
    uint8_t apu_ctrl, apu_en, apu_dspaddr;
    uint64_t apu_target_m;      /* SPC cycle target in 1/1000 cycles */
    int16_t audio[2 * 1024];    /* interleaved stereo samples produced since the last drain */
    int audio_n;

    /* HDMA channel state */
    struct { uint32_t table, ind; uint8_t counter; bool repeat, active, xfer; } hd[8];
    int step_budget;            /* cycles left in this scanline when step() is called */
    int (*step)(struct Snes *);  /* optional CPU executor (recompiled blocks); NULL = interpreter */
    uint32_t *fb;               /* optional ARGB output (ppu_line_width() x 224), NULL = don't render */

    /* H/V counter latch ($2137) */
    uint16_t ophct, opvct; uint8_t hv_flip_h, hv_flip_v;

    /* timing */
    int scanline;
    int line_cycles;            /* unused; elapsed line time = cpu.cycles - line_start */
    uint64_t line_start;
    uint64_t frame;

    /* instrumentation */
    void (*on_write)(struct Snes *, uint32_t addr, uint8_t val);
    void *user;
} Snes;

void snes_init(Snes *s, const uint8_t *rom, size_t size);
int snes_validate(const Snes *s);   /* 1 if a machine image loaded from a file is in range */
void snes_run_frame(Snes *s);     /* runs until the next frame boundary */
uint8_t snes_read(Snes *s, uint32_t addr);
void snes_write(Snes *s, uint32_t addr, uint8_t val);
extern int snes_midframe_hdma_mask;   /* see snes.c */


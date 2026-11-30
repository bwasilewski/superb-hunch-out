#pragma once
#include <stdint.h>

/* S-DSP: 8 voices, BRR decode, Gaussian interpolation, ADSR/GAIN, noise,
 * pitch modulation, echo + FIR. Advances one of 32 pipeline ticks per call
 * (one SPC700 cycle); one stereo sample leaves every 32 ticks (32 kHz).
 * The algorithm and its documented hardware quirks follow ares' S-DSP
 * (ISC licence; see THIRD_PARTY_NOTICES.md). */

typedef struct {
    int16_t buffer[12];
    int bufferOffset;
    int gaussianOffset;
    int brrAddress, brrOffset;
    int keyonDelay;
    int envelopeMode;        /* 0 release, 1 attack, 2 decay, 3 sustain */
    int envelope;            /* 0..2047 */
    int32_t _envelope;
    int8_t volume[2];
    int pitch;
    uint8_t source, adsr0, adsr1, gain, envx;
    uint8_t keyon, keyoff, modulate, noise, echo, end;
    uint8_t _keylatch, _keyon, _keyoff, _modulate, _noise, _echo, _end, _looped;
    int index;               /* register base: voice*16 */
} DspVoice;

typedef struct {
    uint8_t registers[128];
    int tickno;              /* 0..31 */
    int counter;             /* 15-bit global counter */
    int sample;              /* 1-bit sample toggle */
    struct { int reset, mute; int8_t volume[2]; int output[2]; } mainvol;
    struct {
        int8_t feedback, volume[2], fir[8];
        int16_t history[2][8];
        int page, delay, readonly;
        int input[2], output[2];
        int _page, _readonly, _address, _offset, _length, _historyOffset;
    } echo;
    struct { int frequency, lfsr; } noise;
    struct { int bank, _bank, _source, _address, _nextAddress, _header, _byte; } brr;
    struct { int adsr0, envx, outx, pitch; int16_t output; } latch;
    DspVoice voice[8];
    int16_t out_l, out_r;    /* last produced sample */
    int sample_ready;        /* set when a new stereo sample was produced this tick */
} Dsp;

/* Output options. These are front-end settings, not emulated state (they are not saved in save states). The defaults
 * reproduce the hardware exactly. */
enum { DSP_INTERP_GAUSS, DSP_INTERP_LINEAR, DSP_INTERP_CUBIC, DSP_INTERP_COUNT };
extern int dsp_interp_mode;          /* DSP_INTERP_* ; DSP_INTERP_GAUSS = the real chip's Gaussian filter */
extern unsigned dsp_voice_mute;      /* bit n set = voice n is silent */

void dsp_init(Dsp *d);
void dsp_tick(Dsp *d, uint8_t *ram);
uint8_t dsp_read(const Dsp *d, uint8_t addr);
void dsp_write(Dsp *d, uint8_t addr, uint8_t data);

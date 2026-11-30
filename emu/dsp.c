/* S-DSP implementation. Algorithm and hardware quirks follow ares' S-DSP
 * (ISC licence, see THIRD_PARTY_NOTICES.md); this is an independent C rewrite. */
#include "dsp.h"
#include <math.h>
#include <string.h>

static int16_t gauss[512];
static int gauss_ready;

static const uint16_t counter_rate[32] = {
    0, 2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256, 192, 160, 128, 96, 80,
    64, 48, 40, 32, 24, 20, 16, 12, 10, 8, 6, 5, 4, 3, 2, 1 };
static const uint16_t counter_offset[32] = {
    0, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536,
    0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 0, 0 };

static inline int sclamp16(int x) { return x < -32768 ? -32768 : x > 32767 ? 32767 : x; }

static void build_gauss(void) {
    double table[512];
    const double pi = 3.14159265358979323846;
    for (int n = 0; n < 512; n++) {
        double k = 0.5 + n;
        double s = sin(pi * k * 1.280 / 1024);
        double t = (cos(pi * k * 2.000 / 1023) - 1) * 0.50;
        double u = (cos(pi * k * 4.000 / 1023) - 1) * 0.08;
        table[511 - n] = s * (t + u + 1.0) / k;
    }
    for (int phase = 0; phase < 128; phase++) {
        double sum = table[phase] + table[phase + 256] + table[511 - phase] + table[255 - phase];
        double scale = 2048.0 / sum;
        gauss[phase]       = (int16_t)(table[phase] * scale + 0.5);
        gauss[phase + 256] = (int16_t)(table[phase + 256] * scale + 0.5);
        gauss[511 - phase] = (int16_t)(table[511 - phase] * scale + 0.5);
        gauss[255 - phase] = (int16_t)(table[255 - phase] * scale + 0.5);
    }
    gauss_ready = 1;
}

void dsp_init(Dsp *d) {
    if (!gauss_ready) build_gauss();
    memset(d, 0, sizeof *d);
    d->sample = 1;
    d->mainvol.reset = 1; d->mainvol.mute = 1;
    d->echo.readonly = 1;
    d->noise.lfsr = 0x4000;
    for (int n = 0; n < 8; n++) { d->voice[n].index = n << 4; d->voice[n].brrOffset = 1; }
}

/* ---------------------------------------------------------------- counter */
static inline void counter_tick(Dsp *d) {
    if (!d->counter) d->counter = 2048 * 5 * 3;
    d->counter--;
}
static inline int counter_poll(const Dsp *d, int rate) {
    if (rate == 0) return 0;
    return (d->counter + counter_offset[rate]) % counter_rate[rate] == 0;
}

/* --------------------------------------------------------------- envelope */
static void envelope_run(Dsp *d, DspVoice *v) {
    int32_t envelope = v->envelope;
    if (v->envelopeMode == 0) {                      /* release */
        envelope -= 8;
        if (envelope < 0) envelope = 0;
        v->envelope = envelope;
        return;
    }
    int32_t rate, data = v->adsr1;
    if (d->latch.adsr0 & 0x80) {                     /* ADSR */
        if (v->envelopeMode >= 2) {                  /* decay / sustain */
            envelope--;
            envelope -= envelope >> 8;
            rate = data & 0x1F;
            if (v->envelopeMode == 2) rate = ((d->latch.adsr0 >> 4) & 7) * 2 + 16;
        } else {                                     /* attack */
            rate = (d->latch.adsr0 & 15) * 2 + 1;
            envelope += rate < 31 ? 0x20 : 0x400;
        }
    } else {                                         /* GAIN */
        data = v->gain;
        int32_t mode = data >> 5;
        if (mode < 4) {
            envelope = data << 4;
            rate = 31;
        } else {
            rate = data & 0x1F;
            if (mode == 4) envelope -= 0x20;
            else if (mode < 6) { envelope--; envelope -= envelope >> 8; }
            else {
                envelope += 0x20;
                if (mode > 6 && (uint32_t)v->_envelope >= 0x600) envelope += 0x8 - 0x20;
            }
        }
    }
    if ((envelope >> 8) == (data >> 5) && v->envelopeMode == 2) v->envelopeMode = 3;
    v->_envelope = envelope;
    if ((uint32_t)envelope > 0x7FF) {
        envelope = envelope < 0 ? 0 : 0x7FF;
        if (v->envelopeMode == 1) v->envelopeMode = 2;
    }
    if (counter_poll(d, rate)) v->envelope = envelope;
}

/* -------------------------------------------------------------------- BRR */
static void brr_decode(Dsp *d, DspVoice *v, const uint8_t *ram) {
    int32_t nybbles = (d->brr._byte << 8) | ram[(v->brrAddress + v->brrOffset + 1) & 0xFFFF];
    int filter = (d->brr._header >> 2) & 3;
    int scale = (d->brr._header >> 4) & 15;
    for (int n = 0; n < 4; n++) {
        int32_t s = (int16_t)nybbles >> 12;
        nybbles <<= 4;
        if (scale <= 12) { s <<= scale; s >>= 1; }
        else s &= ~0x7FF;
        int offset = v->bufferOffset;
        if (--offset < 0) offset = 11;
        int32_t p1 = v->buffer[offset];
        if (--offset < 0) offset = 11;
        int32_t p2 = v->buffer[offset] >> 1;
        switch (filter) {
        case 1: s += p1 >> 1; s += (-p1) >> 5; break;
        case 2: s += p1; s -= p2; s += p2 >> 4; s += (p1 * -3) >> 6; break;
        case 3: s += p1; s -= p2; s += (p1 * -13) >> 7; s += (p2 * 3) >> 4; break;
        default: break;
        }
        s = sclamp16(s);
        s = (int16_t)(s * 2);
        v->buffer[v->bufferOffset] = (int16_t)s;
        if (++v->bufferOffset >= 12) v->bufferOffset = 0;
    }
}

int dsp_interp_mode = DSP_INTERP_GAUSS;
unsigned dsp_voice_mute = 0;

/* Alternative interpolators for the four BRR samples around the read position (s1 and s2 are the pair being
 * interpolated between, t = 0..255 the position). These are brighter than the hardware's Gaussian filter, which
 * deliberately low-passes the sound. */
static int alt_interpolate(const DspVoice *v) {
    int t = (v->gaussianOffset >> 4) & 0xFF;
    int o = (v->bufferOffset + (v->gaussianOffset >> 12)) % 12;
    int s0 = v->buffer[o]; if (++o >= 12) o = 0;
    int s1 = v->buffer[o]; if (++o >= 12) o = 0;
    int s2 = v->buffer[o]; if (++o >= 12) o = 0;
    int s3 = v->buffer[o];
    int out;
    if (dsp_interp_mode == DSP_INTERP_LINEAR) out = s1 + (((s2 - s1) * t) >> 8);
    else {                                           /* Catmull-Rom cubic */
        int a = -s0 + 3 * s1 - 3 * s2 + s3, b = 2 * s0 - 5 * s1 + 4 * s2 - s3, c = s2 - s0;
        long long u = t;
        long long r = 2LL * s1 * 65536 + (long long)c * u * 256 + (long long)b * u * u + (long long)a * u * u * u / 256;
        out = (int)(r / (2 * 65536));
    }
    return sclamp16(out) & ~1;
}

static int gaussian_interpolate(const DspVoice *v) {
    if (dsp_interp_mode != DSP_INTERP_GAUSS) return alt_interpolate(v);
    int offset = (v->gaussianOffset >> 4) & 0xFF;
    const int16_t *forward = gauss + 255 - offset;
    const int16_t *reverse = gauss + offset;
    offset = (v->bufferOffset + (v->gaussianOffset >> 12)) % 12;
    int out;
    out  = forward[0] * v->buffer[offset] >> 11;   if (++offset >= 12) offset = 0;
    out += forward[256] * v->buffer[offset] >> 11; if (++offset >= 12) offset = 0;
    out += reverse[256] * v->buffer[offset] >> 11; if (++offset >= 12) offset = 0;
    out = (int16_t)out;
    out += reverse[0] * v->buffer[offset] >> 11;
    return sclamp16(out) & ~1;
}

/* ------------------------------------------------------------------ voices */
static void voice_output(Dsp *d, DspVoice *v, int ch) {
    int amp = d->latch.output * v->volume[ch] >> 7;
    if (dsp_voice_mute & (1u << (v->index >> 4))) amp = 0;
    d->mainvol.output[ch] = sclamp16(d->mainvol.output[ch] + amp);
    if (v->_echo) d->echo.output[ch] = sclamp16(d->echo.output[ch] + amp);
}

static void voice1(Dsp *d, DspVoice *v) {
    d->brr._address = ((d->brr._bank << 8) + (d->brr._source << 2)) & 0xFFFF;
    d->brr._source = v->source;
}
static void voice2(Dsp *d, DspVoice *v, const uint8_t *ram) {
    int address = d->brr._address;
    if (!v->keyonDelay) address += 2;
    d->brr._nextAddress = ram[address & 0xFFFF] | (ram[(address + 1) & 0xFFFF] << 8);
    d->latch.adsr0 = v->adsr0;
    d->latch.pitch = v->pitch & 0xFF;
}
static void voice3a(Dsp *d, DspVoice *v) { d->latch.pitch |= v->pitch & ~0xFF; }
static void voice3b(Dsp *d, DspVoice *v, const uint8_t *ram) {
    d->brr._byte = ram[(v->brrAddress + v->brrOffset) & 0xFFFF];
    d->brr._header = ram[v->brrAddress & 0xFFFF];
}
static void voice3c(Dsp *d, DspVoice *v) {
    if (v->_modulate) d->latch.pitch = (d->latch.pitch + (((d->latch.output >> 5) * d->latch.pitch) >> 10)) & 0x7FFF;
    if (v->keyonDelay) {
        if (v->keyonDelay == 5) {
            v->brrAddress = d->brr._nextAddress;
            v->brrOffset = 1;
            v->bufferOffset = 0;
            d->brr._header = 0;
        }
        v->envelope = 0;
        v->_envelope = 0;
        v->gaussianOffset = 0;
        v->keyonDelay--;
        if (v->keyonDelay & 3) v->gaussianOffset = 0x4000;
        d->latch.pitch = 0;
    }
    int output = gaussian_interpolate(v);
    if (v->_noise) output = (int16_t)(d->noise.lfsr << 1);
    d->latch.output = (int16_t)((output * v->envelope >> 11) & ~1);
    v->envx = v->envelope >> 4;
    if (d->mainvol.reset || (d->brr._header & 3) == 1) {
        v->envelopeMode = 0;
        v->envelope = 0;
    }
    if (d->sample) {
        if (v->_keyoff) v->envelopeMode = 0;
        if (v->_keyon) { v->keyonDelay = 5; v->envelopeMode = 1; }
    }
    if (!v->keyonDelay) envelope_run(d, v);
}
static void voice3(Dsp *d, DspVoice *v, const uint8_t *ram) { voice3a(d, v); voice3b(d, v, ram); voice3c(d, v); }
static void voice4(Dsp *d, DspVoice *v, const uint8_t *ram) {
    v->_looped = 0;
    if (v->gaussianOffset >= 0x4000) {
        brr_decode(d, v, ram);
        v->brrOffset += 2;
        if (v->brrOffset >= 9) {
            v->brrAddress = (v->brrAddress + 9) & 0xFFFF;
            if (d->brr._header & 1) { v->brrAddress = d->brr._nextAddress; v->_looped = 1; }
            v->brrOffset = 1;
        }
    }
    v->gaussianOffset = (v->gaussianOffset & 0x3FFF) + d->latch.pitch;
    if (v->gaussianOffset > 0x7FFF) v->gaussianOffset = 0x7FFF;
    voice_output(d, v, 0);
}
static void voice5(Dsp *d, DspVoice *v) {
    voice_output(d, v, 1);
    v->_end |= v->_looped;
    if (v->keyonDelay == 5) v->_end = 0;
}
static void voice6(Dsp *d, DspVoice *v) { (void)v; d->latch.outx = (d->latch.output >> 8) & 0xFF; }
static void voice7(Dsp *d, DspVoice *v) {
    uint8_t endx = 0;
    for (int n = 0; n < 8; n++) endx |= (d->voice[n]._end & 1) << n;
    d->registers[0x7C] = endx;
    d->latch.envx = v->envx;
}
static void voice8(Dsp *d, DspVoice *v) { d->registers[v->index | 9] = d->latch.outx; }
static void voice9(Dsp *d, DspVoice *v) { d->registers[v->index | 8] = d->latch.envx; }

/* -------------------------------------------------------------------- echo */
static int calc_fir(const Dsp *d, int ch, int index) {
    int sample = d->echo.history[ch][(d->echo._historyOffset + index + 1) & 7];
    return (sample * d->echo.fir[index]) >> 6;
}
static int echo_output(const Dsp *d, int ch) {
    int16_t m = (int16_t)(d->mainvol.output[ch] * d->mainvol.volume[ch] >> 7);
    int16_t e = (int16_t)(d->echo.input[ch] * d->echo.volume[ch] >> 7);
    return sclamp16(m + e);
}
static void echo_read(Dsp *d, int ch, const uint8_t *ram) {
    int address = (d->echo._address + ch * 2) & 0xFFFF;
    int lo = ram[address], hi = ram[(address + 1) & 0xFFFF];
    int s = (int16_t)((hi << 8) + lo);
    d->echo.history[ch][d->echo._historyOffset] = (int16_t)(s >> 1);
}
static void echo_write(Dsp *d, int ch, uint8_t *ram) {
    if (!d->echo._readonly) {
        int address = (d->echo._address + ch * 2) & 0xFFFF;
        int sample = d->echo.output[ch];
        ram[address] = sample & 0xFF;
        ram[(address + 1) & 0xFFFF] = (sample >> 8) & 0xFF;
    }
    d->echo.output[ch] = 0;
}
static void echo22(Dsp *d, uint8_t *ram) {
    d->echo._historyOffset = (d->echo._historyOffset + 1) & 7;
    d->echo._address = ((d->echo._page << 8) + d->echo._offset) & 0xFFFF;
    echo_read(d, 0, ram);
    d->echo.input[0] = calc_fir(d, 0, 0);
    d->echo.input[1] = calc_fir(d, 1, 0);
}
static void echo23(Dsp *d, uint8_t *ram) {
    d->echo.input[0] += calc_fir(d, 0, 1) + calc_fir(d, 0, 2);
    d->echo.input[1] += calc_fir(d, 1, 1) + calc_fir(d, 1, 2);
    echo_read(d, 1, ram);
}
static void echo24(Dsp *d) {
    d->echo.input[0] += calc_fir(d, 0, 3) + calc_fir(d, 0, 4) + calc_fir(d, 0, 5);
    d->echo.input[1] += calc_fir(d, 1, 3) + calc_fir(d, 1, 4) + calc_fir(d, 1, 5);
}
static void echo25(Dsp *d) {
    int l = d->echo.input[0] + calc_fir(d, 0, 6);
    int r = d->echo.input[1] + calc_fir(d, 1, 6);
    l = (int16_t)l; r = (int16_t)r;
    l += (int16_t)calc_fir(d, 0, 7);
    r += (int16_t)calc_fir(d, 1, 7);
    d->echo.input[0] = sclamp16(l) & ~1;
    d->echo.input[1] = sclamp16(r) & ~1;
}
static void echo26(Dsp *d) {
    d->mainvol.output[0] = echo_output(d, 0);
    int l = d->echo.output[0] + (int16_t)(d->echo.input[0] * d->echo.feedback >> 7);
    int r = d->echo.output[1] + (int16_t)(d->echo.input[1] * d->echo.feedback >> 7);
    d->echo.output[0] = sclamp16(l) & ~1;
    d->echo.output[1] = sclamp16(r) & ~1;
}
static void echo27(Dsp *d) {
    int outl = d->mainvol.output[0];
    int outr = echo_output(d, 1);
    d->mainvol.output[0] = d->mainvol.output[1] = 0;
    if (d->mainvol.mute) outl = outr = 0;
    d->out_l = (int16_t)outl; d->out_r = (int16_t)outr;
    d->sample_ready = 1;
}
static void echo28(Dsp *d) { d->echo._readonly = d->echo.readonly; }
static void echo29(Dsp *d, uint8_t *ram) {
    d->echo._page = d->echo.page;
    if (!d->echo._offset) d->echo._length = d->echo.delay << 11;
    d->echo._offset = (d->echo._offset + 4) & 0xFFFF;
    if (d->echo._offset >= d->echo._length) d->echo._offset = 0;
    echo_write(d, 0, ram);
    d->echo._readonly = d->echo.readonly;
}
static void echo30(Dsp *d, uint8_t *ram) { echo_write(d, 1, ram); }

/* -------------------------------------------------------------------- misc */
static void misc27(Dsp *d) { for (int n = 0; n < 8; n++) d->voice[n]._modulate = d->voice[n].modulate; }
static void misc28(Dsp *d) {
    for (int n = 0; n < 8; n++) { d->voice[n]._noise = d->voice[n].noise; d->voice[n]._echo = d->voice[n].echo; }
    d->brr._bank = d->brr.bank;
}
static void misc29(Dsp *d) {
    d->sample = !d->sample;
    if (d->sample) for (int n = 0; n < 8; n++) d->voice[n]._keylatch &= !d->voice[n]._keyon;
}
static void misc30(Dsp *d) {
    if (d->sample) for (int n = 0; n < 8; n++) { d->voice[n]._keyon = d->voice[n]._keylatch; d->voice[n]._keyoff = d->voice[n].keyoff; }
    counter_tick(d);
    if (counter_poll(d, d->noise.frequency)) {
        int feedback = (d->noise.lfsr << 13) ^ (d->noise.lfsr << 14);
        d->noise.lfsr = (feedback & 0x4000) | (d->noise.lfsr >> 1);
    }
}

/* ------------------------------------------------------------------- ticks */
#define V(n) (&d->voice[n])
void dsp_tick(Dsp *d, uint8_t *ram) {
    switch (d->tickno) {
    case 0:  voice5(d, V(0)); voice2(d, V(1), ram); break;
    case 1:  voice6(d, V(0)); voice3(d, V(1), ram); break;
    case 2:  voice7(d, V(0)); voice4(d, V(1), ram); voice1(d, V(3)); break;
    case 3:  voice8(d, V(0)); voice5(d, V(1)); voice2(d, V(2), ram); break;
    case 4:  voice9(d, V(0)); voice6(d, V(1)); voice3(d, V(2), ram); break;
    case 5:  voice7(d, V(1)); voice4(d, V(2), ram); voice1(d, V(4)); break;
    case 6:  voice8(d, V(1)); voice5(d, V(2)); voice2(d, V(3), ram); break;
    case 7:  voice9(d, V(1)); voice6(d, V(2)); voice3(d, V(3), ram); break;
    case 8:  voice7(d, V(2)); voice4(d, V(3), ram); voice1(d, V(5)); break;
    case 9:  voice8(d, V(2)); voice5(d, V(3)); voice2(d, V(4), ram); break;
    case 10: voice9(d, V(2)); voice6(d, V(3)); voice3(d, V(4), ram); break;
    case 11: voice7(d, V(3)); voice4(d, V(4), ram); voice1(d, V(6)); break;
    case 12: voice8(d, V(3)); voice5(d, V(4)); voice2(d, V(5), ram); break;
    case 13: voice9(d, V(3)); voice6(d, V(4)); voice3(d, V(5), ram); break;
    case 14: voice7(d, V(4)); voice4(d, V(5), ram); voice1(d, V(7)); break;
    case 15: voice8(d, V(4)); voice5(d, V(5)); voice2(d, V(6), ram); break;
    case 16: voice9(d, V(4)); voice6(d, V(5)); voice3(d, V(6), ram); break;
    case 17: voice1(d, V(0)); voice7(d, V(5)); voice4(d, V(6), ram); break;
    case 18: voice8(d, V(5)); voice5(d, V(6)); voice2(d, V(7), ram); break;
    case 19: voice9(d, V(5)); voice6(d, V(6)); voice3(d, V(7), ram); break;
    case 20: voice1(d, V(1)); voice7(d, V(6)); voice4(d, V(7), ram); break;
    case 21: voice8(d, V(6)); voice5(d, V(7)); voice2(d, V(0), ram); break;
    case 22: voice3a(d, V(0)); voice9(d, V(6)); voice6(d, V(7)); echo22(d, ram); break;
    case 23: voice7(d, V(7)); echo23(d, ram); break;
    case 24: voice8(d, V(7)); echo24(d); break;
    case 25: voice3b(d, V(0), ram); voice9(d, V(7)); echo25(d); break;
    case 26: echo26(d); break;
    case 27: misc27(d); echo27(d); break;
    case 28: misc28(d); echo28(d); break;
    case 29: misc29(d); echo29(d, ram); break;
    case 30: misc30(d); voice3c(d, V(0)); echo30(d, ram); break;
    default: voice4(d, V(0), ram); voice1(d, V(2)); break;
    }
    d->tickno = (d->tickno + 1) & 31;
}

/* --------------------------------------------------------------- registers */
uint8_t dsp_read(const Dsp *d, uint8_t addr) { return d->registers[addr & 0x7F]; }

void dsp_write(Dsp *d, uint8_t address, uint8_t data) {
    address &= 0x7F;
    d->registers[address] = data;
    int n = (address >> 4) & 7;
    switch (address) {
    case 0x0C: d->mainvol.volume[0] = (int8_t)data; break;
    case 0x1C: d->mainvol.volume[1] = (int8_t)data; break;
    case 0x2C: d->echo.volume[0] = (int8_t)data; break;
    case 0x3C: d->echo.volume[1] = (int8_t)data; break;
    case 0x4C:
        for (int i = 0; i < 8; i++) { d->voice[i].keyon = (data >> i) & 1; d->voice[i]._keylatch = (data >> i) & 1; }
        break;
    case 0x5C: for (int i = 0; i < 8; i++) d->voice[i].keyoff = (data >> i) & 1; break;
    case 0x6C:
        d->noise.frequency = data & 0x1F;
        d->echo.readonly = (data >> 5) & 1;
        d->mainvol.mute = (data >> 6) & 1;
        d->mainvol.reset = (data >> 7) & 1;
        break;
    case 0x7C:
        for (int i = 0; i < 8; i++) d->voice[i]._end = 0;
        d->registers[0x7C] = 0;
        break;
    case 0x0D: d->echo.feedback = (int8_t)data; break;
    case 0x2D:
        for (int i = 0; i < 8; i++) d->voice[i].modulate = (data >> i) & 1;
        d->voice[0].modulate = 0;
        break;
    case 0x3D: for (int i = 0; i < 8; i++) d->voice[i].noise = (data >> i) & 1; break;
    case 0x4D: for (int i = 0; i < 8; i++) d->voice[i].echo = (data >> i) & 1; break;
    case 0x5D: d->brr.bank = data; break;
    case 0x6D: d->echo.page = data; break;
    case 0x7D: d->echo.delay = data & 15; break;
    default: break;
    }
    switch (address & 15) {
    case 0x00: d->voice[n].volume[0] = (int8_t)data; break;
    case 0x01: d->voice[n].volume[1] = (int8_t)data; break;
    case 0x02: d->voice[n].pitch = (d->voice[n].pitch & 0x3F00) | data; break;
    case 0x03: d->voice[n].pitch = (d->voice[n].pitch & 0x00FF) | ((data & 0x3F) << 8); break;
    case 0x04: d->voice[n].source = data; break;
    case 0x05: d->voice[n].adsr0 = data; break;
    case 0x06: d->voice[n].adsr1 = data; break;
    case 0x07: d->voice[n].gain = data; break;
    case 0x08: d->latch.envx = data; break;
    case 0x09: d->latch.outx = data; break;
    case 0x0F: d->echo.fir[n] = (int8_t)data; break;
    default: break;
    }
}

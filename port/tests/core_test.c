/* Tests of the core's state validation (used before a save state is accepted). No ROM needed. */
#include "snes.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t rom[0x8000];

int main(void) {
    static Snes s;
    snes_init(&s, rom, sizeof rom);
    assert(snes_validate(&s));
    Snes *c = malloc(sizeof *c);
    #define BAD(field, value) do { memcpy(c, &s, sizeof s); c->field = (value); assert(!snes_validate(c)); } while (0)
    BAD(apu_state, 3); BAD(apu_state, -1); BAD(audio_n, 5000); BAD(audio_n, -2); BAD(scanline, 9999);
    BAD(dsp.tickno, 32); BAD(dsp.voice[3].bufferOffset, 12); BAD(dsp.voice[7].brrOffset, 99);
    free(c);

    printf("core test: ok\n");
    return 0;
}

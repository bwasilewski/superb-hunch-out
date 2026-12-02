/* Tests of the core's state validation (used before a save state is accepted) and of the NMI flag's lifetime. No ROM needed:
   a blank 32 KiB "ROM" makes the CPU spin on BRK, which is enough to watch the bus registers. */
#include "snes.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t rom[0x8000];
static int seen_at_line0 = -1, seen_in_vblank = -1;
static int fake_step(Snes *s) {                 /* stands in for the CPU: only looks at what the front of each line sees */
    if (s->scanline == 0 && seen_at_line0 < 0) seen_at_line0 = s->nmi_flag;
    if (s->scanline == 230) seen_in_vblank = s->nmi_flag;
    s->cpu.cycles += 2;
    return 2;
}

int main(void) {
    static Snes s;
    snes_init(&s, rom, sizeof rom);
    assert(snes_validate(&s));
    Snes *c = malloc(sizeof *c);
    #define BAD(field, value) do { memcpy(c, &s, sizeof s); c->field = (value); assert(!snes_validate(c)); } while (0)
    BAD(apu_state, 3); BAD(apu_state, -1); BAD(audio_n, 5000); BAD(audio_n, -2); BAD(scanline, 9999);
    BAD(dsp.tickno, 32); BAD(dsp.voice[3].bufferOffset, 12); BAD(dsp.voice[7].brrOffset, 99);
    free(c);

    /* RDNMI is set in vblank and gone again by the start of the next frame, even if the game never read $4210 */
    s.step = fake_step;
    snes_run_frame(&s);
    assert(seen_at_line0 == 0);
    assert(seen_in_vblank == 1);
    assert(s.nmi_flag);                          /* still up at the end of the frame */
    seen_at_line0 = -1;
    snes_run_frame(&s);
    assert(seen_at_line0 == 0);                  /* cleared when the new frame began */
    printf("core test: ok\n");
    return 0;
}

/* Turbo and macro test (pure logic, no SDL, no ROM). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "turbo.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)
enum { Y = 0x4000, B = 0x8000, A = 0x0080, UP = 0x0800, START = 0x1000 };

static char tmp[] = "/tmp/spo_turbo_test_XXXXXX";

static void write_file(const char *txt) { FILE *f = fopen(tmp, "w"); fputs(txt, f); fclose(f); }

int main(void) {
    int fd = mkstemp(tmp); if (fd < 0) return 2; close(fd);

    /* defaults: nothing is touched */
    turbo_init("/nonexistent/turbo.cfg");
    CHECK(!turbo_cfg.enabled && turbo_cfg.rate == 3 && turbo_cfg.mask == (Y | B), "bad defaults");
    for (int i = 0; i < 20; i++) CHECK(turbo_frame(B | UP) == (B | UP), "turbo off must pass input through");
    CHECK(!turbo_assisted(), "defaults are not assisted");

    /* turbo: pressed 3 frames, released 3, pressed 3 ...; a button not in the set is untouched; pressing starts "on" */
    turbo_init("/nonexistent/turbo.cfg");
    turbo_cfg.enabled = 1; turbo_cfg.rate = 3; turbo_cfg.mask = B;
    int expect[12] = { 1, 1, 1, 0, 0, 0, 1, 1, 1, 0, 0, 0 };
    for (int i = 0; i < 12; i++) {
        uint16_t o = turbo_frame(B | A);
        CHECK(!!(o & B) == expect[i], "frame %d: B should be %d", i, expect[i]);
        CHECK(o & A, "frame %d: A must not be turbo'd", i);
    }
    turbo_frame(0); turbo_frame(0);                                           /* release restarts the pattern */
    CHECK(turbo_frame(B) & B, "a fresh press must start pressed");
    CHECK(turbo_assisted(), "turbo on is assisted");
    turbo_cfg.rate = 1;
    turbo_frame(0);
    int seq = 0; for (int i = 0; i < 6; i++) seq = seq << 1 | !!(turbo_frame(B) & B);
    CHECK(seq == 0x2A, "rate 1 should alternate every frame (got %02x)", seq);

    /* toggle action is edge triggered */
    turbo_init("/nonexistent/turbo.cfg");
    turbo_actions(1, 0, 0); turbo_actions(1, 0, 0); turbo_actions(1, 0, 0);
    CHECK(turbo_cfg.enabled == 1, "holding the toggle must flip once");
    CHECK(turbo_message() && !turbo_message(), "message is returned once");
    turbo_actions(0, 0, 0); turbo_actions(1, 0, 0);
    CHECK(turbo_cfg.enabled == 0, "second press turns it off");

    /* macro: record, trim, play back OR'd with the live pad */
    turbo_init(tmp);                       /* an empty, valid file path so saves work */
    turbo_actions(0, 1, 0);
    CHECK(turbo_recording(), "recording should start");
    uint16_t script[] = { 0, 0, B, B, B, 0, Y | UP, 0, 0, 0 };
    for (unsigned i = 0; i < sizeof script / 2; i++) turbo_frame(script[i]);
    turbo_actions(0, 0, 0); turbo_actions(0, 1, 0);
    CHECK(!turbo_recording(), "recording should stop");
    CHECK(turbo_macro_frames() == 5, "idle frames at both ends are trimmed (got %d)", turbo_macro_frames());
    turbo_actions(0, 0, 0); turbo_actions(0, 0, 1);
    CHECK(turbo_playing() && turbo_assisted(), "playing starts");
    uint16_t want[] = { B, B, B, 0, Y | UP };
    for (int i = 0; i < 5; i++) { uint16_t o = turbo_frame(i == 1 ? START : 0); CHECK(o == (want[i] | (i == 1 ? START : 0)), "playback frame %d: %04x", i, o); }
    CHECK(!turbo_playing(), "playback ends by itself");
    CHECK(turbo_frame(0) == 0, "no output after playback");

    /* it was saved, and loads back */
    turbo_cfg.mask = Y; turbo_cfg.rate = 5; turbo_cfg.enabled = 1; turbo_save();
    turbo_init(tmp);
    CHECK(turbo_macro_frames() == 5 && turbo_cfg.mask == Y && turbo_cfg.rate == 5 && turbo_cfg.enabled, "config did not round-trip");
    turbo_actions(0, 0, 1);
    uint16_t o0 = turbo_frame(0);
    CHECK(o0 == B || o0 == 0, "loaded macro plays (%04x)", o0);            /* B first frame; Y-turbo is irrelevant to B */
    CHECK(o0 == B, "first loaded macro frame is B (%04x)", o0);

    /* recording nothing keeps the old macro; clearing works */
    turbo_reset();
    turbo_actions(0, 0, 0); turbo_actions(0, 1, 0); turbo_frame(0); turbo_frame(0); turbo_actions(0, 0, 0); turbo_actions(0, 1, 0);
    CHECK(turbo_macro_frames() == 5, "an empty recording must not replace the macro");
    turbo_macro_clear();
    CHECK(turbo_macro_frames() == 0, "clear");
    turbo_actions(0, 0, 0); turbo_actions(0, 0, 1);
    CHECK(!turbo_playing(), "nothing to play");

    /* the length limit */
    turbo_init(tmp);
    turbo_actions(0, 1, 0);
    for (int i = 0; i < MACRO_MAX_FRAMES + 100; i++) turbo_frame(A);
    CHECK(!turbo_recording() && turbo_macro_frames() == MACRO_MAX_FRAMES, "recording stops at the limit (%d)", turbo_macro_frames());

    /* bad config lines are rejected, good ones kept */
    write_file("enabled = maybe\nrate = 99\nbuttons = b nonsense\nbuttons = start up\nmacro = 8000*2 zz\n");
    turbo_init(tmp);
    CHECK(!turbo_cfg.enabled && turbo_cfg.rate == 3, "bad values must be ignored");
    CHECK(turbo_cfg.mask == (START | UP), "good buttons line must apply (%04x)", turbo_cfg.mask);
    CHECK(turbo_macro_frames() == 0, "a bad macro line must be ignored");
    write_file("macro = 8000*2 0000*1 4000*3\n");
    turbo_init(tmp);
    CHECK(turbo_macro_frames() == 6, "macro parse (%d)", turbo_macro_frames());

    CHECK(!strcmp(turbo_mask_name(Y | B), "Y B") && !strcmp(turbo_mask_name(START), "CUSTOM"), "mask names");
    unlink(tmp);
    printf(fails ? "turbo test: %d FAILED\n" : "turbo test: ok\n", fails);
    return fails ? 1 : 0;
}

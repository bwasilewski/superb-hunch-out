/* Audio options (~/.config/spo/audio.cfg). With the defaults the sound is exactly what the emulated chip produces.
 *
 *     volume = 100            0-100 master volume
 *     interpolation = gauss   gauss (the real chip) | linear | cubic
 *     lowpass = off           off | soft | medium | strong
 *     stereo_width = 100      0 (mono) .. 200; 100 = original
 *     mute_voices = 00        hex mask of the eight DSP voices to silence (debugging aid)
 */
#ifndef SPO_AUDIO_H
#define SPO_AUDIO_H
#include <stdint.h>

typedef struct { int volume, interp, lowpass, width; unsigned mute_voices; } AudioSettings;
extern AudioSettings audio_cfg;

enum { LOWPASS_OFF, LOWPASS_SOFT, LOWPASS_MEDIUM, LOWPASS_STRONG, LOWPASS_COUNT };

void audio_init(const char *path);              /* defaults, then the file (NULL = standard location) */
void audio_save(void);
void audio_apply(void);                         /* push the settings that live in the emulator (interpolation, voice mutes) */
const char *audio_interp_name(int i);
const char *audio_lowpass_name(int i);

/* Post-process 'n' interleaved stereo frames in place. A no-op with the default settings. */
void audio_process(int16_t *buf, int n);
void audio_reset_filter(void);                  /* forget the low-pass history (after a seek, a state load, ...) */

#endif

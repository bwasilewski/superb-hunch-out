/* Rewind: a history of machine states, one per frame, stored as run-length-compressed XOR deltas between
 * consecutive states. Memory is small because most of the machine is unchanged from one frame to the next,
 * and stepping back is just applying the newest delta again (XOR undoes itself).
 */
#ifndef SPO_REWIND_H
#define SPO_REWIND_H
#include <stddef.h>

/* Set the size of one machine state in bytes (once, before anything else). */
void rewind_init(size_t state_size);

/* How much history to keep, in seconds of play (60 frames each); 0 turns rewind off and frees the memory.
   Changing the value keeps the newest frames that still fit. */
void rewind_configure(int seconds);

/* Forget all history (after loading a state, say). */
void rewind_reset(void);

/* Add the machine state as it is now (call once per frame, before the frame runs). */
void rewind_record(const void *state);

/* Step back up to 'frames' frames. Writes the earlier state to 'out' and returns how many frames it
   actually went back (0 if there is no history). */
int rewind_step(void *out, int frames);

int rewind_frames_available(void);
size_t rewind_bytes_used(void);

#endif

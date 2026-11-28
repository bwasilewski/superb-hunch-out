/* Picture filters. Each turns the emulator's frame into a larger buffer that the GPU then scales to
 * the window; the pre-scale factor is what keeps the result crisp ("sharp") or lets scanlines and the
 * phosphor mask line up with real pixels.
 */
#ifndef SPO_FILTER_H
#define SPO_FILTER_H
#include <stdint.h>
#include "settings.h"

int filter_factor(int filter);               /* output is (w * factor) x (h * factor) pixels */
int filter_gpu_linear(int filter);           /* whether the GPU should scale the result with linear filtering */
void filter_apply(int filter, const uint32_t *src, int w, int h, uint32_t *dst);

#endif

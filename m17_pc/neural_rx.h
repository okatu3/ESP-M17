#pragma once
/* Neural receive voice: Codec 2 3200 frames are synthesized by FARGAN (M17-Project/Codec2-mod-neural) instead of the
 * classic sinusoidal decoder. Only the receiver changes, the bitstream is the same. FARGAN gives 16 kHz; it is
 * band-limited and decimated to the 8 kHz of the rest of m17_pc. Built only when the CMake finds Codec2-mod-neural
 * (M17_NEURAL); otherwise nr_available() is false and m17_pc plays the classic Codec 2 voice. */
#include <stdbool.h>
#include <stdint.h>

bool nr_available(void);                        /* compiled in and created */
void nr_reset(void);                            /* start of a call, or when switched on */
void nr_decode(int16_t pcm[160], const uint8_t bits[8]);   /* one 20 ms Codec 2 3200 frame -> 160 samples, 8 kHz */

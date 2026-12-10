#pragma once
#include <stdint.h>
int shim_puncture(const uint8_t *in, int n, int pat, uint8_t *out);
void shim_depuncture(const uint16_t *in, int n_full, int pat, uint16_t *out);
uint8_t shim_rand_bit(int i);
int8_t shim_sym_of_dibit(int d);
typedef struct {
    int type;               /* m17_frame_t */
    uint16_t soft[368];
} shim_frame_t;
int shim_demod(const int16_t *x, int n, shim_frame_t *out, int max);
int shim_mod(const int8_t *sym, int n, float peak, int16_t *out);

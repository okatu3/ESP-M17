/* Builds the ESP-M17 core into the conformance adapter and exposes the steps that m17_rf.c keeps static
 * (puncturing, randomizer bit, dibit map), so the adapter calls the implementation's own code, not a copy. */
#include "../../../m17_modem/core/m17_rf.c"
#include "shim.h"

int shim_puncture(const uint8_t *in, int n, int pat, uint8_t *out)
{
    return pat == 1 ? puncture(in, n, m17_p1, 61, out) : puncture(in, n, m17_p2, 12, out);
}

void shim_depuncture(const uint16_t *in, int n_full, int pat, uint16_t *out)
{
    if (pat == 1) depuncture(in, n_full, m17_p1, 61, out);
    else depuncture(in, n_full, m17_p2, 12, out);
}

uint8_t shim_rand_bit(int i) { return rand_bit(i); }
int8_t shim_sym_of_dibit(int d) { return SYM_OF_DIBIT[d & 3]; }

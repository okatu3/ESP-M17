#include "../../../m17_modem/core/m17_modem.c"
#include "shim.h"

typedef struct {
    shim_frame_t *out;
    int n, max;
} collect_t;

static void on_frame(void *ctx, const m17_sync_info_t *info, const uint16_t *soft)
{
    collect_t *c = ctx;
    if (c->n >= c->max) return;
    shim_frame_t *f = &c->out[c->n++];
    f->type = (int)info->type;
    if (soft) memcpy(f->soft, soft, sizeof(f->soft));
}

/* Runs the receiver of m17_modem (48 kHz int16) over a whole buffer, as the radios feed it, and keeps every frame. */
int shim_demod(const int16_t *x, int n, shim_frame_t *out, int max)
{
    static m17_demod_t d;
    collect_t c = { out, 0, max };
    m17_demod_init(&d, on_frame, &c);
    for (int i = 0; i < n; i += 480) m17_demod_push(&d, x + i, (n - i) < 480 ? n - i : 480);
    return c.n;
}

/* Symbols -> the modulator of m17_modem (48 kHz int16). */
int shim_mod(const int8_t *sym, int n, float peak, int16_t *out)
{
    static m17_mod_t m;
    m17_mod_init(&m, peak);
    return m17_mod(&m, sym, n, out);
}

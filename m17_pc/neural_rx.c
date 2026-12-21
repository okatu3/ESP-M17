#include "neural_rx.h"

#ifdef M17_NEURAL
#include <math.h>
#include <string.h>

#include <c2fargan.h>

/* 16 kHz -> 8 kHz: Kaiser-windowed sinc low-pass, cut-off 3.6 kHz, about 70 dB down from 3.9 kHz */
#define NR_TAPS 127

static c2f_decoder *s_dec;
static float s_h[NR_TAPS];
static float s_x[NR_TAPS - 1 + C2F_SAMPLES_PER_FRAME];   /* history + one frame at 16 kHz */

static double bessel_i0(double x)
{
    double s = 1.0, t = 1.0;
    for (int k = 1; k < 40; ++k) {
        t *= (x / (2.0 * k)) * (x / (2.0 * k));
        s += t;
    }
    return s;
}

static void make_filter(void)
{
    const double fc = 3600.0 / 16000.0, beta = 7.0, m = (NR_TAPS - 1) / 2.0;
    double sum = 0;
    for (int i = 0; i < NR_TAPS; ++i) {
        double n = i - m, r = n / m;
        double sinc = n == 0 ? 2.0 * fc : sin(2.0 * M_PI * fc * n) / (M_PI * n);
        double w = bessel_i0(beta * sqrt(1.0 - r * r)) / bessel_i0(beta);
        s_h[i] = (float)(sinc * w);
        sum += s_h[i];
    }
    for (int i = 0; i < NR_TAPS; ++i) {
        s_h[i] = (float)(s_h[i] / sum);   /* unity gain at DC */
    }
}

bool nr_available(void)
{
    static bool done;
    if (!done) {
        done = true;
        make_filter();
        s_dec = c2f_create();
    }
    return s_dec != NULL;
}

void nr_reset(void)
{
    if (nr_available()) {
        c2f_reset(s_dec);
        memset(s_x, 0, sizeof(s_x));
    }
}

void nr_decode(int16_t pcm[160], const uint8_t bits[8])
{
    if (!nr_available()) {
        memset(pcm, 0, 160 * sizeof(int16_t));
        return;
    }
    float *in = s_x + NR_TAPS - 1;
    c2f_decode_float(s_dec, in, bits);
    for (int o = 0; o < 160; ++o) {
        const float *x = s_x + 2 * o;      /* window ends at in[2 * o] */
        float acc = 0;
        for (int k = 0; k < NR_TAPS; ++k) {
            acc += s_h[k] * x[NR_TAPS - 1 - k];
        }
        float v = floorf(0.5f + 32768.0f * acc);
        pcm[o] = (int16_t)(v > 32767.0f ? 32767.0f : (v < -32768.0f ? -32768.0f : v));
    }
    memmove(s_x, s_x + C2F_SAMPLES_PER_FRAME, (NR_TAPS - 1) * sizeof(float));
}

#else

bool nr_available(void)
{
    return false;
}

void nr_reset(void)
{
}

void nr_decode(int16_t pcm[160], const uint8_t bits[8])
{
    for (int i = 0; i < 160; ++i) {
        pcm[i] = 0;
    }
    (void)bits;
}

#endif

#include "m17_packet.h"

#include <string.h>

#include "m17.h"        /* m17_crc() of m17_pc */

bool m17_lsf_is_packet(const uint8_t lsf[30])
{
    return (lsf[13] & 1) == 0;
}

int m17_pkt_build(uint8_t type, const uint8_t *data, int n, uint8_t out[M17_PKT_MAX])
{
    if (n < 0 || n + 3 > M17_PKT_MAX) {
        return -1;
    }
    out[0] = type;
    if (n) {
        memcpy(out + 1, data, (size_t)n);
    }
    uint16_t crc = m17_crc(out, (size_t)n + 1);
    out[n + 1] = (uint8_t)(crc >> 8);
    out[n + 2] = (uint8_t)crc;
    return n + 3;
}

int m17_pkt_frames(int pkt_len)
{
    return (pkt_len + 24) / 25;
}

void m17_pkt_frame(const uint8_t *pkt, int pkt_len, int i, uint8_t data[25], int *n, bool *last)
{
    int off = 25 * i, k = pkt_len - off;
    if (k > 25) {
        k = 25;
    }
    memset(data, 0, 25);
    memcpy(data, pkt + off, (size_t)k);
    *last = off + k >= pkt_len;
    *n = *last ? k : i;
}

void m17_pkt_rx_reset(m17_pkt_rx_t *r)
{
    memset(r, 0, sizeof(*r));
}

int m17_pkt_rx_push(m17_pkt_rx_t *r, const uint8_t data[25], int n, bool last)
{
    if (r->next >= M17_PKT_FRAMES || (!last && n != r->next)) {
        r->bad = true;
    }
    if (r->bad) {
        return last ? -1 : 0;
    }
    int k = last ? n : 25;
    if (k < 1 || k > 25) {
        r->bad = true;
        return last ? -1 : 0;
    }
    memcpy(r->buf + r->len, data, (size_t)k);
    r->len += k;
    r->next++;
    if (!last) {
        return 0;
    }
    if (r->len < 3 || m17_crc(r->buf, (size_t)r->len) != 0) {
        return -1;
    }
    return r->len;
}

bool m17_pkt_sms_text(const uint8_t *pkt, int pkt_len, char *text, size_t size)
{
    if (pkt_len < 3 || pkt[0] != M17_PKT_TYPE_SMS || size == 0) {
        return false;
    }
    size_t k = 0;
    for (int i = 1; i < pkt_len - 2 && pkt[i] && k + 1 < size; ++i) {
        text[k++] = (char)pkt[i];
    }
    text[k] = 0;
    return true;
}

/* ---------------------------------------------------------------- KISS */
static int put_esc(uint8_t b, uint8_t *out)
{
    if (b == KISS_FEND) {
        out[0] = KISS_FESC;
        out[1] = 0xDC;
        return 2;
    }
    if (b == KISS_FESC) {
        out[0] = KISS_FESC;
        out[1] = 0xDD;
        return 2;
    }
    out[0] = b;
    return 1;
}

int kiss_encode(uint8_t port, uint8_t cmd, const uint8_t *body, int n, uint8_t *out)
{
    int k = 0;
    out[k++] = KISS_FEND;
    k += put_esc((uint8_t)((port << 4) | (cmd & 0x0F)), out + k);
    for (int i = 0; i < n; ++i) {
        k += put_esc(body[i], out + k);
    }
    out[k++] = KISS_FEND;
    return k;
}

void kiss_dec_init(kiss_dec_t *d)
{
    memset(d, 0, sizeof(*d));
}

int kiss_dec_byte(kiss_dec_t *d, uint8_t b)
{
    if (b == KISS_FEND) {
        int n = (d->in && !d->over) ? d->n : 0;
        d->n = 0;
        d->esc = d->over = false;
        d->in = true;
        return n;                         /* FEND FEND (empty) gives 0 */
    }
    if (!d->in) {
        return 0;
    }
    if (d->esc) {
        d->esc = false;
        b = b == 0xDC ? KISS_FEND : (b == 0xDD ? KISS_FESC : b);
    } else if (b == KISS_FESC) {
        d->esc = true;
        return 0;
    }
    if (d->n < KISS_MAX) {
        d->buf[d->n++] = b;
    } else {
        d->over = true;                   /* too long: dropped at the next FEND */
    }
    return 0;
}

void kiss_stream_pack(const uint8_t lich6[6], uint16_t fn, bool last, const uint8_t payload[16], uint8_t out[26])
{
    memcpy(out, lich6, 6);
    uint16_t f = (uint16_t)((fn & 0x7FFF) | (last ? 0x8000 : 0));
    out[6] = (uint8_t)(f >> 8);
    out[7] = (uint8_t)f;
    memcpy(out + 8, payload, 16);
    uint16_t crc = m17_crc(out + 6, 18);
    out[24] = (uint8_t)(crc >> 8);
    out[25] = (uint8_t)crc;
}

bool kiss_stream_unpack(const uint8_t in[26], uint8_t lich6[6], uint16_t *fn, bool *last, uint8_t payload[16])
{
    if (m17_crc(in + 6, 20) != 0) {
        return false;
    }
    memcpy(lich6, in, 6);
    uint16_t f = (uint16_t)((in[6] << 8) | in[7]);
    *fn = f & 0x7FFF;
    *last = (f & 0x8000) != 0;
    memcpy(payload, in + 8, 16);
    return true;
}

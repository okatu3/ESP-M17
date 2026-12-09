#pragma once
/* M17 packet mode and the M17 KISS protocol. Pure C, no allocation; shared by m17_pc and the ESP32-A1S modem.
 *
 * Packet ("superframe"): type (1 byte here: 0x00 raw, 0x05 SMS, ...) + data + M17 CRC (2 bytes, over type and data),
 * at most 825 bytes, sent after an LSF whose TYPE has the packet bit (bit 0 = 0), in frames of 25 bytes
 * (m17_rf_packet_frame): frames 0..31, the last one carries the number of bytes used in it.
 * SMS: UTF-8 text; we send it with a closing NUL (as other M17 software does) and accept it with or without.
 *
 * KISS (M17 spec, "KISS Protocol"): FEND 0xC0, FESC 0xDB, TFEND 0xDC, TFESC 0xDD; type byte = port << 4 | command.
 *   port 0  basic packet: type + data (no CRC); the TNC makes the LSF (broadcast, from the TNC's callsign)
 *   port 1  full packet:  LSF (30) + type + data + CRC
 *   port 2  stream: LSF (30) to start, then 26-byte frames: LICH (6: 5 LSF bytes, counter << 5) | FN with EOS bit
 *           (2, big endian) | payload (16) | CRC over FN and payload (2, big endian). A 0-byte frame = signal lost.
 *   commands: 0 data, 1 TX delay (10 ms units), 2 persistence, 5 full duplex. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define M17_PKT_MAX        825          /* type + data + CRC */
#define M17_PKT_FRAMES     33
#define M17_PKT_TYPE_RAW   0x00
#define M17_PKT_TYPE_SMS   0x05

/* LSF TYPE field (bytes 12..13) */
#define M17_LSF_TYPE_PACKET 0x0000u     /* packet mode, data type 0, CAN 0 */
bool m17_lsf_is_packet(const uint8_t lsf[30]);

/* type + data -> superframe with CRC; returns its length or -1 (too long) */
int m17_pkt_build(uint8_t type, const uint8_t *data, int n, uint8_t out[M17_PKT_MAX]);
int m17_pkt_frames(int pkt_len);                                 /* number of 25-byte frames */
/* frame i of the superframe: data (25 bytes, zero padded), *n and *last for m17_rf_packet_frame */
void m17_pkt_frame(const uint8_t *pkt, int pkt_len, int i, uint8_t data[25], int *n, bool *last);

/* receiver: put the frames in order; done when the last arrives */
typedef struct {
    uint8_t buf[M17_PKT_FRAMES * 25];
    int next;                    /* frame index expected */
    int len;                     /* bytes so far */
    bool bad;                    /* a frame was missing or out of order */
} m17_pkt_rx_t;

void m17_pkt_rx_reset(m17_pkt_rx_t *r);
/* returns 0 = more to come, >0 = whole packet length with good CRC (in r->buf), -1 = broken (lost frame or CRC) */
int m17_pkt_rx_push(m17_pkt_rx_t *r, const uint8_t data[25], int n, bool last);

/* SMS text out of a received packet (type 0x05): copies at most size-1 bytes, stops at NUL; false if not SMS */
bool m17_pkt_sms_text(const uint8_t *pkt, int pkt_len, char *text, size_t size);

/* ---- KISS */
#define KISS_FEND 0xC0
#define KISS_FESC 0xDB
#define KISS_PORT_BASIC  0
#define KISS_PORT_FULL   1
#define KISS_PORT_STREAM 2
#define KISS_MAX         (30 + M17_PKT_MAX + 1)   /* largest unescaped body: header byte + LSF + packet */

/* encode one frame: FEND, header, escaped body, FEND. Returns bytes written (out needs 2 * n + 4) */
int kiss_encode(uint8_t port, uint8_t cmd, const uint8_t *body, int n, uint8_t *out);

typedef struct {
    uint8_t buf[KISS_MAX];
    int n;
    bool esc, in, over;
} kiss_dec_t;

void kiss_dec_init(kiss_dec_t *d);
/* feed one byte; returns the length of a finished frame (header byte at buf[0], body after it) or 0 */
int kiss_dec_byte(kiss_dec_t *d, uint8_t b);

/* stream frames of KISS port 2 (26 bytes) */
void kiss_stream_pack(const uint8_t lich6[6], uint16_t fn, bool last, const uint8_t payload[16], uint8_t out[26]);
/* false if the CRC is wrong */
bool kiss_stream_unpack(const uint8_t in[26], uint8_t lich6[6], uint16_t *fn, bool *last, uint8_t payload[16]);

#include "decoder.h"

#include <stdio.h>
#include <string.h>

#include "sniff_proto.h"

enum { ST_IDLE, ST_ADDR, ST_DATA };

void decoder_init(decoder_t *d, seg_cb_t cb, void *ctx) {
    memset(d, 0, sizeof *d);
    d->cb = cb;
    d->ctx = ctx;
}

void decoder_reset(decoder_t *d) {
    decoder_init(d, d->cb, d->ctx);
}

static void finish(decoder_t *d, uint8_t end) {
    d->cur.end = end;
    if (d->cb) d->cb(&d->cur, d->ctx);
}

void decoder_feed(decoder_t *d, uint32_t w, uint32_t now_ms) {
    if (w == CAP_START || w == CAP_STOP) {
        if (d->state == ST_ADDR) d->n_empty++;
        else if (d->state == ST_DATA) finish(d, w == CAP_START ? SEG_END_RESTART : SEG_END_STOP);

        if (w == CAP_START) {
            memset(&d->cur, 0, sizeof d->cur);
            d->cur.t_ms = now_ms;
            d->state = ST_ADDR;
        } else {
            d->state = ST_IDLE;
        }
        return;
    }
    if (!cap_is_data(w)) {
        d->n_bad++;
        return;
    }

    uint8_t b = cap_byte(w);
    bool nack = cap_nack(w);
    switch (d->state) {
    case ST_IDLE:
        d->n_orphan++;
        break;
    case ST_ADDR:
        d->cur.addr = b >> 1;
        d->cur.read = b & 1;
        d->cur.addr_nack = nack;
        d->state = ST_DATA;
        break;
    case ST_DATA: {
        uint16_t i = d->cur.nbytes;
        if (i < SEG_MAX_BYTES) d->cur.data[i] = b;
        if (i < 32 && nack) d->cur.nack_mask |= 1u << i;
        if (i < UINT16_MAX) d->cur.nbytes++;
        break;
    }
    }
}

bool seg_byte_is_error_nack(const seg_t *s, unsigned i) {
    if (i >= 32 || !(s->nack_mask & (1u << i))) return false;
    // 読み出しでは、マスターが最後のバイトに NACK を返して終わるのが正常
    if (s->read && i + 1 == s->nbytes) return false;
    return true;
}

int seg_format(const seg_t *s, char *buf, size_t len) {
    size_t n = 0;
#define PUT(...)                                                          \
    do {                                                                  \
        if (n < len) {                                                    \
            int r_ = snprintf(buf + n, len - n, __VA_ARGS__);             \
            if (r_ > 0) n += (size_t)r_;                                  \
        }                                                                 \
    } while (0)

    PUT("%6lu.%03lu  0x%02X %c ", (unsigned long)(s->t_ms / 1000),
        (unsigned long)(s->t_ms % 1000), s->addr, s->read ? 'R' : 'W');
    if (s->addr_nack) {
        PUT(" NACK");
    } else {
        unsigned shown = s->nbytes < SEG_MAX_BYTES ? s->nbytes : SEG_MAX_BYTES;
        for (unsigned i = 0; i < shown; i++)
            PUT(" %02X%s", s->data[i], seg_byte_is_error_nack(s, i) ? "!" : "");
        if (s->nbytes > shown) PUT(" ...(+%u)", (unsigned)(s->nbytes - shown));
    }
    PUT("  %s", s->end == SEG_END_RESTART ? "Sr" : "P");
#undef PUT
    if (n >= len && len) n = len - 1;
    return (int)n;
}

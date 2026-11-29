/*
 * filter.h - content pre-filters selected by frame flags: the x86 branch
 * filter (x86.h, LZR_FLAG_X86) and the 16-bit delta filter (LZR_FLAG_DELTA16).
 *
 * Delta16 (FORMAT.md section 8.2): the content is read as little-endian
 * 16-bit words w[0], w[1], ... from content offset 0; the filtered stream
 * holds d[k] = (w[k] - w[k-1]) mod 2^16 with w[-1] = 0. A final odd byte
 * passes unchanged. Sampled 16-bit data (medical images, audio, sensor
 * logs) becomes small residuals that the LZ and entropy stages code well:
 * Silesia x-ray +9.5% and mr +7.2% at level 11, but other data usually
 * gets worse, so encoders pick it per frame (lzr_detect_delta16).
 *
 * Both filters stream through the same interface: flt_run() passes the
 * final bytes to a sink, holding back at most 4 bytes (x86: a partial
 * operand; delta16: an odd byte), and flt_finish() releases them.
 */
#ifndef LZRANS_FILTER_H
#define LZRANS_FILTER_H
#include "x86.h"

#define FLT_NONE    0
#define FLT_X86     1
#define FLT_DELTA16 2

typedef struct {
    int kind;          /* FLT_* */
    lzr_x86 x86;
    uint16_t prev;     /* delta16: last content word */
    uint8_t hold;      /* delta16: pending odd byte */
    unsigned nhold;
} lzr_filt;

/* In place over whole words: forward (decode 0) or inverse (decode 1). */
static inline void delta16_words(uint8_t *p, size_t nw, uint16_t *prev, int decode)
{
    uint16_t pv = *prev;
    if (decode) {
        for (size_t i = 0; i < nw; i++) {
            uint16_t w = (uint16_t)(p[2 * i] | p[2 * i + 1] << 8);
            pv = (uint16_t)(pv + w);
            p[2 * i] = (uint8_t)pv; p[2 * i + 1] = (uint8_t)(pv >> 8);
        }
    } else {
        for (size_t i = 0; i < nw; i++) {
            uint16_t w = (uint16_t)(p[2 * i] | p[2 * i + 1] << 8), d = (uint16_t)(w - pv);
            pv = w;
            p[2 * i] = (uint8_t)d; p[2 * i + 1] = (uint8_t)(d >> 8);
        }
    }
    *prev = pv;
}

/* Inverse delta16 of a whole decoded stream held in one buffer, in order:
 * undoes buf[*done, upto) (whole words; buf[0] is content offset 0, and
 * buf[0, *done) is already content). */
static inline void delta16_undo_upto(uint8_t *buf, size_t *done, size_t upto)
{
    size_t d = *done;
    if (upto <= d + 1) return;
    uint16_t prev = d ? (uint16_t)(buf[d - 2] | buf[d - 1] << 8) : 0;
    size_t nw = (upto - d) / 2;
    delta16_words(buf + d, nw, &prev, 1);
    *done = d + 2 * nw;
}

static inline int flt_run(lzr_filt *f, const uint8_t *src, size_t n, int decode, uint8_t *tmp, x86_sink emit, void *ctx)
{
    if (f->kind == FLT_X86) return x86_run(&f->x86, src, n, decode, tmp, emit, ctx);
    while (n) {   /* delta16 */
        size_t take = n < X86_CHUNK ? n : X86_CHUNK;
        tmp[0] = f->hold;
        memcpy(tmp + f->nhold, src, take);
        size_t len = f->nhold + take, done = len & ~(size_t)1;
        delta16_words(tmp, done / 2, &f->prev, decode);
        f->nhold = (unsigned)(len - done);
        if (f->nhold) f->hold = tmp[done];
        if (done) {
            int r = emit(ctx, tmp, done);
            if (r) return r;
        }
        src += take;
        n -= take;
    }
    return 0;
}

/* End of stream: held bytes pass unchanged. */
static inline int flt_finish(lzr_filt *f, x86_sink emit, void *ctx)
{
    if (f->kind == FLT_X86) return x86_finish(&f->x86, emit, ctx);
    int r = f->nhold ? emit(ctx, &f->hold, 1) : 0;
    f->nhold = 0;
    return r;
}

#endif

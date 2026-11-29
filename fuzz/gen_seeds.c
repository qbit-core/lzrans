/*
 * gen_seeds.c - writes seed inputs for the fuzzers into a directory:
 *   decoder seeds:   d-*.lzr  frames at every level, with/without content
 *                    size, x86 filter, segment mode (reset points + seek
 *                    index), streamed (no size) and concatenated frames
 *   roundtrip seeds: r-*      4 parameter bytes + content (fuzz_roundtrip.c)
 * Usage: gen_seeds OUTDIR   (build.sh zips the files into seed corpora,
 * together with tests/vectors/ *.lzr)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lzr.h"

static uint64_t rng = 0x243F6A8885A308D3ull;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)rng; }

static void gen(uint8_t *b, size_t n, int kind)
{
    static const char *words[] = {"the ", "of ", "lzr ", "frame ", "block ", "window ", "match ", "literal ", "\n"};
    for (size_t i = 0; i < n; i++) {
        switch (kind) {
        case 0: b[i] = (uint8_t)rnd(); break;                                   /* random     */
        case 1: b[i] = (uint8_t)(i % 7 ? b[i - i % 7] : rnd()); break;          /* runs       */
        case 2: {                                                               /* text       */
            const char *w = words[rnd() % 9];
            while (*w && i < n) b[i++] = (uint8_t)*w++;
            i--;
            break;
        }
        case 3: b[i] = (rnd() % 5) ? (uint8_t)(i > 4 && rnd() % 2 ? b[i - 5] : rnd() % 16) : 0xE8; break;   /* x86-ish */
        default: b[i] = (i > 1000 && rnd() % 8) ? b[i - 1 - rnd() % 1000] : (uint8_t)(32 + rnd() % 64); break;
        }
    }
}

static void put(const char *dir, const char *name, const void *p, size_t n)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(p, 1, n, f) != n) { perror(path); exit(1); }
    fclose(f);
}

/* one frame with the given parameters; streamed (no content size) when !pledge */
static size_t frame(uint8_t *dst, size_t cap, const uint8_t *src, size_t n, int level, int filter, int64_t seg,
                    int pledge)
{
    lzr_cstream *cs = lzr_cstream_create();
    lzr_cstream_set(cs, LZR_C_LEVEL, level);
    lzr_cstream_set(cs, LZR_C_FILTER, filter);
    lzr_cstream_set(cs, LZR_C_SEGMENT, seg);
    if (level >= 7) lzr_cstream_set(cs, LZR_C_WINDOW_LOG, 22);
    size_t len = 0;
    if (pledge) {
        if (lzr_compress_cs(cs, dst, cap, &len, src, n)) { fprintf(stderr, "compress failed\n"); exit(1); }
    } else {
        lzr_inbuf in = {src, n, 0};
        lzr_outbuf out = {dst, cap, 0};
        if (lzr_compress_stream(cs, &out, &in, LZR_FINISH) != 0) { fprintf(stderr, "compress failed\n"); exit(1); }
        len = out.pos;
    }
    lzr_cstream_free(cs);
    return len;
}

int main(int argc, char **argv)
{
    if (argc != 2) { fprintf(stderr, "usage: %s OUTDIR\n", argv[0]); return 2; }
    const char *dir = argv[1];
    size_t maxn = (size_t)5 << 19;
    uint8_t *src = malloc(maxn), *dst = malloc(lzr_compress_bound(maxn) * 2 + 64);
    char name[128];
    static const size_t sizes[] = {0, 1, 100, 5000, 70000, 300000};
    int k = 0;
    for (int level = LZR_LEVEL_MIN; level <= LZR_LEVEL_MAX; level++) {
        for (int si = 0; si < 6; si++) {
            size_t n = sizes[si];
            int kind = (level + si) % 5;
            gen(src, n, kind);
            int filter = kind == 3 ? LZR_FILTER_X86 : kind == 4 && (level & 1) ? LZR_FILTER_DELTA16 : LZR_FILTER_NONE;
            size_t len = frame(dst, lzr_compress_bound(maxn) * 2, src, n, level, filter, -1, si & 1);
            snprintf(name, sizeof name, "d-l%d-n%zu-k%d.lzr", level, n, kind);
            put(dir, name, dst, len);
            k++;
        }
        /* roundtrip seed: parameters + content (byte 0 = level index) */
        size_t n = 3000 + 500 * (size_t)(level + 3);
        uint8_t *r = malloc(n + 4);
        r[0] = (uint8_t)(level - LZR_LEVEL_MIN);
        r[1] = (uint8_t)(level & 1 ? 0x05 : 0x80 * (level == 4));
        r[2] = (uint8_t)((level & 3) | 0x10);
        r[3] = (uint8_t)(level == 2 ? 0x00 : 0x01);   /* one expanded seed */
        gen(r + 4, n, level % 5);
        snprintf(name, sizeof name, "r-l%d", level);
        put(dir, name, r, n + 4);
        free(r);
    }
    /* segmented frames (reset points + seek index): 2.5 MiB, 1 MiB segments */
    static const int seglevels[] = {-3, 1, 5, 8, 10};
    for (int i = 0; i < 5; i++) {
        gen(src, maxn, 4);
        size_t len = frame(dst, lzr_compress_bound(maxn) * 2, src, maxn, seglevels[i], 0, (int64_t)LZR_SEGMENT_MIN, i & 1);
        snprintf(name, sizeof name, "d-seg-l%d.lzr", seglevels[i]);
        put(dir, name, dst, len);
    }
    /* level 11 type 7 frames with 1 MiB chunks (several chunks), and a type 4 frame */
    for (int i = 0; i < 2; i++) {
        gen(src, maxn, 4);
        lzr_cstream *cs = lzr_cstream_create();
        lzr_cstream_set(cs, LZR_C_LEVEL, 11);
        lzr_cstream_set(cs, LZR_C_WINDOW_LOG, 22);
        lzr_cstream_set(cs, LZR_C_CHUNK, i ? 0 : (int64_t)1 << 20);
        size_t len = 0;
        if (lzr_compress_cs(cs, dst, lzr_compress_bound(maxn) * 2, &len, src, maxn)) { fprintf(stderr, "compress failed\n"); exit(1); }
        lzr_cstream_free(cs);
        put(dir, i ? "d-l11-type4.lzr" : "d-l11-t7-chunks.lzr", dst, len);
    }
    /* concatenated frames */
    gen(src, 20000, 2);
    size_t a = frame(dst, lzr_compress_bound(maxn), src, 20000, 3, 0, 0, 1);
    size_t b = frame(dst + a, lzr_compress_bound(maxn), src, 10000, 11, 0, 0, 0);
    put(dir, "d-concat.lzr", dst, a + b);
    fprintf(stderr, "gen_seeds: %d frames + extras in %s\n", k, dir);
    free(src);
    free(dst);
    return 0;
}

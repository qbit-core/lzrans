/*
 * fuzz_decompress.c - one-shot decoding of arbitrary bytes.
 *
 * Feeds the input to lzr_get_frame_info, lzr_decompress and
 * lzr_decompress_ds (one thread) with destination buffers of exactly the
 * announced size, a little more, and too little. Checks: no memory error,
 * only documented error codes, a successful decode never writes past
 * dst_cap, and the two one-shot functions agree with each other.
 * Seed corpus: tests/vectors/ *.lzr and frames from fuzz/gen_seeds.c.
 */
#include "fuzz_util.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t n)
{
    uint64_t s = fz_hash(data, n);
    uint8_t *src = fz_dup(data, n);
    if (!src) return 0;

    lzr_frame_info fi;
    int ir = lzr_get_frame_info(src, n, &fi);
    FZ_CHECK_CODE(ir);
    if (ir == LZR_OK) {
        FZ_CHECK(fi.header_size >= 8 && fi.header_size <= n);
        FZ_CHECK(fi.window_log >= LZR_WINDOW_LOG_MIN && fi.window_log <= LZR_WINDOW_LOG_MAX);
    }

    /* destination size: exact content size (+0/+margin/-1) when the header
     * has it, else a size picked from the hash */
    size_t cap;
    uint64_t r = fz_next(&s);
    if (ir == LZR_OK && fi.content_size >= 0 && (uint64_t)fi.content_size <= FZ_MAX_OUT) {
        size_t cs = (size_t)fi.content_size;
        switch (r % 4) {
        case 0: cap = cs; break;
        case 1: cap = cs + LZR_DECODE_MARGIN; break;
        case 2: cap = cs ? cs - 1 : 0; break;
        default: cap = cs + 1 + (size_t)((r >> 8) % 1000); break;
        }
    } else {
        cap = (r & 1) ? (size_t)((r >> 8) % 65536) : (r & 6) ? ((size_t)1 << 20) : FZ_MAX_OUT;
    }
    uint8_t *dst = (uint8_t *)malloc(cap ? cap : 1);
    if (!dst) { free(src); return 0; }

    size_t len1 = (size_t)-1;
    int r1 = lzr_decompress(dst, cap, &len1, src, n);
    FZ_CHECK_CODE(r1);
    FZ_CHECK(r1 != 1);
    uint8_t *copy = NULL;
    if (r1 == LZR_OK) {
        FZ_CHECK(len1 <= cap);
        if (ir == LZR_OK && fi.content_size >= 0) FZ_CHECK((uint64_t)len1 == (uint64_t)fi.content_size);
        copy = fz_dup(dst, len1);
    }

    /* lzr_decompress_ds with a smaller memory limit: allows trailing bytes */
    lzr_dstream *ds = lzr_dstream_create();
    if (ds && copy) {
        int maxw = 18 + (int)(fz_next(&s) % 14);
        FZ_CHECK(lzr_dstream_set(ds, LZR_D_MAX_WINDOW_LOG, maxw) == LZR_OK);
        size_t len2 = 0, used = 0;
        int r2 = lzr_decompress_ds(ds, dst, cap, &len2, src, n, &used);
        FZ_CHECK_CODE(r2);
        if (r2 == LZR_OK) {
            FZ_CHECK(used == n && len2 == len1 && memcmp(dst, copy, len1) == 0);
        } else {
            /* a frame that decodes with the default limit can only fail
             * here because of the smaller memory limit */
            FZ_CHECK(r2 == LZR_ERR_MEMLIMIT && maxw < fi.window_log);
        }
    }
    lzr_dstream_free(ds);
    free(copy);
    free(dst);
    free(src);
    return 0;
}

/*
 * fuzz_decompress_mt.c - multithreaded one-shot decoding vs. one thread.
 *
 * Decodes the input with lzr_decompress_ds at 2..8 threads (segment-
 * parallel and pipelined decoders) and with one thread (serial decoder),
 * into buffers with and without in-place room. Checks (differential): the
 * parallel decoders succeed exactly when the serial one does, with the
 * same bytes and frame length. The seed corpus includes segmented frames
 * (reset points + seek index) from fuzz/gen_seeds.c.
 */
#include "fuzz_util.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t n)
{
    uint64_t s = fz_hash(data, n);
    uint8_t *src = fz_dup(data, n);
    if (!src) return 0;
    lzr_frame_info fi;
    size_t cap = (size_t)4 << 20;
    if (lzr_get_frame_info(src, n, &fi) == LZR_OK && fi.content_size >= 0 &&
        (uint64_t)fi.content_size + LZR_DECODE_MARGIN <= FZ_MAX_OUT && (fz_next(&s) & 1))
        cap = (size_t)fi.content_size + LZR_DECODE_MARGIN;   /* in-place decoding */
    int maxw = 22 + (int)(fz_next(&s) % 4);

    lzr_dstream *d1 = lzr_dstream_create(), *dn = lzr_dstream_create();
    uint8_t *o1 = (uint8_t *)malloc(cap), *on = (uint8_t *)malloc(cap);
    if (!d1 || !dn || !o1 || !on) goto done;
    int threads = 2 + (int)(fz_next(&s) % 7);
    FZ_CHECK(lzr_dstream_set(d1, LZR_D_MAX_WINDOW_LOG, maxw) == LZR_OK);
    FZ_CHECK(lzr_dstream_set(dn, LZR_D_MAX_WINDOW_LOG, maxw) == LZR_OK);
    FZ_CHECK(lzr_dstream_set(dn, LZR_D_THREADS, threads) == LZR_OK);

    size_t l1 = 0, u1 = 0, ln = 0, un = 0;
    int r1 = lzr_decompress_ds(d1, o1, cap, &l1, src, n, &u1);
    int rn = lzr_decompress_ds(dn, on, cap, &ln, src, n, &un);
    FZ_CHECK_CODE(r1);
    FZ_CHECK_CODE(rn);
    FZ_CHECK(r1 != 1 && rn != 1);
    if (r1 == LZR_OK || rn == LZR_OK) {
        if (r1 != rn) fprintf(stderr, "serial %d (%s), %d threads %d (%s)\n", r1, lzr_error_string(r1), threads, rn,
                              lzr_error_string(rn));
        FZ_CHECK(r1 == rn);
        FZ_CHECK(l1 == ln && u1 == un && memcmp(o1, on, l1) == 0);
    }
done:
    lzr_dstream_free(d1);
    lzr_dstream_free(dn);
    free(o1);
    free(on);
    free(src);
    return 0;
}

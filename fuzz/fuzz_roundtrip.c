/*
 * fuzz_roundtrip.c - compress -> decompress round trips with fuzzed
 * parameters.
 *
 * Input layout: 4 parameter bytes, then the content. The content is used
 * as is, or (1 in 16) repeated with small changes up to ~2.5 MiB so that
 * segments, multi-block jobs and long matches are reached. Levels 9-11
 * keep at most 96 KiB (RT_SLOW_MAX), levels 7-8 at most 1 MiB (RT_MID_MAX),
 * and content cut into several segments is compressed with one thread, so
 * no input runs much over a second or two under ASan.
 *   byte 0: level LZR_LEVEL_MIN..LZR_LEVEL_MAX
 *   byte 1: window log (0 = level default, capped to 22 for speed), filter
 *           (bit 7: on; bit 6: delta16, else x86)
 *   byte 2: threads 1..4, segment mode (default / off / 1 MiB), pledged size
 *   byte 3: content expansion; bits 5-6: level 11 chunk mode (default,
 *           1 MiB, 0 = block type 4)
 * Checks: streaming compression with random buffer sizes produces exactly
 * the bytes of one-shot lzr_compress_cs with the same parameters; the
 * frame fits lzr_compress_bound; it decodes to the content one-shot,
 * streamed (random buffer sizes) and with several threads.
 */
#include "fuzz_util.h"

#define RT_MAX_CONTENT ((size_t)5 << 19)   /* 2.5 MiB */
#define RT_SLOW_MAX ((size_t)96 << 10)     /* levels 9-11: 96 KiB */
#define RT_MID_MAX ((size_t)1 << 20)       /* levels 7-8: 1 MiB */

static int compress_stream(lzr_cstream *cs, const uint8_t *src, size_t n, uint8_t *dst, size_t cap, size_t *len,
                           uint64_t *s)
{
    lzr_inbuf in = {src, 0, 0};
    lzr_outbuf out = {dst, 0, 0};
    for (int guard = 0; guard < 10000000; guard++) {
        size_t ai = fz_chunk(s, 1), ao = fz_chunk(s, 1);
        in.size = in.pos + (ai < n - in.pos ? ai : n - in.pos);
        out.size = out.pos + (ao < cap - out.pos ? ao : cap - out.pos);
        lzr_end_op op = in.size == n ? LZR_FINISH : LZR_CONTINUE;
        size_t ip = in.pos, opos = out.pos;
        int r = lzr_compress_stream(cs, &out, &in, op);
        FZ_CHECK_CODE(r);
        if (r < 0) return r;
        FZ_CHECK(in.pos >= ip && in.pos <= in.size && out.pos >= opos && out.pos <= out.size);
        if (r == 0 && op == LZR_FINISH) {
            FZ_CHECK(in.pos == n);
            *len = out.pos;
            return LZR_OK;
        }
        if (r == 1) FZ_CHECK(out.pos == out.size);   /* pending output: out must be full */
        if (r == 0) FZ_CHECK(in.pos == in.size);     /* 0 = all input taken */
        if (out.pos == cap && r == 1) return LZR_ERR_DST_SIZE;
    }
    FZ_CHECK(!"compress stream did not finish");
    return LZR_ERR_PARAM;
}

static void decode_stream(const uint8_t *frame, size_t flen, const uint8_t *want, size_t n, uint64_t *s)
{
    lzr_dstream *ds = lzr_dstream_create();
    uint8_t *got = (uint8_t *)malloc(n + 1);
    FZ_CHECK(ds && got);
    lzr_inbuf in = {frame, 0, 0};
    lzr_outbuf out = {got, 0, 0};
    int r = 0;
    for (int guard = 0; guard < 10000000; guard++) {
        size_t ai = fz_chunk(s, 1), ao = fz_chunk(s, 1);
        in.size = in.pos + (ai < flen - in.pos ? ai : flen - in.pos);
        out.size = out.pos + (ao < n + 1 - out.pos ? ao : n + 1 - out.pos);
        r = lzr_decompress_stream(ds, &out, &in);
        if (r != 0) break;
    }
    if (r != LZR_FRAME_END) fprintf(stderr, "stream decode: %d (%s)\n", r, lzr_error_string(r));
    FZ_CHECK(r == LZR_FRAME_END);
    FZ_CHECK(in.pos == flen && out.pos == n && memcmp(got, want, n) == 0);
    lzr_dstream_free(ds);
    free(got);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 4) return 0;
    uint64_t s = fz_hash(data, size);
    int level = LZR_LEVEL_MIN + data[0] % (LZR_LEVEL_MAX - LZR_LEVEL_MIN + 1);
    int wlog = (data[1] & 7) < 4 ? 0 : 17 + (data[1] & 7);   /* 0, 21, 22, 23, 24 */
    if (wlog > 22) wlog = 22;
    if (wlog == 0 && level >= 7) wlog = 22;   /* level defaults (32-64 MiB windows) are too slow here */
    int filter = (data[1] & 0x80) ? ((data[1] & 0x40) ? LZR_FILTER_DELTA16 : LZR_FILTER_X86) : LZR_FILTER_NONE;
    int threads = 1 + (data[2] & 3);
    int64_t segment = ((data[2] >> 2) & 3) == 0 ? 0 : ((data[2] >> 2) & 3) == 1 ? (int64_t)LZR_SEGMENT_MIN : -1;
    int pledge = (data[2] >> 4) & 1;
    const uint8_t *body = data + 4;
    size_t blen = size - 4;

    /* content: the body, or the body expanded to up to 2.5 MiB */
    uint8_t *src;
    size_t n = blen;
    if ((data[3] & 15) == 0 && blen) {
        n = RT_MAX_CONTENT / 4 + (size_t)(fz_next(&s) % (RT_MAX_CONTENT * 3 / 4));
        src = (uint8_t *)malloc(n);
        if (!src) return 0;
        for (size_t i = 0; i < n; i += blen) {
            size_t k = blen < n - i ? blen : n - i;
            memcpy(src + i, body, k);
            if (i && (fz_next(&s) & 3) == 0) src[i] ^= (uint8_t)fz_next(&s);   /* break exact periodicity */
        }
    } else {
        src = fz_dup(body, blen);
        if (!src) return 0;
    }
    /* The optimal-parser levels cost 7-14 s per MiB under ASan (two
     * compressions + four decodes): single corpus inputs ran 7-20 s and the
     * nightly corpus prune timed out. Keep them small. Their multi-segment and
     * multi-chunk paths are covered by the unit tests (tests/test_type7.py),
     * and the decoders of such frames by the decoder harnesses. */
    if (level >= 9 && n > RT_SLOW_MAX) n = RT_SLOW_MAX;
    /* Levels 7-8 (row finder + light optimal parsing) cost about 2 s per MiB
     * under ASan + libFuzzer; expanded inputs ran 3-5 s. */
    else if (level >= 7 && n > RT_MID_MAX) n = RT_MID_MAX;
    /* Content cut into several 1 MiB segments with threads > 1 is
     * compressed by parallel threads, and under libFuzzer's instrumentation
     * that runs 8-10x slower than one thread doing the same work (plain ASan
     * builds do not show it). Such corpus inputs ran 10-80 s, the batch run
     * could not get through the corpus and the nightly prune timed out
     * again (2026-12-13). Compress them with one thread: the segments are
     * still cut and checked, and that the output does not depend on the
     * thread count is tested by tests/test_roundtrip.py
     * (test_segment_mode_roundtrip_and_parallel_decode). The decoders still
     * run with several threads below. */
    if (segment > 0 && n > (size_t)segment) threads = 1;

    lzr_cstream *cs = lzr_cstream_create();
    FZ_CHECK(cs);
    FZ_CHECK(lzr_cstream_set(cs, LZR_C_LEVEL, level) == LZR_OK);
    FZ_CHECK(lzr_cstream_set(cs, LZR_C_WINDOW_LOG, wlog) == LZR_OK);
    FZ_CHECK(lzr_cstream_set(cs, LZR_C_FILTER, filter) == LZR_OK);
    FZ_CHECK(lzr_cstream_set(cs, LZR_C_THREADS, threads) == LZR_OK);
    FZ_CHECK(lzr_cstream_set(cs, LZR_C_SEGMENT, segment) == LZR_OK);
    /* level 11: default chunks (16 MiB), 1 MiB chunks (several in an
     * expanded content), or block type 4 */
    static const int64_t chunks[4] = {-1, (int64_t)1 << 20, 0, -1};
    FZ_CHECK(lzr_cstream_set(cs, LZR_C_CHUNK, chunks[(data[3] >> 5) & 3]) == LZR_OK);

    size_t bound = lzr_compress_bound(n);
    uint8_t *f1 = (uint8_t *)malloc(bound), *f2 = (uint8_t *)malloc(bound);
    FZ_CHECK(f1 && f2);

    /* one-shot (sets the content size to n) */
    size_t l1 = 0;
    int r = lzr_compress_cs(cs, f1, bound, &l1, src, n);
    if (r) fprintf(stderr, "lzr_compress_cs: %d (%s)\n", r, lzr_error_string(r));
    FZ_CHECK(r == LZR_OK && l1 <= bound);

    /* streaming, with the same parameters and the same pledged size */
    if (pledge) FZ_CHECK(lzr_cstream_set(cs, LZR_C_CONTENT_SIZE, (int64_t)n) == LZR_OK);
    size_t l2 = 0;
    r = compress_stream(cs, src, n, f2, bound, &l2, &s);
    if (r) fprintf(stderr, "compress_stream: %d (%s)\n", r, lzr_error_string(r));
    FZ_CHECK(r == LZR_OK && l2 <= bound);
    if (pledge) FZ_CHECK(l1 == l2 && memcmp(f1, f2, l1) == 0);   /* same parameters, same bytes */
    FZ_CHECK(lzr_cstream_reset(cs) == LZR_OK);

    /* decode: one-shot (exact buffer), streamed, multithreaded */
    uint8_t *dec = (uint8_t *)malloc(n ? n : 1);
    FZ_CHECK(dec);
    size_t dl = 0;
    r = lzr_decompress(dec, n, &dl, f1, l1);
    if (r) fprintf(stderr, "lzr_decompress: %d (%s)\n", r, lzr_error_string(r));
    FZ_CHECK(r == LZR_OK && dl == n && memcmp(dec, src, n) == 0);
    r = lzr_decompress(dec, n, &dl, f2, l2);
    FZ_CHECK(r == LZR_OK && dl == n && memcmp(dec, src, n) == 0);

    decode_stream(f2, l2, src, n, &s);

    lzr_dstream *ds = lzr_dstream_create();
    FZ_CHECK(ds && lzr_dstream_set(ds, LZR_D_THREADS, 2 + (int)(fz_next(&s) % 3)) == LZR_OK);
    size_t used = 0;
    memset(dec, 0, n);
    r = lzr_decompress_ds(ds, dec, n, &dl, f1, l1, &used);
    FZ_CHECK(r == LZR_OK && dl == n && used == l1 && memcmp(dec, src, n) == 0);
    lzr_dstream_free(ds);

    lzr_cstream_free(cs);
    free(dec);
    free(f1);
    free(f2);
    free(src);
    return 0;
}

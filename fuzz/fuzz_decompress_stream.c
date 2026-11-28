/*
 * fuzz_decompress_stream.c - streaming decoding with arbitrary buffer sizes.
 *
 * Decodes the input with lzr_decompress_stream, handing it input and
 * output space in pieces of 0..256 KiB (sizes from a PRNG seeded by the
 * input), including concatenated frames (reset after LZR_FRAME_END).
 * Checks (differential): the first frame decodes in the stream iff it
 * decodes one-shot (lzr_decompress_ds, same memory limit), to the same
 * bytes and the same frame length; only documented error codes; the
 * decoder never claims more input or output than it was given; a call that
 * returns 0 with input and output room left made progress.
 */
#include "fuzz_util.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t n)
{
    uint64_t s = fz_hash(data, n);
    uint8_t *src = fz_dup(data, n);
    if (!src) return 0;
    int maxw = (fz_next(&s) & 3) ? 22 + (int)(fz_next(&s) % 4) : LZR_MAX_WINDOW_LOG_DEFAULT;

    /* reference: one-shot decode of the frame at the start */
    lzr_dstream *ref = lzr_dstream_create();
    lzr_dstream *ds = lzr_dstream_create();
    /* allocated once: 2 x 32 MiB per input would dominate the run time */
    static uint8_t *want, *got;
    if (!want) want = (uint8_t *)malloc(FZ_MAX_OUT);
    if (!got) got = (uint8_t *)malloc(FZ_MAX_OUT);
    if (!ref || !ds || !want || !got) goto done;
    FZ_CHECK(lzr_dstream_set(ref, LZR_D_MAX_WINDOW_LOG, maxw) == LZR_OK);
    size_t want_len = 0, want_used = 0;
    int rr = lzr_decompress_ds(ref, want, FZ_MAX_OUT, &want_len, src, n, &want_used);
    FZ_CHECK_CODE(rr);

    FZ_CHECK(lzr_dstream_set(ds, LZR_D_MAX_WINDOW_LOG, maxw) == LZR_OK);
    lzr_inbuf in = {src, 0, 0};
    lzr_outbuf out = {got, 0, 0};
    int frame = 0, r = 0, stalls = 0;
    size_t frame_start = 0, total = 0;   /* total: bytes of the first frame in got */
    for (;;) {
        /* fresh output space and more visible input, of random sizes; the
         * first frame's output is kept contiguous in got */
        size_t ai = fz_chunk(&s, 1), ao = fz_chunk(&s, 1);
        in.size = in.pos + (ai < n - in.pos ? ai : n - in.pos);
        size_t room = frame == 0 ? FZ_MAX_OUT - total : FZ_MAX_OUT;
        if (frame == 0 && room == 0) break;   /* output cap reached */
        out.dst = frame == 0 ? got + total : got;
        out.pos = 0;
        out.size = ao < room ? ao : room;
        size_t ip = in.pos;
        r = lzr_decompress_stream(ds, &out, &in);
        FZ_CHECK_CODE(r);
        FZ_CHECK(in.pos >= ip && in.pos <= in.size && out.pos <= out.size);
        if (frame == 0) total += out.pos;
        if (r < 0) break;
        if (r == LZR_FRAME_END) {
            if (frame == 0) {
                if (rr != LZR_OK) fprintf(stderr, "stream decoded a frame that one-shot rejects: %d (%s)\n", rr, lzr_error_string(rr));
                FZ_CHECK(rr == LZR_OK);
                FZ_CHECK(total == want_len && memcmp(got, want, total) == 0);
                FZ_CHECK(in.pos - frame_start == want_used);
            }
            frame++;
            frame_start = in.pos;
            if (in.pos == n || frame > 64) break;
            FZ_CHECK(lzr_dstream_reset(ds) == LZR_OK);
            continue;
        }
        if (in.pos == ip && out.pos == 0) {
            /* no progress: allowed only when the call had no input or no room */
            if (in.size > ip && out.size > 0) FZ_CHECK(!"stream made no progress");
            if (in.pos == n && out.size > 0 && ++stalls > 2) break;   /* input exhausted: truncated */
        } else {
            stalls = 0;
        }
    }
    /* first frame: the stream fails or stops early only when one-shot does
     * too, or at the output cap with a correct prefix */
    if (frame == 0 && rr == LZR_OK) {
        if (r < 0) fprintf(stderr, "stream failed: %d (%s), one-shot ok\n", r, lzr_error_string(r));
        FZ_CHECK(r >= 0 && total == FZ_MAX_OUT && memcmp(got, want, total) == 0);
    }
done:
    lzr_dstream_free(ref);
    lzr_dstream_free(ds);
    free(src);
    return 0;
}

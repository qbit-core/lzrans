/*
 * enc_internal.h - encoder state shared by the lazy parser (enc.c) and
 * the binary-tree / optimal parser (opt.c).
 */
#ifndef LZRANS_ENC_INTERNAL_H
#define LZRANS_ENC_INTERNAL_H
#include "core.h"
#include "codes.h"
#include "arc.h"
#include "filter.h"
#include "huf.h"
#include "fse.h"
#include "xxh64.h"

typedef struct {
    uint8_t wlog, hlog, lazy;
    uint16_t chain;   /* hash-chain steps (lazy) or tree depth (opt) per search */
    uint16_t nice;    /* stop searching once a match this long is found          */
    uint8_t opt;      /* 0 = lazy parser, N = optimal parser with N passes        */
    uint8_t row;      /* lazy levels: log2 of the row size (row match finder)    */
    uint8_t accel;    /* negative levels: single-hash fast finder, base step     */
    uint8_t lite;     /* optimal parser shortcuts (OPT_LITE_* bits)              */
} level_params;

/* level_params.lite: cheaper optimal parsing for the mid levels */
#define OPT_LITE_NOCOMBO 1   /* no literal + rep0 / match + literal + rep0 steps */
#define OPT_LITE_NOSHORT 2   /* no 2- and 3-byte matches                         */
#define OPT_LITE_CUTLEN  4   /* lengths past OPT_LITE_FULL tried at full length only */
#ifndef OPT_LITE_FULL
#define OPT_LITE_FULL 12
#endif

typedef struct { uint32_t len, dist; } mpair;


struct lzr_cctx {
    level_params lp;
    size_t wsize, wmask;
    uint8_t *buf;          /* input history + pending data              */
    size_t cap;            /* 2*wsize + block                            */
    size_t pos;            /* first byte not yet compressed              */
    size_t end;            /* bytes filled                               */
    size_t ins;            /* next position to insert into the chains    */
    size_t lo;             /* job mode: start of the job's history (backward
                              match extension stops there), else 0       */
    uint32_t *head;        /* levels 9-11 (tree): buffer index + 1; levels 1-8 (row
                            * slots): base + buffer index + 1 (see slide()); 0 = empty */
    uint64_t slid;         /* bytes slid out of buf (buf[0] = content byte slid) */
    size_t base;           /* levels 1-8: bytes slid out since the last rebase */
    uint8_t *rtag, *rhead; /* row finder: 8-bit tags (head[] holds the
                            * positions) and each row's newest slot       */
    uint32_t hc[8];        /* row hashes of positions hcpos[] (pos & 7);   */
    size_t hcpos[8];       /* computed once, used to prefetch, insert and search */
    uint32_t reps[LZR_NUM_REPS];
    xxh64_state xs;        /* checksum of the original content */
    uint64_t total_in;
    int64_t content_size;
    int header_done, finished;

    /* optimal parser: binary tree (son[2*wsize]), match cache, prices */
    uint32_t *son;
    void *opt;
    int have_stats;
    int threads;           /* match-finder threads (levels 9-11)          */
    size_t bt_maxdist;     /* farthest tree node followed (see opt_init)   */
    int adaptive;          /* token range coding: 1 = block type 4, 2 = type 7 */
    tok_model *tm;         /* [0] = live model, [1] = copy for rollback     */
    /* block type 7: model (live, rollback), the open chunk's known map and
     * start (content offset), and the chunk size; tm keeps the type 4 model
     * of the same tokens, which the parser prices from */
    tok7_model *t7;
    uint8_t *t7k, *t7scr;  /* known map; scratch for the type 4 pricing pass */
    uint64_t t7cs;
    int t7open;
    size_t t7chunk;
    /* block type 5: tables the decoder holds (repeat modes), and copies
     * for the stored-block rollback */
    huf_table *huf;        /* [0] live, [1] rollback                        */
    fse_table *fse;        /* [0..2] ll/ml/of live, [3..5] rollback         */
    lzr_filt flt;          /* pre-filter state (if ftmp)                 */
    uint8_t *ftmp;         /* pre-filter work buffer, NULL = no filter   */
    int fauto;             /* LZR_FILTER_AUTO: pick at the first write   */

    /* levels 1-6 with threads > 1: input is cut into jobs of jsize bytes
     * (whole blocks), compressed independently by worker contexts that
     * first index the jover bytes before the job (see jobs_run in enc.c) */
    int jobs;              /* job mode on: up to `jobs` jobs per batch      */
    size_t jsize, jover;
    struct lzr_cctx **wk;  /* worker contexts (buf shared, tables own)      */
    lzr_buf *wout;         /* job outputs (jobs of them)                    */
    struct lzr_batch *bt;  /* the open batch: jobs start as their input is
                            * buffered (threads), see batch_feed in enc.c  */

    /* segment mode (lzr_cctx_new_seg): the content is cut into segments
     * compressed by independent inner contexts and joined at reset points,
     * with a seek index at the end; this context only frames them */
    struct lzr_seg *sg;

    /* per-block scratch */
    uint32_t *seq_ll, *seq_ml, *seq_dist;  /* dist: 0..2 = rep idx, else dist + 2 */
    uint8_t *lits, *llc, *mlc, *ofc, *blk;
    /* block type 6 (levels 9-10): the byte before each literal, the
     * context literal tables (live, rollback), and a scratch section */
    uint8_t *lctx, *ctmp;
    hufc_table *hufc;
    int ctx_try;      /* emit_seqs5 may try type 6 (split5 narrows it) */
    uint32_t *xlm, *xof;   /* type 5: extra bits (ll | ml << n, offset)     */
    uint8_t *nlm, *nof;    /* and their bit counts                          */
};

#define MAX_SEQ (LZR_BLOCK_SIZE / LZR_ML_BASE + 1)
#define LZR_MAX_THREADS 16
#ifndef LZR_ADAPTIVE_LEVEL
#define LZR_ADAPTIVE_LEVEL 11  /* levels >= this use block type 4 */
#endif
#ifndef LZR_HAVE_THREADS          /* -DLZR_HAVE_THREADS=0: single-threaded build */
#define LZR_HAVE_THREADS 1        /* pthreads, or Win32 threads on Windows (thread.h) */
#endif
#define LZR_LOOKAHEAD 512   /* > max nice length; see opt.c gather() */

#ifndef LZR_HASH_LEN
#define LZR_HASH_LEN 5
#endif
/* The lazy levels hash the next LZR_HASH_LEN bytes (enc.c row_hash): more
 * than MIN_MATCH keeps rows free of short, useless candidates; 4-byte
 * matches are still found through the repeat offsets. Hashes read 8
 * bytes; the buffer has slack so the read stays in bounds. */

static inline size_t match_len(const uint8_t *a, const uint8_t *b, size_t maxlen)
{
    size_t len = 0;
    while (len + 8 <= maxlen) {
        uint64_t x, y;
        memcpy(&x, a + len, 8);
        memcpy(&y, b + len, 8);
        if (x != y) return len + ((size_t)lzr_ctz64(x ^ y) >> 3);
        len += 8;
    }
    while (len < maxlen && a[len] == b[len]) len++;
    return len;
}

/* Map a chosen match to its offset code and update the repeat history. */
static inline uint32_t commit_offset(uint32_t *reps, uint32_t off)
{
    uint32_t dist = off < LZR_NUM_REPS ? reps[off] : off - 2;
    if (dist == reps[0]) return 0;
    if (dist == reps[1]) { reps[1] = reps[0]; reps[0] = dist; return 1; }
    if (dist == reps[2]) { reps[2] = reps[1]; reps[1] = reps[0]; reps[0] = dist; return 2; }
    reps[2] = reps[1]; reps[1] = reps[0]; reps[0] = dist;
    return dist + 2;
}


/* opt.c */
int opt_init(lzr_cctx *c);
void opt_free(lzr_cctx *c);
size_t opt_parse_block(lzr_cctx *c, size_t bs, size_t be, size_t *nlit_out);
void opt_slide(lzr_cctx *c, uint32_t delta);
void opt_sync(lzr_cctx *c);
/* enc.c: the row finder as the optimal parser's match source (mid
 * levels, opt && row): for each position of [bs, be), candidates of
 * strictly increasing length into pairs[mstart[p - bs] ..); indexes all
 * positions up to be. Returns nonzero when out of memory. */
int row_gather(lzr_cctx *c, size_t bs, size_t be, size_t lim_end, mpair **pairs, size_t *pcap, uint32_t *mstart,
               unsigned max_cand);

#endif

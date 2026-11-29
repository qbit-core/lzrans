/* xpar.h - EXPERIMENT ONLY (built with -DLZR_XPAR): codes every type 4
 * block a second time under variant models to measure the ratio cost of
 * parallel-decodable token streams. The parse is unchanged. Variants:
 *   chunk size CH: the probability model is reset at every CH bytes of the
 *     stream (state and repeat offsets are assumed carried in a chunk header);
 *   ctx mode: N = contexts from the real output (not parallel, cost of the
 *     reset alone); C = a context byte is used only if a decoder that knows
 *     nothing before the chunk start can know it (literals and copies of
 *     known bytes inside the chunk), else the literal is coded with ctx 0 /
 *     unmatched; U = like C but an unknown prev byte selects a 9th table;
 *     A = only literal bytes count as known (no tracking of copies).
 * Results go to stderr at exit. */
#ifndef LZRANS_XPAR_H
#define LZRANS_XPAR_H
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    size_t ch;
    char mode;
    size_t D;
    tok_model m;
    arc_p unk[0x300];
    arc_p unkl[8][0x300];
    arc_p alit[8][0x300];
    unsigned lastlit;
    uint8_t *known;   /* bitmap over absolute positions */
    size_t cur;       /* current chunk start */
    uint64_t bytes, lits, lit_ctx_unk, lit_mb_unk, unk_bytes;
} xvar;

static xvar xv[] = {
    {0, 'N'},
    {(size_t)16 << 20, 'M'},
    {(size_t)16 << 20, 'P'}, {(size_t)16 << 20, 'Q'}, {(size_t)16 << 20, 'R'},
    {(size_t)32 << 20, 'P'},
};
#define XNV (sizeof(xv) / sizeof(xv[0]))
static uint64_t x_real, x_in;
static int x_init;
static uint8_t *x_scr;

static void x_report(void)
{
    if (!x_in) return;
    fprintf(stderr, "XPAR in=%llu real=%llu\n", (unsigned long long)x_in, (unsigned long long)x_real);
    for (size_t i = 0; i < XNV; i++) {
        xvar *v = &xv[i];
        fprintf(stderr, "XPAR ch=%zuK D=%zu mode=%c bytes=%llu delta=%+.3f%% lits=%llu ctxunk=%.2f%% mbunk=%.2f%% unkbytes=%.2f%%\n",
                v->ch >> 10, v->D, v->mode, (unsigned long long)v->bytes, 100.0 * ((double)v->bytes / (double)xv[0].bytes - 1),
                (unsigned long long)v->lits, v->lits ? 100.0 * v->lit_ctx_unk / v->lits : 0,
                v->lits ? 100.0 * v->lit_mb_unk / v->lits : 0, 100.0 * v->unk_bytes / (double)x_in);
    }
}

#define KB_GET(k, a) (((k)[(a) >> 3] >> ((a) & 7)) & 1)
#define KB_SET(k, a, b) do { if (b) (k)[(a) >> 3] |= (uint8_t)(1u << ((a) & 7)); else (k)[(a) >> 3] &= (uint8_t)~(1u << ((a) & 7)); } while (0)

/* buf: block buffer, bs/be its block, abs0: absolute position of buf[0]. */
static void x_code(const uint8_t *buf, size_t bs, size_t be, size_t abs0, const uint32_t *seq_ll, const uint32_t *seq_ml,
                   const uint32_t *seq_dist, size_t ns, const uint32_t *reps_in)
{
    if (!x_init) {
        x_init = 1;
        for (size_t i = 0; i < XNV; i++) {
            tok_model_init(&xv[i].m);
            for (int k = 0; k < 0x300; k++) xv[i].unk[k] = ARC_ONE / 2;
            for (int k = 0; k < 8 * 0x300; k++) ((arc_p *)xv[i].unkl)[k] = ARC_ONE / 2;
            for (int k = 0; k < 8 * 0x300; k++) ((arc_p *)xv[i].alit)[k] = ARC_ONE / 2;
            if (xv[i].mode != 'N' && xv[i].mode != 'B') xv[i].known = (uint8_t *)calloc((size_t)1 << 28, 1);   /* 2 GiB of positions */
        }
        x_scr = (uint8_t *)malloc((size_t)64 << 20);
        atexit(x_report);
    }
    x_in += be - bs;
    {
        static FILE *tf; static int tinit;
        if (!tinit) { tinit = 1; const char *fn = getenv("XPAR_TOK"); if (fn) tf = fopen(fn, "wb"); }
        if (tf) {
            uint32_t r[LZR_NUM_REPS]; memcpy(r, reps_in, sizeof(r));
            size_t p = bs;
            for (size_t i = 0; i <= ns; i++) {
                uint32_t rec[3];
                rec[0] = i < ns ? seq_ll[i] : (uint32_t)(be - p);
                p += rec[0];
                if (i < ns) { commit_offset(r, seq_dist[i]); rec[1] = seq_ml[i]; rec[2] = r[0]; p += rec[1]; }
                else { rec[1] = 0; rec[2] = 0; }
                fwrite(rec, 4, 3, tf);
            }
            fflush(tf);
        }
    }
    for (size_t vi = 0; vi < XNV; vi++) {
        xvar *v = &xv[vi];
        tok_model *m = &v->m;
        arc_enc e;
        arce_init(&e, x_scr);
        uint32_t reps[LZR_NUM_REPS];
        memcpy(reps, reps_in, sizeof(reps));
        size_t p = bs;
        uint8_t *K = v->known;
        for (size_t i = 0; i <= ns; i++) {
            size_t n = i < ns ? seq_ll[i] : be - p;
            for (size_t t = 0; t < n; t++, p++) {
                size_t a = abs0 + p;
                if (v->ch && a % v->ch == 0 && a != v->cur) {
                    v->cur = a;
                    uint8_t st = m->state;
                    tok_model_init(m);
                    m->state = st;
                    for (int k = 0; k < 0x300; k++) v->unk[k] = ARC_ONE / 2;
                    for (int k = 0; k < 8 * 0x300; k++) ((arc_p *)v->unkl)[k] = ARC_ONE / 2;
                    for (int k = 0; k < 8 * 0x300; k++) ((arc_p *)v->alit)[k] = ARC_ONE / 2;
                    v->lastlit = 0;
                }
                unsigned s = m->state, ps = (unsigned)(p - bs) & 3;
                arce_bit(&e, &m->is_match[s][ps], 0);
                int kprev = 1, kmb = 1;
                if (K) {
                    kprev = a > v->cur && KB_GET(K, a - 1);
                    if (a == v->cur && v->D > 1) kprev = 0;
                    size_t sa = a - reps[0];
                    kmb = a >= reps[0] && ((v->D && sa + (v->D - 1) * v->ch < v->cur) || (sa >= v->cur && KB_GET(K, sa)));
                    KB_SET(K, a, 1);
                }
                if (v->mode == 'Y') kmb = 1;
                if (v->mode == 'Z') kprev = 1;
                unsigned prev = p ? buf[p - 1] : 0;
                arc_p *probs = kprev ? m->lit[prev >> 5] : (v->mode == 'U' ? v->unk : v->mode == 'L' ? v->unkl[v->lastlit >> 5] : m->lit[0]);
                if (v->mode == 'M') probs = kprev ? (s >= 7 && !kmb ? v->unkl[prev >> 5] : m->lit[prev >> 5]) : v->unkl[v->lastlit >> 5];
                /* P: known prev: s>=7 -> alit, else lit; unknown prev -> unkl[last] */
                if (v->mode == 'P') probs = kprev ? (s >= 7 ? v->alit[prev >> 5] : m->lit[prev >> 5]) : v->unkl[v->lastlit >> 5];
                /* Q: like P, but s>=7 with unknown match byte -> unkl[prev] */
                if (v->mode == 'Q') probs = kprev ? (s >= 7 ? (kmb ? v->alit[prev >> 5] : v->unkl[prev >> 5]) : m->lit[prev >> 5]) : v->unkl[v->lastlit >> 5];
                /* R: like P, unknown prev & s>=7 & unknown mb -> alit[last] (share) */
                if (v->mode == 'R') probs = kprev ? (s >= 7 ? v->alit[prev >> 5] : m->lit[prev >> 5]) : (s >= 7 && !kmb ? v->unkl[v->lastlit >> 5] : v->alit[v->lastlit >> 5]);
                if (v->mode == 'B') probs = s >= 7 ? v->unkl[prev >> 5] : m->lit[prev >> 5];
                if (v->mode == 'F') {
                    unsigned cx = (kprev ? prev : v->lastlit) >> 5;
                    probs = (s >= 7 && !kmb) ? v->unkl[cx] : m->lit[cx];
                }
                v->lastlit = buf[p];
                v->lits++;
                if (!kprev) v->lit_ctx_unk++;
                if (s >= 7 && !kmb) v->lit_mb_unk++;
                if (s >= 7 && kmb) arce_literal_matched(&e, probs, buf[p], buf[p - reps[0]]);
                else arce_tree(&e, probs, 8, buf[p]);
                m->state = (uint8_t)tok_after_lit(s);
            }
            if (i == ns) break;
            uint32_t off = seq_dist[i];
            commit_offset(reps, off);
            size_t ml = seq_ml[i];
            /* known bits of the copy (byte by byte: overlapping copies) */
            if (K) {
                for (size_t t = 0; t < ml; t++) {
                    size_t a = abs0 + p + t;
                    if (v->ch && a % v->ch == 0 && a != v->cur) {
                        /* a chunk boundary inside a match: the experiment
                         * resets at the next literal; treat the bytes as
                         * if the chunk started here */
                        v->cur = a;
                        uint8_t st = m->state;
                        tok_model_init(m);
                        m->state = st;
                        for (int k = 0; k < 0x300; k++) v->unk[k] = ARC_ONE / 2;
                    }
                    size_t sa = a - reps[0];
                    int kb = v->mode == 'A' ? 0 : ((v->D && sa + (v->D - 1) * v->ch < v->cur) || (sa >= v->cur && KB_GET(K, sa)));
                    KB_SET(K, a, kb);
                    if (!kb) v->unk_bytes++;
                }
            } else if (v->ch) {
                for (size_t t = 0; t < ml; t++) {
                    size_t a = abs0 + p + t;
                    if (a % v->ch == 0 && a != v->cur) {
                        v->cur = a;
                        uint8_t st = m->state;
                        tok_model_init(m);
                        m->state = st;
                    }
                }
            }
            while (ml) {
                unsigned len = tok_piece(ml);
                tok_enc_match(&e, m, off, len, (unsigned)(p - bs) & 3);
                off = 0;
                p += len;
                ml -= len;
            }
        }
        v->bytes += arce_finish(&e, x_scr);
    }
}
#endif

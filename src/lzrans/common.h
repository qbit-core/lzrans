/*
 * common.h - shared constants, little-endian helpers, growable buffers,
 * and error codes for the lzrans C core.
 */
#ifndef LZRANS_COMMON_H
#define LZRANS_COMMON_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef _MSC_VER
#include <intrin.h>
static inline unsigned highbit32(uint32_t v) { unsigned long r; _BitScanReverse(&r, v); return (unsigned)r; }
#else
/* Index of the highest set bit; v must be non-zero. */
static inline unsigned highbit32(uint32_t v) { return 31u - (unsigned)__builtin_clz(v); }
#endif

/* ---- frame / block parameters ---- */
#define LZR_BLOCK_LOG   18
#define LZR_BLOCK_SIZE  (1u << LZR_BLOCK_LOG)  /* 256 KB of input per block      */
#define LZR_WLOG_MIN    18                     /* window >= block size           */
#define LZR_WLOG_MAX    26                     /* 64 MB: largest the encoder uses */
#define LZR_WLOG_FMT_MAX 31                    /* 2 GB: largest a frame may declare */
#define LZR_WLOG_DEC_DEFAULT 27                /* decoder memory limit by default */
#define LZR_MIN_MATCH   4                      /* new-offset matches */
#define LZR_ML_BASE     2                      /* smallest codable match (repeat offsets) */
#define LZR_NUM_REPS    3
#define LZR_LIKELY(x) __builtin_expect(!!(x), 1)

/* Hot decode loops are compiled twice on x86-64, the second time with BMI2
 * (shlx/shrx/bzhi: variable shifts and bit-field masks in one instruction),
 * and picked at run time, as zstd does. */
#if defined(__x86_64__) && defined(__GNUC__) && !defined(LZR_NO_BMI2)
#define LZR_BMI2_DISPATCH 1
#define LZR_TARGET_BMI2 __attribute__((target("bmi2")))
#define LZR_HAS_BMI2() __builtin_cpu_supports("bmi2")
#endif
#define LZR_SLACK       32                     /* over-allocation for wildcopy   */

/* ---- error codes: LZR_OK, LZR_ERR_* (public header) ---- */
#include "../../include/lzr.h"

static inline uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline void wr32le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static inline uint32_t rd32le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline void wr64le(uint8_t *p, uint64_t v) { wr32le(p, (uint32_t)v); wr32le(p + 4, (uint32_t)(v >> 32)); }
static inline uint64_t rd64le(const uint8_t *p) { return (uint64_t)rd32le(p) | ((uint64_t)rd32le(p + 4) << 32); }

/* Worker threads get explicit 8 MiB stacks: musl's default (128 KiB) is too
 * small for the encoder's stack frames, and glibc's follows ulimit -s. */
#if !defined(_WIN32)
#include <pthread.h>
static inline int lzr_pthread_create(pthread_t *t, void *(*fn)(void *), void *arg)
{
    pthread_attr_t a;
    if (pthread_attr_init(&a)) return -1;
    pthread_attr_setstacksize(&a, (size_t)8 << 20);
    int r = pthread_create(t, &a, fn, arg);
    pthread_attr_destroy(&a);
    return r;
}
#endif

/* Large tables (match-finder trees, windows) are accessed randomly; on
 * Linux, back them with transparent huge pages to cut TLB misses. */
#if defined(__linux__)
#include <sys/mman.h>
#endif
static inline void *big_alloc(size_t n, int zero)
{
#if defined(__linux__) && defined(MADV_HUGEPAGE)
    if (n >= (1u << 21)) {
        void *p = NULL;
        if (posix_memalign(&p, 1u << 21, n) != 0) return NULL;
        madvise(p, n, MADV_HUGEPAGE);
        if (zero) memset(p, 0, n);
        return p;
    }
#endif
    return zero ? calloc(1, n) : malloc(n);
}

/* Growable output buffer shared by encoder and decoder. */
typedef struct {
    uint8_t *p;
    size_t len, cap;
    int fixed;          /* memory not ours (e.g. a Python bytes): never realloc */
    size_t max;         /* 0, or the most capacity it may grow to (LZR_ERR_DST_SIZE beyond) */
} lzr_buf;

static inline int buf_reserve(lzr_buf *b, size_t extra)
{
    if (b->cap - b->len >= extra) return LZR_OK;
    if (b->fixed) return LZR_ERR_CORRUPT;   /* more output than announced */
    if (extra > SIZE_MAX - b->len) return LZR_ERR_NOMEM;
    size_t need = b->len + extra, cap = b->cap ? b->cap : 4096;
    if (b->max && need > b->max) return LZR_ERR_DST_SIZE;
    while (cap < need) cap = cap > SIZE_MAX / 2 ? need : cap * 2;
    if (b->max && cap > b->max) cap = b->max;
    uint8_t *np = (uint8_t *)realloc(b->p, cap);
    if (!np) return LZR_ERR_NOMEM;
    b->p = np;
    b->cap = cap;
    return LZR_OK;
}

static inline int buf_append(lzr_buf *b, const void *src, size_t n)
{
    if (!n) return LZR_OK;   /* b->p may still be NULL: no pointer arithmetic on it */
    int r = buf_reserve(b, n);
    if (r) return r;
    memcpy(b->p + b->len, src, n);
    b->len += n;
    return LZR_OK;
}

#endif

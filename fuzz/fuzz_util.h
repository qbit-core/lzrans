/*
 * fuzz_util.h - helpers shared by the libFuzzer harnesses in fuzz/.
 *
 * The harnesses only use the public API (include/lzr.h). Any check that
 * fails calls abort(), which libFuzzer reports as a crash with the input
 * that caused it. Parameters that are not part of the fuzzed bytes (chunk
 * sizes, thread counts) come from a PRNG seeded with a hash of the input,
 * so every run of the same input is deterministic.
 */
#ifndef LZR_FUZZ_UTIL_H
#define LZR_FUZZ_UTIL_H
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lzr.h"

/* Decoded output is capped so that one input cannot run for minutes. */
#define FZ_MAX_OUT ((size_t)32 << 20)

#define FZ_CHECK(cond)                                                              \
    do {                                                                            \
        if (!(cond)) {                                                              \
            fprintf(stderr, "%s:%d: fuzz check failed: %s\n", __FILE__, __LINE__, #cond); \
            abort();                                                                \
        }                                                                           \
    } while (0)

/* Every API result must be LZR_OK or one of the documented error codes. */
#define FZ_CHECK_CODE(r) FZ_CHECK((r) >= LZR_ERR_TRUNCATED && (r) <= 1)

/* FNV-1a of the size, the first and the last 64 bytes. */
static inline uint64_t fz_hash(const uint8_t *d, size_t n)
{
    uint64_t h = 0xcbf29ce484222325ull ^ n;
    size_t a = n < 64 ? n : 64;
    for (size_t i = 0; i < a; i++) h = (h ^ d[i]) * 0x100000001b3ull;
    for (size_t i = n > 64 ? n - 64 : n; i < n; i++) h = (h ^ d[i]) * 0x100000001b3ull;
    return h;
}

/* splitmix64 */
static inline uint64_t fz_next(uint64_t *s)
{
    uint64_t z = (*s += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

/* A buffer size for one streaming call: mostly tiny or odd sizes (the
 * edge cases), sometimes large. Never 0 unless allow0. */
static inline size_t fz_chunk(uint64_t *s, int allow0)
{
    uint64_t r = fz_next(s);
    size_t k;
    switch (r & 7) {
    case 0: k = allow0 ? 0 : 1; break;
    case 1: case 2: k = 1 + (size_t)((r >> 8) % 16); break;
    case 3: case 4: k = 1 + (size_t)((r >> 8) % 4096); break;
    case 5: k = 1 + (size_t)((r >> 8) % 300000); break;
    default: k = (size_t)1 << (10 + (r >> 8) % 11); break;
    }
    return k;
}

/* Exact-size heap copy, so ASan catches any read past the end. */
static inline uint8_t *fz_dup(const uint8_t *d, size_t n)
{
    uint8_t *p = (uint8_t *)malloc(n ? n : 1);
    if (p && n) memcpy(p, d, n);
    return p;
}

#endif

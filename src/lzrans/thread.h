/*
 * thread.h - the few threading primitives the core uses: threads (create/join),
 * mutexes and condition variables. POSIX threads everywhere except Windows,
 * where Win32 threads, SRW locks and condition variables are used (MSVC and MinGW).
 * Return values follow pthreads: 0 on success.
 */
#ifndef LZRANS_THREAD_H
#define LZRANS_THREAD_H

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <process.h>
#include <stdlib.h>

typedef HANDLE lzr_thread_t;
typedef SRWLOCK lzr_mutex_t;
typedef CONDITION_VARIABLE lzr_cond_t;

typedef struct { void *(*fn)(void *); void *arg; } lzr_thread_start_;

static unsigned __stdcall lzr_thread_tramp_(void *p)
{
    lzr_thread_start_ s = *(lzr_thread_start_ *)p;
    free(p);
    s.fn(s.arg);
    return 0;
}

/* Workers get 8 MiB of reserved stack, as glibc threads have by default. */
static inline int lzr_thread_create(lzr_thread_t *t, void *(*fn)(void *), void *arg)
{
    lzr_thread_start_ *s = (lzr_thread_start_ *)malloc(sizeof *s);
    if (!s) return -1;
    s->fn = fn;
    s->arg = arg;
    uintptr_t h = _beginthreadex(NULL, 8u << 20, lzr_thread_tramp_, s, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!h) { free(s); return -1; }
    *t = (HANDLE)h;
    return 0;
}
static inline int lzr_thread_join(lzr_thread_t t)
{
    if (WaitForSingleObject(t, INFINITE) != WAIT_OBJECT_0) return -1;
    CloseHandle(t);
    return 0;
}
static inline int lzr_mutex_init(lzr_mutex_t *m) { InitializeSRWLock(m); return 0; }
static inline void lzr_mutex_destroy(lzr_mutex_t *m) { (void)m; }
static inline void lzr_mutex_lock(lzr_mutex_t *m) { AcquireSRWLockExclusive(m); }
static inline void lzr_mutex_unlock(lzr_mutex_t *m) { ReleaseSRWLockExclusive(m); }
static inline int lzr_cond_init(lzr_cond_t *c) { InitializeConditionVariable(c); return 0; }
static inline void lzr_cond_destroy(lzr_cond_t *c) { (void)c; }
static inline void lzr_cond_wait(lzr_cond_t *c, lzr_mutex_t *m) { SleepConditionVariableSRW(c, m, INFINITE, 0); }
static inline void lzr_cond_signal(lzr_cond_t *c) { WakeConditionVariable(c); }
static inline void lzr_cond_broadcast(lzr_cond_t *c) { WakeAllConditionVariable(c); }

static inline int lzr_cpu_count(void)
{
    DWORD n = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    return n ? (int)n : 1;
}

#else /* POSIX */
#include <pthread.h>
#include <unistd.h>

typedef pthread_t lzr_thread_t;
typedef pthread_mutex_t lzr_mutex_t;
typedef pthread_cond_t lzr_cond_t;

/* Explicit 8 MiB stacks: musl's default (128 KiB) is too small for the
 * encoder's stack frames, and glibc's follows ulimit -s. */
static inline int lzr_thread_create(lzr_thread_t *t, void *(*fn)(void *), void *arg)
{
    pthread_attr_t a;
    if (pthread_attr_init(&a)) return -1;
    pthread_attr_setstacksize(&a, (size_t)8 << 20);
    int r = pthread_create(t, &a, fn, arg);
    pthread_attr_destroy(&a);
    return r;
}
static inline int lzr_thread_join(lzr_thread_t t) { return pthread_join(t, NULL); }
static inline int lzr_mutex_init(lzr_mutex_t *m) { return pthread_mutex_init(m, NULL); }
static inline void lzr_mutex_destroy(lzr_mutex_t *m) { pthread_mutex_destroy(m); }
static inline void lzr_mutex_lock(lzr_mutex_t *m) { pthread_mutex_lock(m); }
static inline void lzr_mutex_unlock(lzr_mutex_t *m) { pthread_mutex_unlock(m); }
static inline int lzr_cond_init(lzr_cond_t *c) { return pthread_cond_init(c, NULL); }
static inline void lzr_cond_destroy(lzr_cond_t *c) { pthread_cond_destroy(c); }
static inline void lzr_cond_wait(lzr_cond_t *c, lzr_mutex_t *m) { pthread_cond_wait(c, m); }
static inline void lzr_cond_signal(lzr_cond_t *c) { pthread_cond_signal(c); }
static inline void lzr_cond_broadcast(lzr_cond_t *c) { pthread_cond_broadcast(c); }

static inline int lzr_cpu_count(void)
{
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n < 1 ? 1 : (n > 1024 ? 1024 : (int)n);
}
#endif

#endif

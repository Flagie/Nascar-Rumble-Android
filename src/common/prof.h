/* Pengukur waktu ringan untuk log performa (hanya aktif di Android). */
#ifndef NR_PROF_H
#define NR_PROF_H
#include <stdint.h>
#ifdef __ANDROID__
#include <time.h>
static inline uint64_t nr_prof_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
#else
static inline uint64_t nr_prof_now(void) { return 0; }
#endif
/* nanodetik terkumpul: gambar konsol, suara, render software (SSAA/widescreen) */
extern uint64_t nr_prof_gpu, nr_prof_spu, nr_prof_swr;

/* Profiler sampling: kode hanya menandai bagian yang sedang jalan, thread
 * terpisah (android_main.c) mencuplik tandanya. Waktu bersifat eksklusif:
 * tanda terdalam yang dihitung. */
enum {
    NR_P_OFF, NR_P_LAIN, NR_P_CPU, NR_P_NATIVE, NR_P_GTE, NR_P_IO, NR_P_DMA,
    NR_P_CDROM, NR_P_MDEC, NR_P_EVENT, NR_P_GPU, NR_P_SPU, NR_P_SWR, NR_P_COUNT
};
extern int nr_prof_tag;
#if defined(__ANDROID__) || defined(NR_PROF_TEST)
static inline int nr_prof_enter(int tag)
{
    int prev = __atomic_load_n(&nr_prof_tag, __ATOMIC_RELAXED);
    __atomic_store_n(&nr_prof_tag, tag, __ATOMIC_RELAXED);
    return prev;
}
static inline void nr_prof_leave(int prev) { __atomic_store_n(&nr_prof_tag, prev, __ATOMIC_RELAXED); }
#else
static inline int nr_prof_enter(int tag) { (void)tag; return 0; }
static inline void nr_prof_leave(int prev) { (void)prev; }
#endif
/* jalankan satu pernyataan di bawah tanda tertentu */
#define NR_PROF(tag, stmt) do { int prof_prev_ = nr_prof_enter(tag); stmt; nr_prof_leave(prof_prev_); } while (0)
#endif

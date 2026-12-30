#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* sched_getcpu */
#endif
#include "debugkit.h"
#include "dbg_sysinfo.h"
#include <stdarg.h>
#include <stdio.h>
#include <time.h>
#ifdef __ANDROID__
#include <android/log.h>
#endif

static struct {
    const char *name;
    double start, sum, max, frame;
    unsigned calls;
} sec[DBG_MAX_SECTIONS];
static int nsec, frames, slow;
static double mark, work_sum, work_max, last_thermal;
static FILE *out;
static char summary[96];

double dbg_now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

void dbg_open(const char *path)
{
    dbg_close();
    if (path) out = fopen(path, "w");
    mark = dbg_now_ms();
}

void dbg_close(void) { if (out) fclose(out); out = NULL; }
int dbg_enabled(void) { return out != NULL; }

void dbg_log(const char *tag, const char *fmt, ...)
{
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
#ifdef __ANDROID__
    __android_log_print(ANDROID_LOG_INFO, "debugkit", "%s %s", tag, msg);
#endif
    if (out) {
        fprintf(out, "%.3f %-6s %s\n", dbg_now_ms() / 1000.0, tag, msg);
        fflush(out); /* supaya tidak hilang kalau game crash */
    }
}

int dbg_section(const char *name)
{
    if (nsec >= DBG_MAX_SECTIONS) return -1;
    sec[nsec].name = name;
    return nsec++;
}

void dbg_begin(int id) { if (id >= 0 && id < nsec) sec[id].start = dbg_now_ms(); }

void dbg_end(int id)
{
    if (id < 0 || id >= nsec) return;
    sec[id].frame += dbg_now_ms() - sec[id].start;
    sec[id].calls++;
}

void dbg_frame(double work_ms, double budget_ms)
{
    int i;
    double now, fps;
    work_sum += work_ms;
    if (work_ms > work_max) work_max = work_ms;
    if (work_ms > budget_ms) slow++;
    for (i = 0; i < nsec; i++) {
        sec[i].sum += sec[i].frame;
        if (sec[i].frame > sec[i].max) sec[i].max = sec[i].frame;
        sec[i].frame = 0;
    }
    if (++frames < 60) return;

    now = dbg_now_ms();
    fps = now > mark ? 60000.0 / (now - mark) : 0;
    snprintf(summary, sizeof(summary), "%.0f fps %.1f ms lambat %d", fps, work_sum / 60, slow);
    dbg_log("perf", "%.1f fps | total rata/maks %.1f/%.1f ms | lambat %d/60", fps, work_sum / 60, work_max, slow);
    for (i = 0; i < nsec; i++) {
        dbg_log("bagian", "%s rata/maks %.2f/%.2f ms, %u panggilan/frame",
                sec[i].name, sec[i].sum / 60, sec[i].max, sec[i].calls / 60);
        sec[i].sum = sec[i].max = 0;
        sec[i].calls = 0;
    }
#ifdef __linux__
    if (now - last_thermal >= 10000.0) { /* batas Android: jangan sering-sering */
        int status, cpu = sched_getcpu();
        float room;
        nr_thermal(&status, &room);
        dbg_log("panas", "status %d headroom %.2f | core %d di %ld/%ld MHz", status, (double)room, cpu,
                nr_cpu_khz(cpu, "scaling_cur_freq") / 1000, nr_cpu_khz(cpu, "cpuinfo_max_freq") / 1000);
        last_thermal = now;
    }
#endif
    mark = now;
    frames = slow = 0;
    work_sum = work_max = 0;
}

const char *dbg_summary(void) { return summary; }

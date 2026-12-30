#ifndef DBG_CRASH_H
#define DBG_CRASH_H

#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

#ifdef __cplusplus
extern "C" {
#endif

static char g_dbg_crash_path[512];

static void dbg_crash_handler(int sig) {
    if (g_dbg_crash_path[0]) {
        int fd = open(g_dbg_crash_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fd >= 0) {
            const char *name = "UNKNOWN";
            if (sig == SIGSEGV) name = "SIGSEGV";
            else if (sig == SIGABRT) name = "SIGABRT";
            else if (sig == SIGBUS)  name = "SIGBUS";
            else if (sig == SIGFPE)  name = "SIGFPE";
            else if (sig == SIGILL)  name = "SIGILL";
            const char *prefix = "\n[CRASH] signal=";
            (void)write(fd, prefix, strlen(prefix));
            (void)write(fd, name, strlen(name));
            (void)write(fd, "\n", 1);
            close(fd);
        }
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

static inline void dbg_crash_install(const char *log_path) {
    if (log_path && log_path[0]) {
        strncpy(g_dbg_crash_path, log_path, sizeof(g_dbg_crash_path) - 1);
        g_dbg_crash_path[sizeof(g_dbg_crash_path) - 1] = '\0';
    }
    signal(SIGSEGV, dbg_crash_handler);
    signal(SIGABRT, dbg_crash_handler);
    signal(SIGBUS,  dbg_crash_handler);
    signal(SIGFPE,  dbg_crash_handler);
    signal(SIGILL,  dbg_crash_handler);
}

#ifdef __cplusplus
}
#endif

#endif /* DBG_CRASH_H */

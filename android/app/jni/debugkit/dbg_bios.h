#ifndef DBG_BIOS_H
#define DBG_BIOS_H

#include <sys/stat.h>
#include "debugkit.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int dbg_bios_check(const char *path, long expected_size) {
    if (!path || !path[0]) {
        dbg_log("bios", "MISSING path kosong");
        return 0;
    }
    struct stat st;
    if (stat(path, &st) != 0) {
        dbg_log("bios", "MISSING path=%s", path);
        return 0;
    }
    long sz = (long)st.st_size;
    if (expected_size > 0 && sz != expected_size) {
        dbg_log("bios", "SIZE_MISMATCH path=%s size=%ld expected=%ld", path, sz, expected_size);
        return 0;
    }
    dbg_log("bios", "OK path=%s size=%ld", path, sz);
    return 1;
}

static inline void dbg_bios_load_result(const char *path, int ok) {
    dbg_log("bios", "load=%s path=%s", ok ? "OK" : "FAIL", path ? path : "(null)");
}

#ifdef __cplusplus
}
#endif

#endif /* DBG_BIOS_H */

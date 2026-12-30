#ifndef DBG_GPU_H
#define DBG_GPU_H

#include "debugkit.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Definisikan DBG_ENABLE_GLES sebelum include jika file sudah memakai <GLES2/gl2.h> atau <GLES3/gl3.h>. */
#ifdef DBG_ENABLE_GLES
static inline void dbg_gpu_info(void) {
    const char *vendor   = (const char *)glGetString(GL_VENDOR);
    const char *renderer = (const char *)glGetString(GL_RENDERER);
    const char *version  = (const char *)glGetString(GL_VERSION);
    dbg_log("gpu", "vendor=%s renderer=%s version=%s",
            vendor ? vendor : "?", renderer ? renderer : "?", version ? version : "?");
}

static inline void dbg_gl_check(const char *where) {
    GLenum err;
    while ((err = glGetError()) != GL_NO_ERROR) {
        dbg_log("gpu", "GL_ERROR 0x%x di %s", (unsigned)err, where ? where : "?");
    }
}

static inline void dbg_shader_log(GLuint shader, const char *label) {
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[512];
        buf[0] = '\0';
        glGetShaderInfoLog(shader, (GLsizei)sizeof(buf), NULL, buf);
        dbg_log("shader", "COMPILE_FAIL %s: %s", label ? label : "?", buf);
    }
}
#endif /* DBG_ENABLE_GLES */

#ifdef __cplusplus
}
#endif

#endif /* DBG_GPU_H */

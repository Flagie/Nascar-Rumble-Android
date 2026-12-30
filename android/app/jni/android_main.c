/* Frontend Android: gambar (software), suara, tombol sentuh dan gamepad. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* sched_getcpu */
#endif
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdlib.h>
#ifdef __ANDROID__
#include <jni.h>
#include <dlfcn.h>
#include <unistd.h>
#include <sys/types.h>
#endif
#include "app/app.h"
#include "common/prof.h"
#include "sysinfo.h"
#include "common/paths.h"
#include "render/rlist.h"
#include "render/gpu_replay.h"
#include "platform/video.h"
#include "ui/font.h"
#include "debugkit.h"
#include "dbg_audio.h"
#include "dbg_bios.h"
#include "dbg_memcard.h"
#include "dbg_memory.h"
#include "dbg_crash.h"
#include "dbg_framestats.h"

extern bool nr_ws_menu_stretch;

#ifdef __ANDROID__
#include <pthread.h>
#include <time.h>
static const char *const prof_name[NR_P_COUNT] = {
    "", "lain", "cpu-interpreter", "native", "gte", "bus-io", "dma", "cdrom", "mdec", "event", "gambar-konsol", "suara", "render-software"
};
static unsigned prof_hits[NR_P_COUNT];
static int prof_run;
static pthread_t prof_thread;
/* cuplik tiap 0,4-0,6 ms (diacak supaya tidak sinkron dengan irama game) */
static void *prof_sampler(void *arg)
{
    unsigned seed = 1;
    (void)arg;
    while (__atomic_load_n(&prof_run, __ATOMIC_RELAXED)) {
        struct timespec ts = { 0, 0 };
        int tag;
        seed = seed * 1103515245u + 12345u;
        ts.tv_nsec = 400000 + (long)((seed >> 16) % 200000u);
        nanosleep(&ts, NULL);
        tag = __atomic_load_n(&nr_prof_tag, __ATOMIC_RELAXED);
        if (tag > NR_P_OFF && tag < NR_P_COUNT) __atomic_fetch_add(&prof_hits[tag], 1u, __ATOMIC_RELAXED);
    }
    return NULL;
}
static void prof_report(double emu_ms)
{
    unsigned n[NR_P_COUNT], total = 0;
    char line[640];
    size_t len = 0;
    int i;
    for (i = 1; i < NR_P_COUNT; i++) total += n[i] = __atomic_exchange_n(&prof_hits[i], 0u, __ATOMIC_RELAXED);
    if (!total) return;
    line[0] = 0;
    for (i = 1; i < NR_P_COUNT && len < sizeof(line); i++)
        len += (size_t)SDL_snprintf(line + len, sizeof(line) - len, " %s %.2f (%.0f%%)",
                prof_name[i], emu_ms * n[i] / total, 100.0 * n[i] / total);
    NR_INFO("prof", "ms per frame:%s | %u cuplikan", line, total);
}
#endif
extern bool nr_ws_hud_edges;
extern int nr_ws_num, nr_ws_den; /* src/psx/gpu.c */
extern bool nr_pgxp_light;        /* src/psx/gpu.c */
extern float nr_pgxp_far;         /* src/psx/gpu.c */
extern bool nr_gpu_skip_sw;      /* src/psx/gpu.c */
static float wide_ar = 16.0f / 9.0f;
static bool stretch;
static bool widehud; /* HUD balapan menempel ke tepi layar */

#define FPS (53693175.0 / (3413.0 * 263.0))

typedef struct { u16 bit; const char *name; float x, y; } button; /* x,y: pecahan layar */
static const button B[] = {
    { PAD_UP, "UP", .11f, .55f }, { PAD_DOWN, "DN", .11f, .87f },
    { PAD_LEFT, "LT", .04f, .71f }, { PAD_RIGHT, "RT", .18f, .71f },
    { PAD_TRIANGLE, "TRI", .89f, .55f }, { PAD_CROSS, "X", .89f, .87f },
    { PAD_SQUARE, "SQ", .82f, .71f }, { PAD_CIRCLE, "O", .96f, .71f },
    { PAD_L2, "L2", .05f, .10f }, { PAD_L1, "L1", .05f, .30f },
    { PAD_R2, "R2", .95f, .10f }, { PAD_R1, "R1", .95f, .30f },
    { PAD_SELECT, "SEL", .40f, .94f }, { PAD_START, "STA", .60f, .94f },
};
#define NB ((int)SDL_arraysize(B))

/* ---- statistik performa: dirangkum tiap 60 frame ---- */
typedef struct { Uint64 sum, max; } stat_ns;
static struct {
    stat_ns emu, img, pres, work;
    int slow, starved;
    Uint64 prims, flips, cmds;
} st;

static void stat_add(stat_ns *s, Uint64 v) { s->sum += v; if (v > s->max) s->max = v; }
#define AVG_MS(s) ((double)(s).sum / 60e6)
#define MAX_MS(s) ((double)(s).max / 1e6)

#ifdef __ANDROID__
/* tombol sentuh digambar di Java (RumbleTouchOverlay); bit aktif-rendah */
static SDL_AtomicInt touch_mask;

/* Android Performance Hint API (ADPF, API 31+), dimuat dinamis agar tetap jalan di API lama */
typedef struct APerformanceHintManager APerformanceHintManager;
typedef struct APerformanceHintSession APerformanceHintSession;
typedef APerformanceHintManager *(*pfn_adpf_getManager)(void);
typedef APerformanceHintSession *(*pfn_adpf_createSession)(APerformanceHintManager *, const int32_t *, size_t, int64_t);
typedef int (*pfn_adpf_report)(APerformanceHintSession *, int64_t);
typedef void (*pfn_adpf_close)(APerformanceHintSession *);

static struct {
    APerformanceHintSession *session;
    pfn_adpf_report report;
    pfn_adpf_close close;
} adpf;

static void adpf_init(int64_t target_ns)
{
    void *lib = dlopen("libandroid.so", RTLD_LAZY);
    pfn_adpf_getManager get_mgr;
    pfn_adpf_createSession create;
    APerformanceHintManager *mgr;
    int32_t tid;
    if (!lib) return;
    get_mgr = (pfn_adpf_getManager)dlsym(lib, "APerformanceHint_getManager");
    create = (pfn_adpf_createSession)dlsym(lib, "APerformanceHint_createSession");
    adpf.report = (pfn_adpf_report)dlsym(lib, "APerformanceHint_reportActualWorkDuration");
    adpf.close = (pfn_adpf_close)dlsym(lib, "APerformanceHint_closeSession");
    if (!get_mgr || !create || !adpf.report) return;
    mgr = get_mgr();
    if (!mgr) return;
    tid = (int32_t)gettid();
    adpf.session = create(mgr, &tid, 1, target_ns);
    if (adpf.session) NR_INFO("perf", "ADPF performance hint session aktif (target %.2f ms)", (double)target_ns / 1e6);
}

static void adpf_report(Uint64 work_ns)
{
    if (adpf.session && adpf.report && work_ns > 0) adpf.report(adpf.session, (int64_t)work_ns);
}

static void adpf_shutdown(void)
{
    if (adpf.session && adpf.close) adpf.close(adpf.session);
    adpf.session = NULL;
}

JNIEXPORT void JNICALL
Java_org_libsdl_app_GameActivity_nativeTouchInput(JNIEnv *env, jclass cls, jint mask, jint x, jint y)
{
    (void)env; (void)cls; (void)x; (void)y;
    SDL_SetAtomicInt(&touch_mask, ~mask & 0xFFFF);
}
#else
static u16 read_touch(int w, int h)
{
    u16 m = 0;
    int nd = 0, nf, d, f, i;
    float r = h * 0.095f;
    SDL_TouchID *dev = SDL_GetTouchDevices(&nd);
    for (d = 0; d < nd; d++) {
        SDL_Finger **fg = SDL_GetTouchFingers(dev[d], &nf);
        for (f = 0; fg && f < nf; f++)
            for (i = 0; i < NB; i++) {
                float dx = fg[f]->x * w - B[i].x * w, dy = fg[f]->y * h - B[i].y * h;
                if (dx * dx + dy * dy < r * r) m |= B[i].bit;
            }
        SDL_free(fg);
    }
    SDL_free(dev);
    return m;
}
#endif

static int stick_dead = 6000; /* diatur dari tab Kontrol */

static u16 read_gamepad(SDL_Gamepad *g)
{
    static const struct { SDL_GamepadButton s; u16 bit; } map[] = {
        { SDL_GAMEPAD_BUTTON_SOUTH, PAD_CROSS }, { SDL_GAMEPAD_BUTTON_EAST, PAD_CIRCLE },
        { SDL_GAMEPAD_BUTTON_WEST, PAD_SQUARE }, { SDL_GAMEPAD_BUTTON_NORTH, PAD_TRIANGLE },
        { SDL_GAMEPAD_BUTTON_DPAD_UP, PAD_UP }, { SDL_GAMEPAD_BUTTON_DPAD_DOWN, PAD_DOWN },
        { SDL_GAMEPAD_BUTTON_DPAD_LEFT, PAD_LEFT }, { SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PAD_RIGHT },
        { SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PAD_L1 }, { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_R1 },
        { SDL_GAMEPAD_BUTTON_START, PAD_START }, { SDL_GAMEPAD_BUTTON_BACK, PAD_SELECT },
    };
    u16 m = 0;
    int i;
    Sint16 x, y;
    if (!g) return 0;
    for (i = 0; i < (int)SDL_arraysize(map); i++)
        if (SDL_GetGamepadButton(g, map[i].s)) m |= map[i].bit;
    x = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX);
    y = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY);
    if (x < -stick_dead) m |= PAD_LEFT;
    if (x > stick_dead) m |= PAD_RIGHT;
    if (y < -stick_dead) m |= PAD_UP;
    if (y > stick_dead) m |= PAD_DOWN;
    if (SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 8000) m |= PAD_L2;
    if (SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 8000) m |= PAD_R2;
    return m;
}

/* "Info di layar": baris pengaturan dan baris performa */
static bool show_info;
static bool info_full; /* rincian hanya saat Log debug = On */
static char info_cfg[40], info_perf[40];
static int info_rev;

static void draw(SDL_Renderer *ren, SDL_Texture *tex, int pw, int ph, bool wide, u16 down, float fps)
{
    int w, h, i;
    SDL_FRect src = { 0, 0, (float)pw, (float)ph }, dst;
    SDL_GetRenderOutputSize(ren, &w, &h);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    /* 3D balapan 16:9; menu dan video tetap 4:3 supaya tidak gepeng */
    float ar = wide ? wide_ar : 4.0f / 3.0f;
    dst.h = (float)h; dst.w = h * ar;
    if (dst.w > w) { dst.w = (float)w; dst.h = w / ar; }
    dst.x = (w - dst.w) / 2; dst.y = (h - dst.h) / 2;
    if (stretch) { dst.x = 0; dst.y = 0; dst.w = (float)w; dst.h = (float)h; }
    if (tex) SDL_RenderTexture(ren, tex, &src, &dst);
#ifndef __ANDROID__
    for (i = 0; i < NB; i++) {
        float s = h * 0.12f, scale = h / 300.0f;
        SDL_FRect r = { B[i].x * w - s / 2, B[i].y * h - s / 2, s, s };
        SDL_SetRenderDrawColor(ren, 255, 255, 255, (down & B[i].bit) ? 120 : 45);
        SDL_RenderFillRect(ren, &r);
        SDL_SetRenderDrawColor(ren, 255, 255, 255, 200);
        SDL_SetRenderScale(ren, scale, scale);
        SDL_RenderDebugText(ren, B[i].x * w / scale - 4.0f * SDL_strlen(B[i].name), B[i].y * h / scale - 4, B[i].name);
        SDL_SetRenderScale(ren, 1, 1);
    }
#else
    (void)down; (void)i;
#endif
    SDL_SetRenderDrawColor(ren, 255, 255, 255, 200);
    SDL_SetRenderScale(ren, h / 360.0f, h / 360.0f);
    if (show_info) {
        if (info_full) {
            SDL_RenderDebugTextFormat(ren, 117, 4, "%.0f FPS %s", fps, SDL_GetRendererName(ren)); /* pojok kiri atas */
            SDL_RenderDebugText(ren, 117, 14, info_cfg);
            SDL_RenderDebugText(ren, 117, 24, info_perf);
        } else {
            SDL_RenderDebugTextFormat(ren, 117, 4, "%.0f FPS", fps);
        }
    }
    SDL_SetRenderScale(ren, 1, 1);
    SDL_RenderPresent(ren);
}

#ifdef __ANDROID__
static SDL_AtomicInt picked;
static char picked_path[2048];

static void SDLCALL on_pick(void *user, const char *const *files, int filter)
{
    (void)user; (void)filter;
    if (files && files[0]) SDL_strlcpy(picked_path, files[0], sizeof(picked_path));
    SDL_SetAtomicInt(&picked, 1);
}

static void status(SDL_Renderer *ren, const char *msg, int mb)
{
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
    SDL_SetRenderScale(ren, 3, 3);
    SDL_RenderDebugTextFormat(ren, 10, 30, "%s %d MB", msg, mb);
    SDL_SetRenderScale(ren, 1, 1);
    SDL_RenderPresent(ren);
}

/* Pertama kali dibuka: pilih file .bin, salin ke aplikasi, buat game.cue */
static bool import_disc(SDL_Renderer *ren, const char *home, const char *cue)
{
    static const char text[] = "FILE \"game.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n";
    static Uint8 buf[1 << 20];
    char dir[1024], bin[1100], tmp[1100];
    SDL_IOStream *in, *out;
    SDL_Event e;
    Sint64 total = 0;
    size_t n;
    bool ok = true;

    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "NASCAR Rumble",
        "Pilih file .bin disc NASCAR Rumble USA (SLUS-01068) milik kamu.", NULL);
    SDL_SetAtomicInt(&picked, 0);
    picked_path[0] = 0;
    SDL_ShowOpenFileDialog(on_pick, NULL, NULL, NULL, 0, NULL, false);
    while (!SDL_GetAtomicInt(&picked)) {
        while (SDL_PollEvent(&e)) if (e.type == SDL_EVENT_QUIT) return false;
        SDL_Delay(50);
    }
    if (!picked_path[0]) return false;

    SDL_snprintf(dir, sizeof(dir), "%s/disc", home);
    SDL_snprintf(bin, sizeof(bin), "%s/game.bin", dir);
    SDL_snprintf(tmp, sizeof(tmp), "%s/game.tmp", dir);
    SDL_CreateDirectory(dir);
    in = SDL_IOFromFile(picked_path, "rb");
    out = in ? SDL_IOFromFile(tmp, "wb") : NULL;
    if (!out) { if (in) SDL_CloseIO(in); return false; }
    while ((n = SDL_ReadIO(in, buf, sizeof(buf))) > 0) {
        if (SDL_WriteIO(out, buf, n) != n) { ok = false; break; }
        total += (Sint64)n;
        SDL_PumpEvents();
        status(ren, "Menyalin disc...", (int)(total >> 20));
    }
    if (SDL_GetIOStatus(in) != SDL_IO_STATUS_EOF) ok = false;
    SDL_CloseIO(in);
    if (!SDL_CloseIO(out)) ok = false;
    if (!ok || !total || total % 2352 || !SDL_RenamePath(tmp, bin) || !SDL_SaveFile(cue, text, sizeof(text) - 1)) {
        SDL_RemovePath(tmp);
        return false;
    }
    return true;
}
#endif

int main(int argc, char **argv)
{
    static nr_app a;
    static s16 pcm[4096 * 2];
    char disc[1024], logf[1024];
    char *args[24];
    int nargs = 2, i;
    bool sharp = false, gpu = false, synced = false;
    nr_vbackend vb;
    nr_canvas cv = { 0 };
    const char *api = NULL;
    const char *home;
    SDL_Window *win;
    SDL_Renderer *ren;
    SDL_Texture *tex = NULL;
    SDL_AudioStream *au;
    SDL_Gamepad *pad = NULL;
    SDL_AudioSpec spec = { SDL_AUDIO_S16, 2, 44100 };
    int tw = 0, th = 0, frames = 0;
    float fps = 0;
    Uint64 next, mark, step = (Uint64)(1e9 / FPS);
    bool run = true, info_done = false;
    bool cap30 = false; /* Batas FPS dari menu: tampilkan 1 dari 2 frame */
    float audio_ratio = 1.0f, audio_ratio_applied = 1.0f;
    bool audio_started = false;
    int underrun_logged = 0;
    Uint64 t0, t1, t2, t3;

    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1"); /* Back tidak menutup game */
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) return 1;
#ifdef __ANDROID__
    home = SDL_GetAndroidInternalStoragePath();
    setenv("HOME", home, 1);
    SDL_snprintf(disc, sizeof(disc), "%s/disc/game.cue", home);
#else
    home = ".";
    SDL_strlcpy(disc, argc > 1 ? argv[1] : "disc/game.cue", sizeof(disc));
#endif
    win = SDL_CreateWindow("NASCAR Rumble", 960, 540, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_OPENGL);
    /* API penampil gambar dari menu; kalau HP tidak mendukung, pakai otomatis */
    for (i = 1; i + 1 < argc; i++)
        if (!SDL_strcmp(argv[i], "--present")) api = argv[i + 1];
    ren = win ? SDL_CreateRenderer(win, api) : NULL;
    if (!ren && win && api) ren = SDL_CreateRenderer(win, NULL);
    if (!ren) { SDL_Quit(); return 1; }
#ifdef __ANDROID__
    if (!SDL_GetPathInfo(disc, NULL) && !import_disc(ren, home, disc)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "NASCAR Rumble", "Disc belum dipilih atau bukan file .bin yang valid. Buka lagi untuk mencoba.", NULL);
        SDL_Quit();
        return 1;
    }
#endif
    SDL_SetWindowFullscreen(win, true); /* pulihkan setelah pemilih file */
    SDL_snprintf(logf, sizeof(logf), "%s/nrengine.log", home);
    nr_paths_init();
    /* satu file log gabungan (nrengine.log) hanya kalau Log debug = On di launcher */
    {
        bool log_on = false;
        for (i = 1; i < argc; i++)
            if (!SDL_strcmp(argv[i], "--log")) { log_on = true; break; }
        if (log_on) {
            nr_log_set_file(logf);
            info_full = true;
            dbg_open(logf);
            dbg_crash_install(logf);
            dbg_memory_log("mem");
        } else {
            dbg_open(NULL);
        }
    }
#ifdef __ANDROID__
    /* sampler hanya jalan kalau Log debug = On */
    if (dbg_enabled()) {
        prof_run = 1;
        if (pthread_create(&prof_thread, NULL, prof_sampler, NULL) != 0) prof_run = 0;
    }
#endif
    int dbg_sec_emu = dbg_section("emu");
    int dbg_sec_img = dbg_section("gambar");
    NR_INFO("render", "display API: %s", SDL_GetRendererName(ren));
    nr_options_default(&a.opt);
    args[0] = "nrengine"; args[1] = disc;
    for (i = 1; i < argc && nargs < 24; i++) {
        if (!SDL_strcmp(argv[i], "--sharp")) sharp = true; /* khusus Android */
        else if (!SDL_strcmp(argv[i], "--stretch")) stretch = true;
        else if (!SDL_strcmp(argv[i], "--wide-hud")) widehud = true;
        else if (!SDL_strncmp(argv[i], "--stick=", 8)) stick_dead = SDL_atoi(argv[i] + 8);
        else if (!SDL_strcmp(argv[i], "--info")) show_info = true;
        else if (!SDL_strcmp(argv[i], "--pgxp-light")) nr_pgxp_light = true;
        else if (!SDL_strncmp(argv[i], "--pgxp-far=", 11)) nr_pgxp_far = (float)SDL_atoi(argv[i] + 11);
        else if (!SDL_strcmp(argv[i], "--gpu")) { gpu = true; nr_gpu_skip_sw = true; }
        else if (!SDL_strncmp(argv[i], "--fps=", 6)) cap30 = SDL_atoi(argv[i] + 6) == 30;
        else if (!SDL_strcmp(argv[i], "--log")) continue; /* sudah dipakai di atas */
        else if (!SDL_strcmp(argv[i], "--present") && i + 1 < argc) i++; /* sudah dipakai di atas */
        else if (!SDL_strcmp(argv[i], "--wide-aspect") && i + 1 < argc) {
            int n = SDL_atoi(argv[++i]);
            if (n == 20) { nr_ws_num = 3; nr_ws_den = 5; wide_ar = 20.0f / 9.0f; }
            else if (n == 21) { nr_ws_num = 4; nr_ws_den = 7; wide_ar = 21.0f / 9.0f; }
        }
        else args[nargs++] = argv[i];
    }
    if (!nr_options_parse(&a.opt, nargs, args) || !nr_app_start(&a)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "NASCAR Rumble", "Game gagal dimulai: disc tidak cocok atau rusak. Buka lagi untuk memilih disc.", NULL);
#ifdef __ANDROID__
        SDL_RemovePath(disc); /* supaya bisa memilih ulang */
#endif
        nr_app_shutdown(&a);
        SDL_Quit();
        return 1;
    }
    /* pasang setelan gambar: tanpa ini resolusi, widescreen, PGXP, dll. diabaikan */
    nr_ws_hud_edges = widehud; /* tab Modifikasi */
    if (gpu) {
        /* renderer GPU (OpenGL ES 3): menggantikan SDL_Renderer di jendela ini */
        char err[700] = "";
        SDL_DestroyRenderer(ren);
        ren = NULL;
        a.opt.gfx.vsync = false; /* kecepatan sudah diatur loop di bawah */
        if (sharp) a.opt.gfx.scaling = GFX_SCALE_NEAREST;
        nr_video_stretch = stretch;
        nr_ws_menu_stretch = stretch;
        nr_video_wide_ar = a.opt.gfx.widescreen ? wide_ar : 0.0f;
        nr_vb_opengl_create(&vb);
        if (vb.init(&vb, win, &a.opt.gfx, err, sizeof(err))) {
            a.gpu_backend = true;
            NR_INFO("render", "GPU renderer: %s", vb.description);
        } else {
            NR_ERR("render", "GPU renderer gagal, pakai CPU: %s", err);
            if (vb.impl) vb.shutdown(&vb);
            gpu = false;
            ren = SDL_CreateRenderer(win, NULL);
            if (!ren) { nr_app_shutdown(&a); SDL_Quit(); return 1; }
        }
    }
    nr_app_set_gfx(&a, &a.opt.gfx);
    if (gpu) nr_app_enable_recording(&a, true);
    else SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    au = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (au) {
        SDL_ResumeAudioStreamDevice(au);
        dbg_audio_init(spec.freq, spec.channels, 4096);
    } else {
        dbg_audio_error(SDL_GetError(), -1);
    }
    next = mark = SDL_GetTicksNS();

    while (run && !a.p->halted) {
        SDL_Event e;
        int w, h, pw, ph, nh;
        u32 n;
        u16 down;
        const u32 *px;
        Uint64 now;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) run = false;
            else if (e.type == SDL_EVENT_WILL_ENTER_BACKGROUND) { NR_INFO("app", "ke latar belakang (frame %u)", (unsigned)a.frame); hle_flush_memcards(a.p); }
            else if (e.type == SDL_EVENT_DID_ENTER_FOREGROUND) NR_INFO("app", "kembali ke layar (frame %u)", (unsigned)a.frame);
            else if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad) pad = SDL_OpenGamepad(e.gdevice.which);
            else if (e.type == SDL_EVENT_GAMEPAD_REMOVED && pad && e.gdevice.which == SDL_GetGamepadID(pad)) { SDL_CloseGamepad(pad); pad = NULL; }
        }
        SDL_GetWindowSizeInPixels(win, &w, &h);
#ifdef __ANDROID__
        down = (u16)SDL_GetAtomicInt(&touch_mask) | read_gamepad(pad);
#else
        down = read_touch(w, h) | read_gamepad(pad);
#endif
        a.pad_pressed[0] = down;
        if (!info_done) {
            const nr_gfx_settings *g = &a.opt.gfx;
            NR_INFO("info", "renderer=%s skala=%dx AA=%dx filter=%d warna24=%d pgxp=%d widescreen=%d rasio=%.2f tajam=%d stretch=%d",
                    gpu ? "GPU" : "CPU", g->internal_scale, g->antialias, g->texture_filter, (int)g->true_color,
                    (int)g->pgxp, (int)g->widescreen, (double)wide_ar, (int)sharp, (int)stretch);
            NR_INFO("info", "layar=%dx%d core=%d RAM=%d MB", w, h, SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM());
            {
                char range[16] = "off";
                if (g->pgxp && nr_pgxp_far > 0) SDL_snprintf(range, sizeof(range), "%d", (int)nr_pgxp_far);
                else if (g->pgxp) SDL_strlcpy(range, "all", sizeof(range));
                SDL_snprintf(info_cfg, sizeof(info_cfg), "%dx %.2f PGXP%s:%s F%d AA%d", g->internal_scale,
                        (double)(g->widescreen ? wide_ar : 4.0f / 3.0f),
                        g->pgxp && nr_pgxp_light ? "-L" : "", range, g->texture_filter,
                        g->antialias > 1 ? g->antialias : 1);
                NR_INFO("info", "%s", info_cfg);
                if (dbg_enabled())
                    dbg_log("setelan", "%s renderer=%s batas_fps=%d", info_cfg,
                            gpu ? "GPU" : "CPU", cap30 ? 30 : 60);
            }
            info_done = true;
        }
        t0 = SDL_GetTicksNS();
        if (dbg_enabled()) dbg_begin(dbg_sec_emu);
        nr_app_frame(&a);
        if (dbg_enabled()) dbg_end(dbg_sec_emu);
        t1 = SDL_GetTicksNS();
        if (a.rec) st.cmds += a.rec->n;
        /* Android bisa mematikan aplikasi kapan saja: simpan memory card tiap ~2 detik
         * (hanya menulis kalau isinya berubah) */
        if (a.frame % 120 == 0) hle_flush_memcards(a.p);

        n = spu_pull_audio(a.p, pcm, 4096);
        if (au) {
            const int target_q = 44100 * 4 * 8 / 100; /* ~80 ms target buffer */
            const int max_q = 44100 * 4 * 20 / 100;   /* buang sampel hanya jika > ~200 ms */
            int queued = SDL_GetAudioStreamQueued(au);
            if (queued >= 0) {
                if (queued > 0 || n > 0) audio_started = true;
                if (audio_started && queued == 0) {
                    st.starved++;
                    if (dbg_enabled() && underrun_logged < 3) {
                        dbg_audio_underrun(0, st.starved);
                        underrun_logged++;
                    }
                }
                if (audio_started) {
                    float err = (float)(queued - target_q) / (float)target_q;
                    float want;
                    if (queued < target_q) {
                        if (err < -1.0f) err = -1.0f;
                        want = 1.0f + 0.30f * err; /* turun halus sampai 0.70x saat fps melambat */
                    } else {
                        if (err > 1.0f) err = 1.0f;
                        want = 1.0f + 0.04f * err; /* kejar halus sampai 1.04x */
                    }
                    audio_ratio += (want - audio_ratio) * 0.12f;
                    if (SDL_fabsf(audio_ratio - audio_ratio_applied) >= 0.003f) {
                        SDL_SetAudioStreamFrequencyRatio(au, audio_ratio);
                        audio_ratio_applied = audio_ratio;
                    }
                }
                if (n && queued < max_q) SDL_PutAudioStreamData(au, pcm, (int)n * 4);
            }
        }

        t2 = SDL_GetTicksNS();
        if (dbg_enabled()) dbg_begin(dbg_sec_img);
        if (gpu) {
            nr_vpresent pr;
            char text[32];
            SDL_zero(pr);
            pr.win_w = w; pr.win_h = h;
            pr.frame = (u32)a.frame;
            if (!synced) { vb.sync(&vb, a.p->gpu.vram); synced = true; }
            else vb.execute(&vb, a.rec);
            if (a.rec && !a.rec->display.rgb24) {
                pr.use_hires = true;
                pr.display = &a.rec->display;
                pr.native_w = a.rec->display.width;
                pr.native_h = a.rec->display.height;
            } else { /* video 24-bit */
                pr.picture = nr_app_picture(&a, &pr.pic_w, &pr.pic_h, &nh);
                pr.native_w = pr.pic_w; pr.native_h = nh;
            }
            pr.pillarbox = a.opt.gfx.widescreen && a.rec && a.rec->display.pillarbox;
            if (h > 0 && nr_canvas_resize(&cv, 256, 32)) {
                static int last_fps_int = -1, last_rev = -1;
                int fps_int = (int)(fps + 0.5f);
                /* jangan pakai perubahan di frame yang tidak ditampilkan (batas 30 FPS), nanti teks baru tidak pernah diunggah */
                if ((!cap30 || (a.frame & 1) == 0) && (fps_int != last_fps_int || info_rev != last_rev)) {
                    nr_canvas_clear(&cv);
                    if (show_info) {
                        SDL_snprintf(text, sizeof(text), info_full ? "%d FPS GPU" : "%d FPS", fps_int);
                        nr_canvas_text(&cv, 0, 0, 1, 0xFFFFFFFFu, text);
                        if (info_full) {
                            nr_canvas_text(&cv, 0, 11, 1, 0xFFFFFFFFu, info_cfg);
                            nr_canvas_text(&cv, 0, 22, 1, 0xFFFFFFFFu, info_perf);
                        }
                    }
                    last_fps_int = fps_int;
                    last_rev = info_rev;
                    pr.overlay_unchanged = false;
                } else {
                    pr.overlay_unchanged = true;
                }
                pr.overlay = &cv;
                pr.overlay_x = (117 * h) / 360; /* digeser sekitar 2 cm ke kanan */
                pr.overlay_y = (4 * h) / 360;
                pr.overlay_w = (256 * h) / 360;
                pr.overlay_h = (32 * h) / 360;
            }
            {
                /* diagnosa: catat area gambar setiap kali berubah */
                static int lw = -1, lh = -1;
                int rx, ry, rw, rh;
                nr_video_frame_rect(&a.opt.gfx, &pr, w, h, pr.native_w, pr.native_h, &rx, &ry, &rw, &rh);
                if (rw != lw || rh != lh) {
                    NR_INFO("layar", "gambar %d,%d %dx%d jendela %dx%d stretch=%d menu43=%d",
                            rx, ry, rw, rh, w, h, (int)nr_video_stretch, (int)pr.pillarbox);
                    lw = rw; lh = rh;
                }
            }
            t3 = SDL_GetTicksNS();
            if (!cap30 || (a.frame & 1) == 0) vb.present(&vb, &pr);
        } else {
        px = nr_app_picture(&a, &pw, &ph, &nh);
        if (px && pw > 0 && ph > 0) {
            if (pw > tw || ph > th) {
                if (tex) SDL_DestroyTexture(tex);
                tw = pw > 1024 ? pw : 1024; th = ph > 512 ? ph : 512;
                tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XBGR8888, SDL_TEXTUREACCESS_STREAMING, tw, th);
            }
            if (tex) { SDL_Rect r = { 0, 0, pw, ph }; SDL_UpdateTexture(tex, &r, px, pw * 4); SDL_SetTextureScaleMode(tex, sharp ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR); }
        }
        t3 = SDL_GetTicksNS();
        if (!cap30 || (a.frame & 1) == 0) draw(ren, tex, pw, ph, a.opt.gfx.widescreen && !(a.rec && a.rec->display.pillarbox), down, fps);
        }

        now = SDL_GetTicksNS();
        if (dbg_enabled()) dbg_end(dbg_sec_img);
        {
            Uint64 work = (t1 - t0) + (now - t2);
            double work_ms = (double)work / 1e6;
            if (dbg_enabled()) {
                dbg_frame(work_ms, 16.7); /* emulasi 60 Hz, juga saat tampilan 30 fps */
                dbg_framestats_push(work_ms);
            }
#ifdef __ANDROID__
            static bool adpf_tried;
            if (!adpf_tried) { adpf_tried = true; adpf_init((int64_t)step); }
            adpf_report(work);
#endif
            stat_add(&st.emu, t1 - t0);
            stat_add(&st.img, t3 - t2);
            stat_add(&st.pres, now - t3);
            stat_add(&st.work, work);
            if (work > step) st.slow++;
            if (work > 100000000ull) NR_INFO("lag", "frame %u: emu %.0f ms, gambar %.0f ms, tampil %.0f ms",
                    (unsigned)a.frame, (t1 - t0) / 1e6, (t3 - t2) / 1e6, (now - t3) / 1e6);
        }
        if (++frames == 60) {
            if (dbg_enabled()) dbg_memory_log("mem");
            double secs = (double)(now - mark) / 1e9;
            fps = (float)((cap30 ? 30.0 : 60.0) / secs);
            SDL_snprintf(info_perf, sizeof(info_perf), "game %.0f emu %.1fms lambat %d",
                    (double)(a.p->gpu.flips - st.flips) / secs, AVG_MS(st.emu), st.slow);
            info_rev++;
            NR_INFO("perf", "%.1f fps | game %.1f fps | rata/maks ms: emu %.2f/%.2f gambar %.2f/%.2f tampil %.2f/%.2f total %.2f/%.2f | lambat %d/60 | prim %llu cmd %llu per frame | audio kosong %d rasio %.2fx",
                    fps, (double)(a.p->gpu.flips - st.flips) / secs,
                    AVG_MS(st.emu), MAX_MS(st.emu), AVG_MS(st.img), MAX_MS(st.img),
                    AVG_MS(st.pres), MAX_MS(st.pres), AVG_MS(st.work), MAX_MS(st.work), st.slow,
                    (unsigned long long)((a.p->gpu.prims - st.prims) / 60), (unsigned long long)(st.cmds / 60),
                    st.starved, (double)audio_ratio_applied);
            {
                double g = nr_prof_gpu / 60e6, s = nr_prof_spu / 60e6, r = nr_prof_swr / 60e6;
                NR_INFO("rinci", "isi emu rata ms: gambar-konsol %.1f suara %.1f render-software %.1f cpu+lain %.1f",
                        g, s, r, AVG_MS(st.emu) - g - s - r);
                nr_prof_gpu = nr_prof_spu = nr_prof_swr = 0;
#ifdef __ANDROID__
                if (prof_run) prof_report(AVG_MS(st.emu));
#endif
                if (gpu) {
                    NR_INFO("gpu", "per frame: draw %llu (opak %llu semi-tex %llu) salin-vram %llu [tex %llu clut %llu mask %llu copy %llu] (%llu ribu piksel)",
                            (unsigned long long)(nr_replay_draws / 60),
                            (unsigned long long)(nr_replay_opaque_draws / 60),
                            (unsigned long long)(nr_replay_semi_tex_draws / 60),
                            (unsigned long long)(nr_replay_copies / 60),
                            (unsigned long long)(nr_replay_copy_tex / 60),
                            (unsigned long long)(nr_replay_copy_clut / 60),
                            (unsigned long long)(nr_replay_copy_mask / 60),
                            (unsigned long long)(nr_replay_copy_rcopy / 60),
                            (unsigned long long)(nr_replay_copy_pixels / 60000));
                    nr_replay_draws = nr_replay_opaque_draws = nr_replay_semi_tex_draws = nr_replay_copies = nr_replay_copy_pixels = 0;
                    nr_replay_copy_tex = nr_replay_copy_clut = nr_replay_copy_mask = nr_replay_copy_rcopy = 0;
                }
            }
#ifdef __linux__
            {
                static Uint64 last;
                static int status = -1;
                static float room = -1.0f;
                int cpu = sched_getcpu();
                if (!last || now - last >= 10000000000ull) { nr_thermal(&status, &room); last = now; }
                NR_INFO("panas", "status %d headroom %.2f | core %d di %ld/%ld MHz", status, (double)room, cpu,
                        nr_cpu_khz(cpu, "scaling_cur_freq") / 1000, nr_cpu_khz(cpu, "cpuinfo_max_freq") / 1000);
            }
#endif
            st.prims = a.p->gpu.prims; st.flips = a.p->gpu.flips;
            SDL_zero(st.emu); SDL_zero(st.img); SDL_zero(st.pres); SDL_zero(st.work);
            st.slow = st.starved = 0; st.cmds = 0; underrun_logged = 0;
            mark = now; frames = 0;
        }
        next += step;
        if (now < next) SDL_DelayNS(next - now);
        else if (now - next > 2 * step) next = now; /* telat lebih dari 2 frame: jangan dikejar */
    }
#ifdef __ANDROID__
    adpf_shutdown();
#endif
#ifdef __ANDROID__
    if (prof_run) {
        __atomic_store_n(&prof_run, 0, __ATOMIC_RELAXED);
        pthread_join(prof_thread, NULL);
    }
#endif
    dbg_close();
    if (au) SDL_DestroyAudioStream(au);
    if (gpu) { vb.shutdown(&vb); nr_canvas_free(&cv); }
    nr_app_shutdown(&a);
    SDL_Quit();
    return 0;
}

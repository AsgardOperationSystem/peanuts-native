// Asgard OS shim: the rest of the NDK the host calls. Logging goes to stderr; an ANativeWindow wraps the front end's SDL window (asgard_window_wrap);
// AHardwareBuffers, the sensor manager and the looper are absent (each caller already has the path for a device without them).
#include <android/log.h>
#include <android/native_window.h>
#include <android/hardware_buffer.h>
#include <android/looper.h>
#include <android/sensor.h>
#include <SDL3/SDL.h>
#include "asgard_shim.h"
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// ---------- liblog ----------
int __android_log_vprint(int prio, const char *tag, const char *fmt, va_list ap) {
    (void)prio; char line[4096]; vsnprintf(line, sizeof line, fmt, ap);
    return fprintf(stderr, "%s%s%s\n", tag ? tag : "", tag ? ": " : "", line);
}
int __android_log_print(int prio, const char *tag, const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = __android_log_vprint(prio, tag, fmt, ap); va_end(ap); return r; }
int __android_log_write(int prio, const char *tag, const char *text) { (void)prio; return fprintf(stderr, "%s%s%s\n", tag ? tag : "", tag ? ": " : "", text); }

// ---------- ANativeWindow = an SDL window ----------
struct ANativeWindow { SDL_Window *w; _Atomic int refs; };
ANativeWindow *asgard_window_wrap(SDL_Window *w) { ANativeWindow *a = calloc(1, sizeof *a); a->w = w; atomic_store(&a->refs, 1); return a; }
SDL_Window *asgard_window_sdl(ANativeWindow *a) { return a ? a->w : NULL; }
void ANativeWindow_acquire(ANativeWindow *a) { if (a) atomic_fetch_add(&a->refs, 1); }
void ANativeWindow_release(ANativeWindow *a) { if (a && atomic_fetch_sub(&a->refs, 1) == 1) free(a); }   // the SDL window itself belongs to the front end
int32_t ANativeWindow_getWidth(ANativeWindow *a) { int w = 0, h = 0; SDL_GetWindowSizeInPixels(a->w, &w, &h); return w; }
int32_t ANativeWindow_getHeight(ANativeWindow *a) { int w = 0, h = 0; SDL_GetWindowSizeInPixels(a->w, &w, &h); return h; }
int32_t ANativeWindow_setFrameRate(ANativeWindow *a, float rate, int8_t compat) { (void)a; (void)rate; (void)compat; return 0; }

// ---------- AHardwareBuffer: none ----------
int AHardwareBuffer_allocate(const AHardwareBuffer_Desc *d, AHardwareBuffer **out) { (void)d; *out = NULL; return -ENOSYS; }
void AHardwareBuffer_acquire(AHardwareBuffer *b) { (void)b; }
void AHardwareBuffer_release(AHardwareBuffer *b) { (void)b; }
void AHardwareBuffer_describe(const AHardwareBuffer *b, AHardwareBuffer_Desc *out) { (void)b; memset(out, 0, sizeof *out); }

// ---------- ALooper: sleeps until woken or the timeout ----------
struct ALooper { pthread_mutex_t mu; pthread_cond_t cv; int woken; };
static __thread ALooper *t_looper;
ALooper *ALooper_prepare(int opts) {
    (void)opts;
    if (!t_looper) { t_looper = calloc(1, sizeof *t_looper); pthread_mutex_init(&t_looper->mu, NULL); pthread_cond_init(&t_looper->cv, NULL); }
    return t_looper;
}
int ALooper_pollOnce(int ms, int *fd, int *ev, void **data) {
    (void)fd; (void)ev; (void)data; ALooper *l = t_looper; if (!l) return ALOOPER_POLL_ERROR;
    pthread_mutex_lock(&l->mu);
    if (!l->woken) {
        struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += ms / 1000; ts.tv_nsec += (long)(ms % 1000) * 1000000; if (ts.tv_nsec >= 1000000000) { ts.tv_sec++; ts.tv_nsec -= 1000000000; }
        if (ms < 0) pthread_cond_wait(&l->cv, &l->mu); else pthread_cond_timedwait(&l->cv, &l->mu, &ts);
    }
    int r = l->woken ? ALOOPER_POLL_WAKE : ALOOPER_POLL_TIMEOUT; l->woken = 0;
    pthread_mutex_unlock(&l->mu);
    return r;
}
void ALooper_wake(ALooper *l) { if (!l) return; pthread_mutex_lock(&l->mu); l->woken = 1; pthread_cond_broadcast(&l->cv); pthread_mutex_unlock(&l->mu); }

// ---------- Sensors: none ----------
ASensorManager *ASensorManager_getInstanceForPackage(const char *pkg) { (void)pkg; return NULL; }
ASensorRef ASensorManager_getDefaultSensor(ASensorManager *m, int type) { (void)m; (void)type; return NULL; }
ASensorEventQueue *ASensorManager_createEventQueue(ASensorManager *m, ALooper *l, int ident, ALooper_callbackFunc cb, void *data) { (void)m; (void)l; (void)ident; (void)cb; (void)data; return NULL; }
int ASensorManager_destroyEventQueue(ASensorManager *m, ASensorEventQueue *q) { (void)m; (void)q; return 0; }
int ASensorEventQueue_registerSensor(ASensorEventQueue *q, ASensorRef s, int32_t us, int64_t lat) { (void)q; (void)s; (void)us; (void)lat; return -1; }
int ASensorEventQueue_disableSensor(ASensorEventQueue *q, ASensorRef s) { (void)q; (void)s; return 0; }
ssize_t ASensorEventQueue_getEvents(ASensorEventQueue *q, ASensorEvent *e, size_t n) { (void)q; (void)e; (void)n; return 0; }

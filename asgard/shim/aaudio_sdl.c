// Asgard OS shim: the AAudio output streams of the host (dm/host/hle_audio.c) as SDL3 audio streams. Each AAudio stream is one SDL stream on the default
// playback device; SDL's callback asks for bytes, and the AAudio data callback fills them in bursts of BURST frames (the host's pull_device).
#include <aaudio/AAudio.h>
#include <SDL3/SDL.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BURST 256   // frames per data callback: 5.3 ms at 48 kHz
struct AAudioStreamBuilderStruct { int fmt, ch, rate; AAudioStream_dataCallback data; AAudioStream_errorCallback err; void *data_user, *err_user; };
struct AAudioStreamStruct {
    SDL_AudioStream *s; int fmt, ch, rate, frame_bytes; AAudioStream_dataCallback data; void *user;
    _Atomic int state; void *buf; int64_t written;
};

const char *AAudio_convertResultToText(aaudio_result_t r) {
    switch (r) {
    case AAUDIO_OK: return "AAUDIO_OK";
    case AAUDIO_ERROR_DISCONNECTED: return "AAUDIO_ERROR_DISCONNECTED";
    case AAUDIO_ERROR_UNAVAILABLE: return "AAUDIO_ERROR_UNAVAILABLE (SDL has no playback device)";
    case AAUDIO_ERROR_ILLEGAL_ARGUMENT: return "AAUDIO_ERROR_ILLEGAL_ARGUMENT";
    case AAUDIO_ERROR_NO_MEMORY: return "AAUDIO_ERROR_NO_MEMORY";
    case AAUDIO_ERROR_TIMEOUT: return "AAUDIO_ERROR_TIMEOUT";
    default: return "AAUDIO_ERROR";
    }
}
const char *AAudio_convertStreamStateToText(aaudio_stream_state_t s) {
    static const char *n[] = {"UNINITIALIZED", "UNKNOWN", "OPEN", "STARTING", "STARTED", "PAUSING", "PAUSED", "FLUSHING", "FLUSHED", "STOPPING", "STOPPED",
                              "CLOSING", "CLOSED", "DISCONNECTED"};
    return s >= 0 && s <= AAUDIO_STREAM_STATE_DISCONNECTED ? n[s] : "?";
}
aaudio_result_t AAudio_createStreamBuilder(AAudioStreamBuilder **b) {
    *b = calloc(1, sizeof **b); if (!*b) return AAUDIO_ERROR_NO_MEMORY;
    (*b)->fmt = AAUDIO_FORMAT_PCM_I16; (*b)->ch = 2; return AAUDIO_OK;
}
void AAudioStreamBuilder_setDirection(AAudioStreamBuilder *b, aaudio_direction_t d) { (void)b; (void)d; }
void AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder *b, aaudio_performance_mode_t m) { (void)b; (void)m; }
void AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder *b, aaudio_sharing_mode_t m) { (void)b; (void)m; }
void AAudioStreamBuilder_setFormat(AAudioStreamBuilder *b, aaudio_format_t f) { b->fmt = f; }
void AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder *b, int32_t n) { b->ch = n; }
void AAudioStreamBuilder_setSampleRate(AAudioStreamBuilder *b, int32_t rate) { b->rate = rate; }
void AAudioStreamBuilder_setUsage(AAudioStreamBuilder *b, aaudio_usage_t u) { (void)b; (void)u; }
void AAudioStreamBuilder_setContentType(AAudioStreamBuilder *b, aaudio_content_type_t c) { (void)b; (void)c; }
void AAudioStreamBuilder_setBufferCapacityInFrames(AAudioStreamBuilder *b, int32_t frames) { (void)b; (void)frames; }
void AAudioStreamBuilder_setDataCallback(AAudioStreamBuilder *b, AAudioStream_dataCallback cb, void *user) { b->data = cb; b->data_user = user; }
void AAudioStreamBuilder_setErrorCallback(AAudioStreamBuilder *b, AAudioStream_errorCallback cb, void *user) { b->err = cb; b->err_user = user; }
aaudio_result_t AAudioStreamBuilder_delete(AAudioStreamBuilder *b) { free(b); return AAUDIO_OK; }

// SDL asks for `need` bytes: whole bursts from the host's callback until they are there
static void SDLCALL feed(void *user, SDL_AudioStream *s, int need, int total) {
    (void)total; AAudioStream *a = user;
    while (need > 0) {
        if (atomic_load(&a->state) != AAUDIO_STREAM_STATE_STARTED) memset(a->buf, 0, (size_t)BURST * a->frame_bytes);
        else if (a->data(a, a->user, a->buf, BURST) != AAUDIO_CALLBACK_RESULT_CONTINUE) { atomic_store(&a->state, AAUDIO_STREAM_STATE_STOPPED); memset(a->buf, 0, (size_t)BURST * a->frame_bytes); }
        SDL_PutAudioStreamData(s, a->buf, BURST * a->frame_bytes);
        a->written += BURST; need -= BURST * a->frame_bytes;
    }
}
aaudio_result_t AAudioStreamBuilder_openStream(AAudioStreamBuilder *b, AAudioStream **out) {
    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) { fprintf(stderr, "[RED] aaudio shim: SDL audio: %s\n", SDL_GetError()); return AAUDIO_ERROR_UNAVAILABLE; }
    if (b->fmt != AAUDIO_FORMAT_PCM_I16 && b->fmt != AAUDIO_FORMAT_PCM_FLOAT) return AAUDIO_ERROR_ILLEGAL_ARGUMENT;
    AAudioStream *a = calloc(1, sizeof *a); if (!a) return AAUDIO_ERROR_NO_MEMORY;
    a->fmt = b->fmt; a->ch = b->ch > 0 ? b->ch : 2; a->rate = b->rate > 0 ? b->rate : 48000; a->data = b->data; a->user = b->data_user;
    a->frame_bytes = a->ch * (a->fmt == AAUDIO_FORMAT_PCM_I16 ? 2 : 4);
    a->buf = malloc((size_t)BURST * a->frame_bytes);
    SDL_AudioSpec spec = {a->fmt == AAUDIO_FORMAT_PCM_I16 ? SDL_AUDIO_S16 : SDL_AUDIO_F32, a->ch, a->rate};
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512");
    a->s = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, a);
    if (!a->s) { fprintf(stderr, "[RED] aaudio shim: no SDL playback stream: %s\n", SDL_GetError()); free(a->buf); free(a); return AAUDIO_ERROR_UNAVAILABLE; }
    atomic_store(&a->state, AAUDIO_STREAM_STATE_OPEN);
    *out = a; return AAUDIO_OK;
}
aaudio_result_t AAudioStream_close(AAudioStream *a) {
    if (!a) return AAUDIO_ERROR_NULL;
    atomic_store(&a->state, AAUDIO_STREAM_STATE_CLOSED);
    SDL_DestroyAudioStream(a->s); free(a->buf); free(a); return AAUDIO_OK;
}
aaudio_result_t AAudioStream_requestStart(AAudioStream *a) { atomic_store(&a->state, AAUDIO_STREAM_STATE_STARTED); SDL_ResumeAudioStreamDevice(a->s); return AAUDIO_OK; }
aaudio_result_t AAudioStream_requestStop(AAudioStream *a) {
    // the device is paused under SDL's stream lock: once it returns, the data callback is not running and is not called again
    SDL_LockAudioStream(a->s); atomic_store(&a->state, AAUDIO_STREAM_STATE_STOPPED); SDL_UnlockAudioStream(a->s);
    SDL_PauseAudioStreamDevice(a->s); SDL_ClearAudioStream(a->s); return AAUDIO_OK;
}
aaudio_result_t AAudioStream_requestPause(AAudioStream *a) { atomic_store(&a->state, AAUDIO_STREAM_STATE_PAUSED); SDL_PauseAudioStreamDevice(a->s); return AAUDIO_OK; }
aaudio_result_t AAudioStream_requestFlush(AAudioStream *a) { SDL_ClearAudioStream(a->s); return AAUDIO_OK; }
aaudio_stream_state_t AAudioStream_getState(AAudioStream *a) { return atomic_load(&a->state); }
aaudio_result_t AAudioStream_waitForStateChange(AAudioStream *a, aaudio_stream_state_t from, aaudio_stream_state_t *next, int64_t timeout_ns) {
    // state changes here happen at once: return the current state, or wait out the timeout if it is still `from`
    aaudio_stream_state_t s = atomic_load(&a->state);
    if (s == from) { struct timespec ts = {timeout_ns / 1000000000, timeout_ns % 1000000000}; nanosleep(&ts, NULL); s = atomic_load(&a->state); }
    if (next) *next = s;
    return s == from ? AAUDIO_ERROR_TIMEOUT : AAUDIO_OK;
}
int32_t AAudioStream_getSampleRate(AAudioStream *a) { return a->rate; }
int32_t AAudioStream_getChannelCount(AAudioStream *a) { return a->ch; }
int32_t AAudioStream_getFramesPerBurst(AAudioStream *a) { (void)a; return BURST; }
int32_t AAudioStream_getBufferCapacityInFrames(AAudioStream *a) { (void)a; return 16 * BURST; }
aaudio_result_t AAudioStream_setBufferSizeInFrames(AAudioStream *a, int32_t frames) { (void)a; return frames; }
int32_t AAudioStream_getBufferSizeInFrames(AAudioStream *a) { (void)a; return 4 * BURST; }
aaudio_performance_mode_t AAudioStream_getPerformanceMode(AAudioStream *a) { (void)a; return AAUDIO_PERFORMANCE_MODE_LOW_LATENCY; }
aaudio_sharing_mode_t AAudioStream_getSharingMode(AAudioStream *a) { (void)a; return AAUDIO_SHARING_MODE_SHARED; }
int32_t AAudioStream_getDeviceId(AAudioStream *a) { (void)a; return 0; }
int32_t AAudioStream_getXRunCount(AAudioStream *a) { (void)a; return 0; }
int64_t AAudioStream_getFramesWritten(AAudioStream *a) { return a->written; }
int64_t AAudioStream_getFramesRead(AAudioStream *a) { int q = SDL_GetAudioStreamQueued(a->s); return a->written - (q > 0 ? q / a->frame_bytes : 0); }
aaudio_result_t AAudioStream_getTimestamp(AAudioStream *a, int32_t clockid, int64_t *frame, int64_t *time_ns) {
    struct timespec ts; clock_gettime(clockid, &ts); *frame = AAudioStream_getFramesRead(a); *time_ns = ts.tv_sec * 1000000000LL + ts.tv_nsec; return AAUDIO_OK;
}

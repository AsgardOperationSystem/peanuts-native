// Asgard OS shim: the part of AAudio the host uses (hle_audio.c, hle_audren.c), as SDL3 audio streams (asgard/shim/aaudio_sdl.c).
// Values as the NDK's AAudio.h
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int32_t aaudio_result_t, aaudio_format_t, aaudio_direction_t, aaudio_sharing_mode_t, aaudio_performance_mode_t, aaudio_usage_t,
    aaudio_content_type_t, aaudio_stream_state_t, aaudio_data_callback_result_t, aaudio_input_preset_t;
typedef struct AAudioStreamStruct AAudioStream;
typedef struct AAudioStreamBuilderStruct AAudioStreamBuilder;
enum { AAUDIO_UNSPECIFIED = 0 };
enum { AAUDIO_DIRECTION_OUTPUT = 0, AAUDIO_DIRECTION_INPUT = 1 };
enum { AAUDIO_FORMAT_INVALID = -1, AAUDIO_FORMAT_UNSPECIFIED = 0, AAUDIO_FORMAT_PCM_I16 = 1, AAUDIO_FORMAT_PCM_FLOAT = 2 };
enum { AAUDIO_OK = 0, AAUDIO_ERROR_BASE = -900, AAUDIO_ERROR_DISCONNECTED = -899, AAUDIO_ERROR_ILLEGAL_ARGUMENT = -898, AAUDIO_ERROR_INTERNAL = -896,
       AAUDIO_ERROR_INVALID_STATE = -895, AAUDIO_ERROR_INVALID_HANDLE = -892, AAUDIO_ERROR_UNIMPLEMENTED = -890, AAUDIO_ERROR_UNAVAILABLE = -889,
       AAUDIO_ERROR_NO_FREE_HANDLES = -888, AAUDIO_ERROR_NO_MEMORY = -887, AAUDIO_ERROR_NULL = -886, AAUDIO_ERROR_TIMEOUT = -885 };
enum { AAUDIO_STREAM_STATE_UNINITIALIZED = 0, AAUDIO_STREAM_STATE_UNKNOWN, AAUDIO_STREAM_STATE_OPEN, AAUDIO_STREAM_STATE_STARTING, AAUDIO_STREAM_STATE_STARTED,
       AAUDIO_STREAM_STATE_PAUSING, AAUDIO_STREAM_STATE_PAUSED, AAUDIO_STREAM_STATE_FLUSHING, AAUDIO_STREAM_STATE_FLUSHED, AAUDIO_STREAM_STATE_STOPPING,
       AAUDIO_STREAM_STATE_STOPPED, AAUDIO_STREAM_STATE_CLOSING, AAUDIO_STREAM_STATE_CLOSED, AAUDIO_STREAM_STATE_DISCONNECTED };
enum { AAUDIO_SHARING_MODE_EXCLUSIVE = 0, AAUDIO_SHARING_MODE_SHARED = 1 };
enum { AAUDIO_PERFORMANCE_MODE_NONE = 10, AAUDIO_PERFORMANCE_MODE_POWER_SAVING = 11, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY = 12 };
enum { AAUDIO_USAGE_MEDIA = 1, AAUDIO_USAGE_GAME = 14 };
enum { AAUDIO_CONTENT_TYPE_SPEECH = 1, AAUDIO_CONTENT_TYPE_MUSIC = 2, AAUDIO_CONTENT_TYPE_MOVIE = 3, AAUDIO_CONTENT_TYPE_SONIFICATION = 4 };
enum { AAUDIO_CALLBACK_RESULT_CONTINUE = 0, AAUDIO_CALLBACK_RESULT_STOP = 1 };
typedef aaudio_data_callback_result_t (*AAudioStream_dataCallback)(AAudioStream *s, void *user, void *audio, int32_t frames);
typedef void (*AAudioStream_errorCallback)(AAudioStream *s, void *user, aaudio_result_t error);

const char *AAudio_convertResultToText(aaudio_result_t r);
const char *AAudio_convertStreamStateToText(aaudio_stream_state_t s);
aaudio_result_t AAudio_createStreamBuilder(AAudioStreamBuilder **b);
void AAudioStreamBuilder_setDirection(AAudioStreamBuilder *b, aaudio_direction_t d);
void AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder *b, aaudio_performance_mode_t m);
void AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder *b, aaudio_sharing_mode_t m);
void AAudioStreamBuilder_setFormat(AAudioStreamBuilder *b, aaudio_format_t f);
void AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder *b, int32_t n);
void AAudioStreamBuilder_setSampleRate(AAudioStreamBuilder *b, int32_t rate);
void AAudioStreamBuilder_setUsage(AAudioStreamBuilder *b, aaudio_usage_t u);
void AAudioStreamBuilder_setContentType(AAudioStreamBuilder *b, aaudio_content_type_t c);
void AAudioStreamBuilder_setBufferCapacityInFrames(AAudioStreamBuilder *b, int32_t frames);
void AAudioStreamBuilder_setDataCallback(AAudioStreamBuilder *b, AAudioStream_dataCallback cb, void *user);
void AAudioStreamBuilder_setErrorCallback(AAudioStreamBuilder *b, AAudioStream_errorCallback cb, void *user);
aaudio_result_t AAudioStreamBuilder_openStream(AAudioStreamBuilder *b, AAudioStream **s);
aaudio_result_t AAudioStreamBuilder_delete(AAudioStreamBuilder *b);
aaudio_result_t AAudioStream_close(AAudioStream *s);
aaudio_result_t AAudioStream_requestStart(AAudioStream *s);
aaudio_result_t AAudioStream_requestStop(AAudioStream *s);
aaudio_result_t AAudioStream_requestPause(AAudioStream *s);
aaudio_result_t AAudioStream_requestFlush(AAudioStream *s);
aaudio_stream_state_t AAudioStream_getState(AAudioStream *s);
aaudio_result_t AAudioStream_waitForStateChange(AAudioStream *s, aaudio_stream_state_t from, aaudio_stream_state_t *next, int64_t timeout_ns);
int32_t AAudioStream_getSampleRate(AAudioStream *s);
int32_t AAudioStream_getChannelCount(AAudioStream *s);
int32_t AAudioStream_getFramesPerBurst(AAudioStream *s);
int32_t AAudioStream_getBufferCapacityInFrames(AAudioStream *s);
aaudio_result_t AAudioStream_setBufferSizeInFrames(AAudioStream *s, int32_t frames);
int32_t AAudioStream_getBufferSizeInFrames(AAudioStream *s);
aaudio_performance_mode_t AAudioStream_getPerformanceMode(AAudioStream *s);
aaudio_sharing_mode_t AAudioStream_getSharingMode(AAudioStream *s);
int32_t AAudioStream_getDeviceId(AAudioStream *s);
int32_t AAudioStream_getXRunCount(AAudioStream *s);
int64_t AAudioStream_getFramesWritten(AAudioStream *s);
int64_t AAudioStream_getFramesRead(AAudioStream *s);
aaudio_result_t AAudioStream_getTimestamp(AAudioStream *s, int32_t clockid, int64_t *frame, int64_t *time_ns);
#ifdef __cplusplus
}
#endif

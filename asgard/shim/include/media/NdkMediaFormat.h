// Asgard OS shim: AMediaFormat as a small key / value list (asgard/shim/mediacodec_ffmpeg.c)
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <media/NdkMediaError.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct AMediaFormat AMediaFormat;
#define AMEDIAFORMAT_KEY_MIME "mime"
#define AMEDIAFORMAT_KEY_WIDTH "width"
#define AMEDIAFORMAT_KEY_HEIGHT "height"
#define AMEDIAFORMAT_KEY_STRIDE "stride"
#define AMEDIAFORMAT_KEY_SLICE_HEIGHT "slice-height"
#define AMEDIAFORMAT_KEY_COLOR_FORMAT "color-format"
#define AMEDIAFORMAT_KEY_COLOR_RANGE "color-range"
#define AMEDIAFORMAT_KEY_COLOR_STANDARD "color-standard"
#define AMEDIAFORMAT_KEY_DISPLAY_CROP "crop"
#define AMEDIAFORMAT_KEY_MAX_INPUT_SIZE "max-input-size"
#define AMEDIAFORMAT_KEY_SAMPLE_RATE "sample-rate"
#define AMEDIAFORMAT_KEY_CHANNEL_COUNT "channel-count"
#define AMEDIAFORMAT_KEY_PCM_ENCODING "pcm-encoding"
#define AMEDIAFORMAT_KEY_IS_ADTS "is-adts"
#define AMEDIAFORMAT_KEY_CSD_0 "csd-0"
#define AMEDIAFORMAT_KEY_CSD_1 "csd-1"
AMediaFormat *AMediaFormat_new(void);
media_status_t AMediaFormat_delete(AMediaFormat *f);
const char *AMediaFormat_toString(AMediaFormat *f);
bool AMediaFormat_getInt32(AMediaFormat *f, const char *name, int32_t *out);
bool AMediaFormat_getInt64(AMediaFormat *f, const char *name, int64_t *out);
bool AMediaFormat_getString(AMediaFormat *f, const char *name, const char **out);
bool AMediaFormat_getBuffer(AMediaFormat *f, const char *name, void **data, size_t *size);
bool AMediaFormat_getRect(AMediaFormat *f, const char *name, int32_t *left, int32_t *top, int32_t *right, int32_t *bottom);
void AMediaFormat_setInt32(AMediaFormat *f, const char *name, int32_t value);
void AMediaFormat_setInt64(AMediaFormat *f, const char *name, int64_t value);
void AMediaFormat_setString(AMediaFormat *f, const char *name, const char *value);
void AMediaFormat_setBuffer(AMediaFormat *f, const char *name, const void *data, size_t size);
void AMediaFormat_setRect(AMediaFormat *f, const char *name, int32_t left, int32_t top, int32_t right, int32_t bottom);
#ifdef __cplusplus
}
#endif

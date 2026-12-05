// Asgard OS shim: AMediaCodec decoders on libavcodec, synchronous inside (asgard/shim/mediacodec_ffmpeg.c): H.264 ("video/avc") as I420, AAC ("audio/mp4a-latm")
// as interleaved float. Other types have no decoder (createDecoderByType returns NULL: the AV1 movies take dav1d)
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <media/NdkMediaError.h>
#include <media/NdkMediaFormat.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct AMediaCodec AMediaCodec;
typedef struct AMediaCrypto AMediaCrypto;
typedef struct ANativeWindow ANativeWindow;
typedef struct AMediaCodecBufferInfo { int32_t offset, size; int64_t presentationTimeUs; uint32_t flags; } AMediaCodecBufferInfo;
enum { AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG = 2, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM = 4, AMEDIACODEC_BUFFER_FLAG_PARTIAL_FRAME = 8 };
enum { AMEDIACODEC_CONFIGURE_FLAG_ENCODE = 1 };
enum { AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED = -3, AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED = -2, AMEDIACODEC_INFO_TRY_AGAIN_LATER = -1 };
AMediaCodec *AMediaCodec_createDecoderByType(const char *mime);
media_status_t AMediaCodec_delete(AMediaCodec *c);
media_status_t AMediaCodec_configure(AMediaCodec *c, const AMediaFormat *f, ANativeWindow *surface, AMediaCrypto *crypto, uint32_t flags);
media_status_t AMediaCodec_start(AMediaCodec *c);
media_status_t AMediaCodec_stop(AMediaCodec *c);
media_status_t AMediaCodec_flush(AMediaCodec *c);
ssize_t AMediaCodec_dequeueInputBuffer(AMediaCodec *c, int64_t timeoutUs);
uint8_t *AMediaCodec_getInputBuffer(AMediaCodec *c, size_t idx, size_t *size);
media_status_t AMediaCodec_queueInputBuffer(AMediaCodec *c, size_t idx, int64_t offset, size_t size, uint64_t time, uint32_t flags);
ssize_t AMediaCodec_dequeueOutputBuffer(AMediaCodec *c, AMediaCodecBufferInfo *info, int64_t timeoutUs);
uint8_t *AMediaCodec_getOutputBuffer(AMediaCodec *c, size_t idx, size_t *size);
media_status_t AMediaCodec_releaseOutputBuffer(AMediaCodec *c, size_t idx, bool render);
AMediaFormat *AMediaCodec_getOutputFormat(AMediaCodec *c);
media_status_t AMediaCodec_getName(AMediaCodec *c, char **name);
void AMediaCodec_releaseName(AMediaCodec *c, char *name);
#ifdef __cplusplus
}
#endif

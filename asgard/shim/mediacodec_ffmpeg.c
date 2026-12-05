// Asgard OS shim: the AMediaCodec / AMediaFormat calls of the host's decoders (dm/host/plat/movie_avc_android.c, dm/host/android/aac_android.c,
// dm/host/hle_movie_av1.c) on libavcodec. One input buffer; a packet is decoded when it is queued, its pictures / samples wait in output slots until the
// caller takes them, so dequeueOutputBuffer never has to wait. H.264 comes out as I420 (colour format 19) with stride = width, AAC as interleaved float
// (PCM encoding 4). "video/av01" has no decoder here: createDecoderByType returns NULL and hle_movie_av1.c uses dav1d.
#include <media/NdkMediaCodec.h>
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- AMediaFormat ----------
enum { KV_INT, KV_INT64, KV_STR, KV_BUF, KV_RECT };
typedef struct { char *key; int type; int64_t i; char *s; void *b; size_t n; int32_t r[4]; } kv;
struct AMediaFormat { kv *v; int n; char *str; };

AMediaFormat *AMediaFormat_new(void) { return calloc(1, sizeof(AMediaFormat)); }
media_status_t AMediaFormat_delete(AMediaFormat *f) {
    if (!f) return AMEDIA_OK;
    for (int i = 0; i < f->n; i++) { free(f->v[i].key); free(f->v[i].s); free(f->v[i].b); }
    free(f->v); free(f->str); free(f); return AMEDIA_OK;
}
static kv *kv_find(const AMediaFormat *f, const char *k) { for (int i = 0; f && i < f->n; i++) if (!strcmp(f->v[i].key, k)) return &f->v[i]; return NULL; }
static kv *kv_put(AMediaFormat *f, const char *k, int type) {
    kv *e = kv_find(f, k);
    if (e) { free(e->s); free(e->b); e->s = NULL; e->b = NULL; }
    else { f->v = realloc(f->v, (size_t)(f->n + 1) * sizeof *f->v); e = &f->v[f->n++]; memset(e, 0, sizeof *e); e->key = strdup(k); }
    e->type = type; return e;
}
const char *AMediaFormat_toString(AMediaFormat *f) {
    free(f->str); size_t cap = 64 + (size_t)f->n * 96; f->str = malloc(cap); f->str[0] = 0; size_t o = 0;
    for (int i = 0; i < f->n && o < cap; i++) {
        kv *e = &f->v[i];
        if (e->type == KV_STR) o += (size_t)snprintf(f->str + o, cap - o, "%s%s: %s", i ? ", " : "", e->key, e->s);
        else if (e->type == KV_BUF) o += (size_t)snprintf(f->str + o, cap - o, "%s%s: %zu bytes", i ? ", " : "", e->key, e->n);
        else o += (size_t)snprintf(f->str + o, cap - o, "%s%s: %lld", i ? ", " : "", e->key, (long long)e->i);
    }
    return f->str;
}
bool AMediaFormat_getInt32(AMediaFormat *f, const char *k, int32_t *out) { kv *e = kv_find(f, k); if (!e || e->type != KV_INT) return false; *out = (int32_t)e->i; return true; }
bool AMediaFormat_getInt64(AMediaFormat *f, const char *k, int64_t *out) { kv *e = kv_find(f, k); if (!e || (e->type != KV_INT64 && e->type != KV_INT)) return false; *out = e->i; return true; }
bool AMediaFormat_getString(AMediaFormat *f, const char *k, const char **out) { kv *e = kv_find(f, k); if (!e || e->type != KV_STR) return false; *out = e->s; return true; }
bool AMediaFormat_getBuffer(AMediaFormat *f, const char *k, void **d, size_t *n) { kv *e = kv_find(f, k); if (!e || e->type != KV_BUF) return false; *d = e->b; *n = e->n; return true; }
bool AMediaFormat_getRect(AMediaFormat *f, const char *k, int32_t *l, int32_t *t, int32_t *r, int32_t *b) {
    kv *e = kv_find(f, k); if (!e || e->type != KV_RECT) return false; *l = e->r[0]; *t = e->r[1]; *r = e->r[2]; *b = e->r[3]; return true;
}
void AMediaFormat_setInt32(AMediaFormat *f, const char *k, int32_t v) { kv_put(f, k, KV_INT)->i = v; }
void AMediaFormat_setInt64(AMediaFormat *f, const char *k, int64_t v) { kv_put(f, k, KV_INT64)->i = v; }
void AMediaFormat_setString(AMediaFormat *f, const char *k, const char *v) { kv_put(f, k, KV_STR)->s = strdup(v ? v : ""); }
void AMediaFormat_setBuffer(AMediaFormat *f, const char *k, const void *d, size_t n) { kv *e = kv_put(f, k, KV_BUF); e->b = malloc(n ? n : 1); if (n) memcpy(e->b, d, n); e->n = n; }
void AMediaFormat_setRect(AMediaFormat *f, const char *k, int32_t l, int32_t t, int32_t r, int32_t b) { kv *e = kv_put(f, k, KV_RECT); e->r[0] = l; e->r[1] = t; e->r[2] = r; e->r[3] = b; }

// ---------- AMediaCodec ----------
#define NSLOT 32
enum { SLOT_FREE, SLOT_READY, SLOT_OUT };
typedef struct { int state; uint64_t seq; uint8_t *b; size_t n, cap; int64_t pts; uint32_t flags; } slot;
struct AMediaCodec {
    int video; char name[48];
    AVCodecContext *ctx; AVFrame *fr; AVPacket *pk;
    uint8_t *in; size_t incap; int in_busy;
    slot s[NSLOT]; uint64_t seq;
    // the output format: what the next picture / samples have, and what the caller was last told (a change is reported first)
    int w, h, rate, ch, full, bt709; int told_w, told_h, told_rate, told_ch, told;
    int red;
};

AMediaCodec *AMediaCodec_createDecoderByType(const char *mime) {
    enum AVCodecID id; int video;
    if (!strcmp(mime, "video/avc")) { id = AV_CODEC_ID_H264; video = 1; }
    else if (!strcmp(mime, "audio/mp4a-latm")) { id = AV_CODEC_ID_AAC; video = 0; }
    else return NULL;
    const AVCodec *dec = avcodec_find_decoder(id);
    if (!dec) { fprintf(stderr, "[RED] mediacodec shim: libavcodec has no %s decoder\n", mime); return NULL; }
    AMediaCodec *c = calloc(1, sizeof *c);
    c->video = video; c->ctx = avcodec_alloc_context3(dec); c->fr = av_frame_alloc(); c->pk = av_packet_alloc();
    snprintf(c->name, sizeof c->name, "ffmpeg.%s", dec->name);
    c->incap = 4 << 20; c->in = malloc(c->incap);
    return c;
}
static void slots_clear(AMediaCodec *c) { for (int i = 0; i < NSLOT; i++) c->s[i].state = SLOT_FREE; }
media_status_t AMediaCodec_delete(AMediaCodec *c) {
    if (!c) return AMEDIA_OK;
    avcodec_free_context(&c->ctx); av_frame_free(&c->fr); av_packet_free(&c->pk);
    for (int i = 0; i < NSLOT; i++) free(c->s[i].b);
    free(c->in); free(c); return AMEDIA_OK;
}
media_status_t AMediaCodec_configure(AMediaCodec *c, const AMediaFormat *f0, ANativeWindow *surface, AMediaCrypto *crypto, uint32_t flags) {
    (void)surface; (void)crypto; (void)flags;
    AMediaFormat *f = (AMediaFormat *)f0; void *d0 = NULL, *d1 = NULL; size_t n0 = 0, n1 = 0; int32_t v;
    AMediaFormat_getBuffer(f, "csd-0", &d0, &n0); AMediaFormat_getBuffer(f, "csd-1", &d1, &n1);
    if (n0 + n1) {   // H.264: the SPS and PPS in Annex B, one after the other; AAC: the AudioSpecificConfig
        c->ctx->extradata = av_mallocz(n0 + n1 + AV_INPUT_BUFFER_PADDING_SIZE);
        if (n0) memcpy(c->ctx->extradata, d0, n0);
        if (n1) memcpy(c->ctx->extradata + n0, d1, n1);
        c->ctx->extradata_size = (int)(n0 + n1);
    }
    if (AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_MAX_INPUT_SIZE, &v) && (size_t)v > c->incap) { c->incap = (size_t)v; c->in = realloc(c->in, c->incap); }
    if (c->video) {
        if (AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_WIDTH, &v)) c->ctx->width = c->w = v;
        if (AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_HEIGHT, &v)) c->ctx->height = c->h = v;
        c->ctx->thread_count = 2;
    } else {
        int rate = 48000, ch = 2;
        if (AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_SAMPLE_RATE, &v) && v > 0) rate = v;
        if (AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &v) && v > 0) ch = v;
        c->ctx->sample_rate = c->rate = rate; av_channel_layout_default(&c->ctx->ch_layout, ch); c->ch = ch;
    }
    int r = avcodec_open2(c->ctx, c->ctx->codec, NULL);
    if (r < 0) { fprintf(stderr, "[RED] mediacodec shim: %s does not open (%d)\n", c->name, r); return AMEDIA_ERROR_UNSUPPORTED; }
    return AMEDIA_OK;
}
media_status_t AMediaCodec_start(AMediaCodec *c) { (void)c; return AMEDIA_OK; }
media_status_t AMediaCodec_stop(AMediaCodec *c) { slots_clear(c); c->in_busy = 0; return AMEDIA_OK; }
media_status_t AMediaCodec_flush(AMediaCodec *c) { avcodec_flush_buffers(c->ctx); slots_clear(c); c->in_busy = 0; return AMEDIA_OK; }
ssize_t AMediaCodec_dequeueInputBuffer(AMediaCodec *c, int64_t timeoutUs) { (void)timeoutUs; if (c->in_busy) return AMEDIACODEC_INFO_TRY_AGAIN_LATER; c->in_busy = 1; return 0; }
uint8_t *AMediaCodec_getInputBuffer(AMediaCodec *c, size_t idx, size_t *size) { if (idx) return NULL; if (size) *size = c->incap; return c->in; }

static slot *slot_new(AMediaCodec *c, size_t n) {
    slot *e = NULL;
    for (int i = 0; i < NSLOT; i++) if (c->s[i].state == SLOT_FREE) { e = &c->s[i]; break; }
    if (!e) {   // the caller is not taking its output: the oldest waiting picture makes room
        for (int i = 0; i < NSLOT; i++) if (c->s[i].state == SLOT_READY && (!e || c->s[i].seq < e->seq)) e = &c->s[i];
        if (!e) return NULL;
        if (!c->red++) fprintf(stderr, "[RED] mediacodec shim: %s output full, dropping the oldest\n", c->name);
    }
    if (e->cap < n) { e->cap = n; e->b = realloc(e->b, n); }
    e->n = n; e->flags = 0; e->pts = 0; e->state = SLOT_READY; e->seq = ++c->seq;
    return e;
}
static float sample_at(const AVFrame *f, int ch, int i) {
    int planar = av_sample_fmt_is_planar(f->format), nch = f->ch_layout.nb_channels;
    const uint8_t *p = planar ? f->extended_data[ch] : f->extended_data[0]; int k = planar ? i : i * nch + ch;
    switch (av_get_packed_sample_fmt(f->format)) {
    case AV_SAMPLE_FMT_FLT: return ((const float *)p)[k];
    case AV_SAMPLE_FMT_S16: return ((const int16_t *)p)[k] / 32768.f;
    case AV_SAMPLE_FMT_S32: return ((const int32_t *)p)[k] / 2147483648.f;
    case AV_SAMPLE_FMT_DBL: return (float)((const double *)p)[k];
    default: return 0;
    }
}
static void take_frame(AMediaCodec *c, const AVFrame *f) {
    if (c->video) {
        if (f->format != AV_PIX_FMT_YUV420P && f->format != AV_PIX_FMT_YUVJ420P) {
            if (!c->red++) fprintf(stderr, "[RED] mediacodec shim: %s gives pixel format %d, not 4:2:0 8-bit: picture dropped\n", c->name, f->format);
            return;
        }
        int w = f->width, h = f->height, cw = (w + 1) / 2, chh = (h + 1) / 2;
        c->w = w; c->h = h;
        c->full = f->color_range == AVCOL_RANGE_JPEG || f->format == AV_PIX_FMT_YUVJ420P;
        c->bt709 = f->colorspace == AVCOL_SPC_BT709 ? 1 : f->colorspace == AVCOL_SPC_UNSPECIFIED ? -1 : 0;
        slot *e = slot_new(c, (size_t)w * h + 2 * (size_t)cw * chh); if (!e) return;
        uint8_t *o = e->b;
        for (int y = 0; y < h; y++) memcpy(o + (size_t)y * w, f->data[0] + (size_t)y * f->linesize[0], (size_t)w);
        o += (size_t)w * h;
        for (int y = 0; y < chh; y++) memcpy(o + (size_t)y * cw, f->data[1] + (size_t)y * f->linesize[1], (size_t)cw);
        o += (size_t)cw * chh;
        for (int y = 0; y < chh; y++) memcpy(o + (size_t)y * cw, f->data[2] + (size_t)y * f->linesize[2], (size_t)cw);
        e->pts = f->pts == AV_NOPTS_VALUE ? f->best_effort_timestamp : f->pts;
    } else {
        int nch = f->ch_layout.nb_channels, n = f->nb_samples;
        c->rate = f->sample_rate; c->ch = nch;
        slot *e = slot_new(c, (size_t)n * nch * sizeof(float)); if (!e) return;
        float *o = (float *)e->b;
        for (int i = 0; i < n; i++) for (int k = 0; k < nch; k++) o[i * nch + k] = sample_at(f, k, i);
        e->pts = f->pts == AV_NOPTS_VALUE ? 0 : f->pts;
    }
}
static void receive_all(AMediaCodec *c) {
    while (avcodec_receive_frame(c->ctx, c->fr) == 0) { take_frame(c, c->fr); av_frame_unref(c->fr); }
}
media_status_t AMediaCodec_queueInputBuffer(AMediaCodec *c, size_t idx, int64_t offset, size_t size, uint64_t time, uint32_t flags) {
    if (idx || !c->in_busy) return AMEDIA_ERROR_INVALID_PARAMETER;
    c->in_busy = 0;
    if (size) {
        av_packet_unref(c->pk);
        if (av_new_packet(c->pk, (int)size) < 0) return AMEDIA_ERROR_UNKNOWN;
        memcpy(c->pk->data, c->in + offset, size);
        c->pk->pts = (int64_t)time;
        int r;
        while ((r = avcodec_send_packet(c->ctx, c->pk)) == AVERROR(EAGAIN)) receive_all(c);
        if (r < 0 && r != AVERROR_INVALIDDATA && !c->red++) fprintf(stderr, "[RED] mediacodec shim: %s refuses a packet (%d)\n", c->name, r);
        receive_all(c);
    }
    if (flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) {
        avcodec_send_packet(c->ctx, NULL); receive_all(c);
        slot *e = slot_new(c, 0); if (e) e->flags = AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM;
        avcodec_flush_buffers(c->ctx);   // the decoder takes packets again (a new stream after the end, as MediaCodec after a flush)
    }
    return AMEDIA_OK;
}
ssize_t AMediaCodec_dequeueOutputBuffer(AMediaCodec *c, AMediaCodecBufferInfo *info, int64_t timeoutUs) {
    (void)timeoutUs;
    slot *e = NULL; int ix = -1;
    for (int i = 0; i < NSLOT; i++) if (c->s[i].state == SLOT_READY && (!e || c->s[i].seq < e->seq)) { e = &c->s[i]; ix = i; }
    if (!e) return AMEDIACODEC_INFO_TRY_AGAIN_LATER;
    if (e->n && (!c->told || c->told_w != c->w || c->told_h != c->h || c->told_rate != c->rate || c->told_ch != c->ch)) {
        c->told = 1; c->told_w = c->w; c->told_h = c->h; c->told_rate = c->rate; c->told_ch = c->ch;
        return AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED;
    }
    e->state = SLOT_OUT;
    info->offset = 0; info->size = (int32_t)e->n; info->presentationTimeUs = e->pts; info->flags = e->flags;
    return ix;
}
uint8_t *AMediaCodec_getOutputBuffer(AMediaCodec *c, size_t idx, size_t *size) {
    if (idx >= NSLOT || c->s[idx].state != SLOT_OUT) return NULL;
    if (size) *size = c->s[idx].n;
    return c->s[idx].b;
}
media_status_t AMediaCodec_releaseOutputBuffer(AMediaCodec *c, size_t idx, bool render) {
    (void)render; if (idx >= NSLOT) return AMEDIA_ERROR_INVALID_PARAMETER;
    c->s[idx].state = SLOT_FREE; return AMEDIA_OK;
}
AMediaFormat *AMediaCodec_getOutputFormat(AMediaCodec *c) {
    AMediaFormat *f = AMediaFormat_new();
    if (c->video) {
        AMediaFormat_setString(f, AMEDIAFORMAT_KEY_MIME, "video/raw");
        AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_WIDTH, c->w); AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_HEIGHT, c->h);
        AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_STRIDE, c->w); AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_SLICE_HEIGHT, c->h);
        AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_COLOR_FORMAT, 19);   // COLOR_FormatYUV420Planar: I420
        AMediaFormat_setRect(f, AMEDIAFORMAT_KEY_DISPLAY_CROP, 0, 0, c->w - 1, c->h - 1);
        AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_COLOR_RANGE, c->full ? 1 : 2);
        if (c->bt709 >= 0) AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_COLOR_STANDARD, c->bt709 ? 1 : 2);   // COLOR_STANDARD_BT709 / BT601_PAL
    } else {
        AMediaFormat_setString(f, AMEDIAFORMAT_KEY_MIME, "audio/raw");
        AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_SAMPLE_RATE, c->rate); AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_CHANNEL_COUNT, c->ch);
        AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_PCM_ENCODING, 4);   // AudioFormat.ENCODING_PCM_FLOAT
    }
    return f;
}
media_status_t AMediaCodec_getName(AMediaCodec *c, char **name) { *name = strdup(c->name); return AMEDIA_OK; }
void AMediaCodec_releaseName(AMediaCodec *c, char *name) { (void)c; free(name); }

#include "automation_sink.h"

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <libavutil/avutil.h>
#include <libavutil/pixfmt.h>
#include <libswscale/swscale.h>

#include "util/log.h"

static bool
automation_sink_open(struct sc_frame_sink *frame_sink,
                     const AVCodecContext *ctx,
                     const struct sc_stream_session *session) {
    struct sc_automation_sink *sink =
        container_of(frame_sink, struct sc_automation_sink, frame_sink);
    (void) ctx;
    (void) session;

    sc_mutex_lock(&sink->lifecycle_mutex);
    sink->stopped = false;
    memset(&sink->info, 0, sizeof(sink->info));
    sink->frame_bytes = 0;
    sc_cond_broadcast(&sink->frame_cond);
    sc_mutex_unlock(&sink->lifecycle_mutex);
    return true;
}

static void
automation_sink_close(struct sc_frame_sink *frame_sink) {
    struct sc_automation_sink *sink =
        container_of(frame_sink, struct sc_automation_sink, frame_sink);

    sc_mutex_lock(&sink->lifecycle_mutex);
    if (sink->sws) {
        sws_freeContext(sink->sws);
        sink->sws = NULL;
    }
    memset(&sink->info, 0, sizeof(sink->info));
    sink->frame_bytes = 0;
    sc_cond_broadcast(&sink->frame_cond);
    sc_mutex_unlock(&sink->lifecycle_mutex);
}

static bool
automation_sink_push(struct sc_frame_sink *frame_sink, const AVFrame *frame) {
    struct sc_automation_sink *sink =
        container_of(frame_sink, struct sc_automation_sink, frame_sink);
    if (!frame || frame->width <= 0 || frame->height <= 0) {
        LOGE("[automation] invalid decoded frame");
        return false;
    }
    if (frame->width > INT_MAX / 3) {
        LOGE("[automation] frame width is too large: %d", frame->width);
        return false;
    }

    size_t width = (size_t) frame->width;
    size_t height = (size_t) frame->height;
    if (width > SIZE_MAX / 3) {
        LOGE("[automation] frame width overflows byte count: %d",
             frame->width);
        return false;
    }
    size_t row_bytes = width * 3;
    if (height > SIZE_MAX / row_bytes) {
        LOGE("[automation] frame height overflows byte count: %d",
             frame->height);
        return false;
    }
    size_t frame_bytes = row_bytes * height;

    sc_mutex_lock(&sink->lifecycle_mutex);
    if (sink->stopped) {
        sc_mutex_unlock(&sink->lifecycle_mutex);
        // The automation consumer has stopped. Drop subsequent frames without
        // propagating a decoder failure during shutdown.
        return true;
    }

    if (frame_bytes > sink->capacity) {
        uint8_t *pixels = realloc(sink->pixels, frame_bytes);
        if (!pixels) {
            sc_mutex_unlock(&sink->lifecycle_mutex);
            LOG_OOM();
            return false;
        }
        sink->pixels = pixels;
        sink->capacity = frame_bytes;
    }

    sink->sws = sws_getCachedContext(sink->sws,
                                     frame->width, frame->height, frame->format,
                                     frame->width, frame->height,
                                     AV_PIX_FMT_BGR24, SWS_BILINEAR,
                                     NULL, NULL, NULL);
    if (!sink->sws) {
        sc_mutex_unlock(&sink->lifecycle_mutex);
        LOGE("[automation] Could not create libswscale context");
        return false;
    }

    int dst_strides[] = { (int) row_bytes };
    uint8_t *dst_data[] = { sink->pixels };
    int scaled = sws_scale(sink->sws, (const uint8_t * const *) frame->data,
                           frame->linesize, 0, frame->height,
                           dst_data, dst_strides);
    if (scaled == frame->height) {
        sink->info.frame_width = (uint32_t) frame->width;
        sink->info.frame_height = (uint32_t) frame->height;
        sink->frame_bytes = frame_bytes;
        sc_cond_broadcast(&sink->frame_cond);
    }
    sc_mutex_unlock(&sink->lifecycle_mutex);

    if (scaled != frame->height) {
        LOGE("[automation] libswscale converted %d/%d rows",
             scaled, frame->height);
        return false;
    }
    return true;
}

static const struct sc_frame_sink_ops automation_sink_ops = {
    .open = automation_sink_open,
    .close = automation_sink_close,
    .push = automation_sink_push,
};

bool
sc_automation_sink_init(struct sc_automation_sink *sink) {
    memset(sink, 0, sizeof(*sink));
    if (!sc_mutex_init(&sink->lifecycle_mutex)) {
        return false;
    }
    if (!sc_cond_init(&sink->frame_cond)) {
        sc_mutex_destroy(&sink->lifecycle_mutex);
        return false;
    }
    sink->frame_sink.ops = &automation_sink_ops;
    return true;
}

void
sc_automation_sink_destroy(struct sc_automation_sink *sink) {
    if (!sink) {
        return;
    }

    sc_automation_sink_interrupt(sink);
    sc_mutex_lock(&sink->lifecycle_mutex);
    if (sink->sws) {
        sws_freeContext(sink->sws);
        sink->sws = NULL;
    }
    free(sink->pixels);
    sink->pixels = NULL;
    sink->capacity = 0;
    sink->frame_bytes = 0;
    sc_mutex_unlock(&sink->lifecycle_mutex);

    sc_cond_destroy(&sink->frame_cond);
    sc_mutex_destroy(&sink->lifecycle_mutex);
}

void
sc_automation_sink_interrupt(struct sc_automation_sink *sink) {
    if (!sink) {
        return;
    }
    sc_mutex_lock(&sink->lifecycle_mutex);
    sink->stopped = true;
    sc_cond_broadcast(&sink->frame_cond);
    sc_mutex_unlock(&sink->lifecycle_mutex);
}

bool
sc_automation_sink_get_frame_info(struct sc_automation_sink *sink,
                                  struct sc_automation_frame_info *info) {
    if (!sink || !info) {
        return false;
    }

    sc_mutex_lock(&sink->lifecycle_mutex);
    *info = sink->info;
    bool available = sink->frame_bytes > 0 && !sink->stopped;
    sc_mutex_unlock(&sink->lifecycle_mutex);
    return available;
}

bool
sc_automation_sink_snapshot(struct sc_automation_sink *sink,
                            struct sc_automation_frame_info *info,
                            uint8_t **pixels, size_t *capacity,
                            size_t *size) {
    if (!sink || !info || !pixels || !capacity || !size) {
        return false;
    }

    sc_mutex_lock(&sink->lifecycle_mutex);
    while (!sink->frame_bytes && !sink->stopped) {
        sc_cond_wait(&sink->frame_cond, &sink->lifecycle_mutex);
    }
    if (sink->stopped) {
        sc_mutex_unlock(&sink->lifecycle_mutex);
        return false;
    }

    size_t frame_bytes = sink->frame_bytes;
    if (*capacity < frame_bytes) {
        uint8_t *new_pixels = realloc(*pixels, frame_bytes);
        if (!new_pixels) {
            sc_mutex_unlock(&sink->lifecycle_mutex);
            LOG_OOM();
            return false;
        }
        *pixels = new_pixels;
        *capacity = frame_bytes;
    }
    *info = sink->info;
    memcpy(*pixels, sink->pixels, frame_bytes);
    *size = frame_bytes;
    sc_mutex_unlock(&sink->lifecycle_mutex);
    return true;
}

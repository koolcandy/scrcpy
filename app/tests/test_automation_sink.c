#include <assert.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>

#include "automation_sink.h"
#include "util/thread.h"

struct snapshot_wait {
    struct sc_automation_sink *sink;
    bool result;
    uint8_t *pixels;
    size_t capacity;
    size_t size;
};

static int
wait_for_snapshot(void *userdata) {
    struct snapshot_wait *wait = userdata;
    struct sc_automation_frame_info info;
    wait->result = sc_automation_sink_snapshot(
        wait->sink, &info, &wait->pixels, &wait->capacity, &wait->size);
    return 0;
}

static void
set_bgr_frame(AVFrame *frame, int width, int height, uint8_t *pixels) {
    frame->format = AV_PIX_FMT_BGR24;
    frame->width = width;
    frame->height = height;
    frame->data[0] = pixels;
    frame->linesize[0] = width * 3;
}

int
main(void) {
    struct sc_automation_sink sink;
    assert(sc_automation_sink_init(&sink));

    struct sc_stream_session session = {
        .video = {
            .width = 2,
            .height = 2,
        },
    };
    assert(sink.frame_sink.ops->open(&sink.frame_sink, NULL, &session));

    uint8_t pixels2[] = {
        1, 2, 3, 4, 5, 6,
        7, 8, 9, 10, 11, 12,
    };
    uint8_t pixels4[48];
    for (unsigned i = 0; i < sizeof(pixels4); ++i) {
        pixels4[i] = (uint8_t) (i + 1);
    }

    AVFrame *frame = av_frame_alloc();
    assert(frame);
    set_bgr_frame(frame, 2, 2, pixels2);
    assert(sink.frame_sink.ops->push(&sink.frame_sink, frame));

    struct sc_automation_frame_info info = { 0 };
    uint8_t *snapshot = NULL;
    size_t capacity = 0;
    size_t size = 0;
    assert(sc_automation_sink_snapshot(&sink, &info, &snapshot, &capacity,
                                       &size));
    assert(info.frame_width == 2);
    assert(info.frame_height == 2);
    assert(size == sizeof(pixels2));
    assert(!memcmp(snapshot, pixels2, sizeof(pixels2)));
    assert(sc_automation_sink_snapshot(&sink, &info, &snapshot, &capacity,
                                       &size));
    assert(size == sizeof(pixels2));

    set_bgr_frame(frame, 4, 4, pixels4);
    assert(sink.frame_sink.ops->push(&sink.frame_sink, frame));
    assert(sc_automation_sink_snapshot(&sink, &info, &snapshot, &capacity,
                                       &size));
    assert(info.frame_width == 4);
    assert(info.frame_height == 4);
    assert(size == sizeof(pixels4));
    assert(!memcmp(snapshot, pixels4, sizeof(pixels4)));

    sink.frame_sink.ops->close(&sink.frame_sink);
    assert(sink.frame_sink.ops->open(&sink.frame_sink, NULL, &session));
    set_bgr_frame(frame, 2, 2, pixels2);
    assert(sink.frame_sink.ops->push(&sink.frame_sink, frame));
    assert(sc_automation_sink_snapshot(&sink, &info, &snapshot, &capacity,
                                       &size));
    assert(size == sizeof(pixels2));

    struct sc_automation_sink stopped_sink;
    assert(sc_automation_sink_init(&stopped_sink));
    assert(stopped_sink.frame_sink.ops->open(&stopped_sink.frame_sink, NULL,
                                             &session));
    sc_automation_sink_interrupt(&stopped_sink);
    set_bgr_frame(frame, 2, 2, pixels2);
    assert(stopped_sink.frame_sink.ops->push(&stopped_sink.frame_sink, frame));
    stopped_sink.frame_sink.ops->close(&stopped_sink.frame_sink);
    sc_automation_sink_destroy(&stopped_sink);

    av_frame_free(&frame);
    sink.frame_sink.ops->close(&sink.frame_sink);
    sc_automation_sink_destroy(&sink);
    free(snapshot);

    struct sc_automation_sink waiting_sink;
    assert(sc_automation_sink_init(&waiting_sink));
    assert(waiting_sink.frame_sink.ops->open(&waiting_sink.frame_sink, NULL,
                                             &session));
    struct snapshot_wait wait = {
        .sink = &waiting_sink,
    };
    sc_thread thread;
    assert(sc_thread_create(&thread, wait_for_snapshot,
                            "auto-snapshot", &wait));
    sc_automation_sink_interrupt(&waiting_sink);
    sc_thread_join(&thread, NULL);
    assert(!wait.result);
    free(wait.pixels);
    waiting_sink.frame_sink.ops->close(&waiting_sink.frame_sink);
    sc_automation_sink_destroy(&waiting_sink);
    return 0;
}

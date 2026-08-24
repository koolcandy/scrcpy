#ifndef SC_AUTOMATION_SINK_H
#define SC_AUTOMATION_SINK_H

#include "common.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "trait/frame_sink.h"
#include "util/thread.h"

struct SwsContext;

struct sc_automation_frame_info {
    uint32_t frame_width;
    uint32_t frame_height;
};

struct sc_automation_sink {
    struct sc_frame_sink frame_sink;

    uint8_t *pixels;
    size_t capacity;
    size_t frame_bytes;
    struct sc_automation_frame_info info;
    bool stopped;

    struct SwsContext *sws;
    sc_mutex lifecycle_mutex;
    sc_cond frame_cond;
};

bool
sc_automation_sink_init(struct sc_automation_sink *sink);

void
sc_automation_sink_destroy(struct sc_automation_sink *sink);

void
sc_automation_sink_interrupt(struct sc_automation_sink *sink);

bool
sc_automation_sink_get_frame_info(struct sc_automation_sink *sink,
                                  struct sc_automation_frame_info *info);

bool
sc_automation_sink_snapshot(struct sc_automation_sink *sink,
                            struct sc_automation_frame_info *info,
                            uint8_t **pixels, size_t *capacity,
                            size_t *size);

#endif

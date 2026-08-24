#ifndef SC_AUTOMATION_IPC_H
#define SC_AUTOMATION_IPC_H

#include "common.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "automation_sink.h"
#include "controller.h"
#include "util/net.h"
#include "util/thread.h"

#define SC_AUTOMATION_COMMAND_MAX_SIZE 512u

enum sc_automation_command_type {
    SC_AUTOMATION_COMMAND_INVALID,
    SC_AUTOMATION_COMMAND_PING,
    SC_AUTOMATION_COMMAND_TOUCH,
    SC_AUTOMATION_COMMAND_FRAME,
};

enum sc_automation_touch_action {
    SC_AUTOMATION_TOUCH_DOWN,
    SC_AUTOMATION_TOUCH_MOVE,
    SC_AUTOMATION_TOUCH_UP,
};

struct sc_automation_command {
    enum sc_automation_command_type type;
    struct {
        enum sc_automation_touch_action action;
        int32_t x;
        int32_t y;
    } touch;
};

struct sc_automation_ipc {
    uint16_t port;
    sc_socket socket;
    uint8_t *frame_buffer;
    size_t frame_buffer_capacity;
    sc_thread thread;
    atomic_bool stop_requested;
    bool started;
    struct sc_controller *controller;
    struct sc_automation_sink *sink;
};

bool
sc_automation_parse_command(const char *line, size_t len,
                            struct sc_automation_command *command);

bool
sc_automation_ipc_init(struct sc_automation_ipc *ipc, uint16_t port,
                       struct sc_controller *controller,
                       struct sc_automation_sink *sink);

bool
sc_automation_ipc_start(struct sc_automation_ipc *ipc);

void
sc_automation_ipc_stop(struct sc_automation_ipc *ipc);

void
sc_automation_ipc_join(struct sc_automation_ipc *ipc);

void
sc_automation_ipc_destroy(struct sc_automation_ipc *ipc);

#endif

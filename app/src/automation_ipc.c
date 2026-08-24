#include "automation_ipc.h"

#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "android/input.h"
#include "control_msg.h"
#include "util/log.h"

static bool
parse_i32(const char *text, int32_t *value) {
    if (!text || !*text) {
        return false;
    }
    char *end;
    errno = 0;
    long long parsed = strtoll(text, &end, 10);
    if (errno || *end || parsed < INT32_MIN || parsed > INT32_MAX) {
        return false;
    }
    *value = (int32_t) parsed;
    return true;
}

static bool
parse_action(const char *text, enum sc_automation_touch_action *action) {
    if (!strcmp(text, "down")) {
        *action = SC_AUTOMATION_TOUCH_DOWN;
    } else if (!strcmp(text, "move")) {
        *action = SC_AUTOMATION_TOUCH_MOVE;
    } else if (!strcmp(text, "up")) {
        *action = SC_AUTOMATION_TOUCH_UP;
    } else {
        return false;
    }
    return true;
}

bool
sc_automation_parse_command(const char *line, size_t len,
                            struct sc_automation_command *command) {
    if (!line || !command || !len || len > SC_AUTOMATION_COMMAND_MAX_SIZE) {
        return false;
    }

    char buffer[SC_AUTOMATION_COMMAND_MAX_SIZE + 1];
    memcpy(buffer, line, len);
    buffer[len] = '\0';
    while (len && (buffer[len - 1] == '\n' || buffer[len - 1] == '\r'
                   || buffer[len - 1] == ' ' || buffer[len - 1] == '\t')) {
        buffer[--len] = '\0';
    }
    if (!len) {
        return false;
    }

    char *tokens[4] = { 0 };
    unsigned token_count = 0;
    char *cursor = buffer;
    while (*cursor) {
        while (*cursor == ' ' || *cursor == '\t') {
            ++cursor;
        }
        if (!*cursor) {
            break;
        }
        if (token_count == ARRAY_LEN(tokens)) {
            command->type = SC_AUTOMATION_COMMAND_INVALID;
            return false;
        }
        tokens[token_count++] = cursor;
        while (*cursor && *cursor != ' ' && *cursor != '\t') {
            ++cursor;
        }
        if (*cursor) {
            *cursor++ = '\0';
        }
    }

    memset(command, 0, sizeof(*command));
    if (token_count == 1 && !strcmp(tokens[0], "PING")) {
        command->type = SC_AUTOMATION_COMMAND_PING;
        return true;
    }
    if (token_count == 1 && !strcmp(tokens[0], "FRAME")) {
        command->type = SC_AUTOMATION_COMMAND_FRAME;
        return true;
    }
    if (token_count == 4 && !strcmp(tokens[0], "TOUCH")) {
        bool valid = parse_action(tokens[1], &command->touch.action)
            && parse_i32(tokens[2], &command->touch.x)
            && parse_i32(tokens[3], &command->touch.y);
        if (valid) {
            command->type = SC_AUTOMATION_COMMAND_TOUCH;
            return true;
        }
    }

    command->type = SC_AUTOMATION_COMMAND_INVALID;
    return false;
}

static bool
send_bytes(sc_socket socket, const void *data, size_t len) {
#ifdef _WIN32
    if (len > INT_MAX) {
        return false;
    }
#endif
    ssize_t sent = net_send_all(socket, data, len);
    return sent >= 0 && (size_t) sent == len;
}

static bool
send_response(sc_socket socket, const char *response) {
    return send_bytes(socket, response, strlen(response));
}

static bool
send_error(sc_socket socket, const char *reason) {
    char response[128];
    snprintf(response, sizeof(response), "ERR %s\n", reason);
    return send_response(socket, response);
}

static bool
send_frame(struct sc_automation_ipc *ipc) {
    struct sc_automation_frame_info info;
    size_t frame_bytes;
    if (!sc_automation_sink_snapshot(ipc->sink, &info,
                                     &ipc->frame_buffer,
                                     &ipc->frame_buffer_capacity,
                                     &frame_bytes)) {
        return false;
    }

    char header[64];
    int len = snprintf(header, sizeof(header),
                       "FRAME %" PRIu32 " %" PRIu32 "\n",
                       info.frame_width, info.frame_height);
    if (len <= 0 || (size_t) len >= sizeof(header)) {
        return false;
    }
    return send_bytes(ipc->socket, header, (size_t) len)
        && send_bytes(ipc->socket, ipc->frame_buffer, frame_bytes);
}

static bool
handle_command(struct sc_automation_ipc *ipc,
               const struct sc_automation_command *command) {
    if (command->type == SC_AUTOMATION_COMMAND_PING) {
        return send_response(ipc->socket, "PONG\n");
    }
    if (command->type == SC_AUTOMATION_COMMAND_FRAME) {
        return send_frame(ipc);
    }
    if (command->type != SC_AUTOMATION_COMMAND_TOUCH) {
        return send_error(ipc->socket, "invalid_command");
    }
    if (!ipc->controller) {
        return send_error(ipc->socket, "no_controller");
    }

    struct sc_automation_frame_info info;
    if (!sc_automation_sink_get_frame_info(ipc->sink, &info)
            || !info.frame_width || !info.frame_height) {
        return send_error(ipc->socket, "no_frame");
    }
    if (info.frame_width > UINT16_MAX || info.frame_height > UINT16_MAX) {
        return send_error(ipc->socket, "frame_too_large");
    }

    int32_t max_x = (int32_t) info.frame_width - 1;
    int32_t max_y = (int32_t) info.frame_height - 1;
    struct sc_control_msg msg = { 0 };
    msg.type = SC_CONTROL_MSG_TYPE_INJECT_TOUCH_EVENT;
    msg.inject_touch_event.action =
        command->touch.action == SC_AUTOMATION_TOUCH_DOWN
            ? AMOTION_EVENT_ACTION_DOWN
            : command->touch.action == SC_AUTOMATION_TOUCH_MOVE
                ? AMOTION_EVENT_ACTION_MOVE
                : AMOTION_EVENT_ACTION_UP;
    msg.inject_touch_event.action_button = 0;
    msg.inject_touch_event.buttons = 0;
    msg.inject_touch_event.pointer_id = SC_POINTER_ID_GENERIC_FINGER;
    msg.inject_touch_event.position.screen_size.width =
        (uint16_t) info.frame_width;
    msg.inject_touch_event.position.screen_size.height =
        (uint16_t) info.frame_height;
    msg.inject_touch_event.position.point.x = CLAMP(command->touch.x, 0, max_x);
    msg.inject_touch_event.position.point.y = CLAMP(command->touch.y, 0, max_y);
    msg.inject_touch_event.pressure =
        command->touch.action == SC_AUTOMATION_TOUCH_UP ? 0.f : 1.f;

    if (!sc_controller_push_msg(ipc->controller, &msg)) {
        return send_error(ipc->socket, "controller_stopped");
    }
    return send_response(ipc->socket, "OK\n");
}

static int
automation_ipc_thread(void *userdata) {
    struct sc_automation_ipc *ipc = userdata;
    char line[SC_AUTOMATION_COMMAND_MAX_SIZE + 1];
    size_t line_len = 0;
    bool oversized = false;

    while (!atomic_load_explicit(&ipc->stop_requested, memory_order_acquire)) {
        char input[256];
        ssize_t received = net_recv(ipc->socket, input, sizeof(input));
        if (received <= 0) {
            break;
        }
        for (ssize_t i = 0; i < received; ++i) {
            char ch = input[i];
            if (ch == '\n') {
                if (oversized) {
                    if (!send_error(ipc->socket, "command_too_long")) {
                        return 0;
                    }
                } else if (!line_len) {
                    if (!send_error(ipc->socket, "invalid_command")) {
                        return 0;
                    }
                } else {
                    struct sc_automation_command command;
                    if (!sc_automation_parse_command(line, line_len,
                                                     &command)) {
                        if (!send_error(ipc->socket, "invalid_command")) {
                            return 0;
                        }
                    } else if (!handle_command(ipc, &command)) {
                        return 0;
                    }
                }
                line_len = 0;
                oversized = false;
            } else if (!oversized) {
                if (line_len == SC_AUTOMATION_COMMAND_MAX_SIZE) {
                    oversized = true;
                } else {
                    line[line_len++] = ch;
                }
            }
        }
    }
    return 0;
}

bool
sc_automation_ipc_init(struct sc_automation_ipc *ipc, uint16_t port,
                       struct sc_controller *controller,
                       struct sc_automation_sink *sink) {
    memset(ipc, 0, sizeof(*ipc));
    ipc->socket = SC_SOCKET_NONE;
    if (!port || !sink) {
        return false;
    }
    ipc->port = port;
    ipc->controller = controller;
    ipc->sink = sink;
    atomic_init(&ipc->stop_requested, false);
    return true;
}

bool
sc_automation_ipc_start(struct sc_automation_ipc *ipc) {
    ipc->socket = net_socket();
    if (ipc->socket == SC_SOCKET_NONE
            || !net_connect(ipc->socket, IPV4_LOCALHOST, ipc->port)) {
        if (ipc->socket != SC_SOCKET_NONE) {
            net_close(ipc->socket);
            ipc->socket = SC_SOCKET_NONE;
        }
        return false;
    }

    atomic_store_explicit(&ipc->stop_requested, false, memory_order_release);
    if (!sc_thread_create(&ipc->thread, automation_ipc_thread, "sc-auto-ipc",
                          ipc)) {
        net_close(ipc->socket);
        ipc->socket = SC_SOCKET_NONE;
        return false;
    }
    ipc->started = true;
    return true;
}

void
sc_automation_ipc_stop(struct sc_automation_ipc *ipc) {
    if (ipc && ipc->started
            && !atomic_exchange_explicit(&ipc->stop_requested, true,
                                         memory_order_acq_rel)) {
        sc_automation_sink_interrupt(ipc->sink);
        net_interrupt(ipc->socket);
    }
}

void
sc_automation_ipc_join(struct sc_automation_ipc *ipc) {
    if (!ipc || !ipc->started) {
        return;
    }
    sc_thread_join(&ipc->thread, NULL);
    net_close(ipc->socket);
    ipc->socket = SC_SOCKET_NONE;
    ipc->started = false;
}

void
sc_automation_ipc_destroy(struct sc_automation_ipc *ipc) {
    if (!ipc) {
        return;
    }
    sc_automation_ipc_stop(ipc);
    sc_automation_ipc_join(ipc);
    free(ipc->frame_buffer);
    ipc->frame_buffer = NULL;
    ipc->frame_buffer_capacity = 0;
}

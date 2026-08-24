#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "automation_ipc.h"

bool
sc_controller_push_msg(struct sc_controller *controller,
                       const struct sc_control_msg *msg) {
    (void) controller;
    (void) msg;
    return false;
}

bool
sc_automation_sink_get_frame_info(struct sc_automation_sink *sink,
                                  struct sc_automation_frame_info *info) {
    (void) sink;
    memset(info, 0, sizeof(*info));
    return false;
}

bool
sc_automation_sink_snapshot(struct sc_automation_sink *sink,
                            struct sc_automation_frame_info *info,
                            uint8_t **pixels, size_t *capacity,
                            size_t *size) {
    (void) sink;
    (void) info;
    (void) pixels;
    (void) capacity;
    (void) size;
    return false;
}

void
sc_automation_sink_interrupt(struct sc_automation_sink *sink) {
    (void) sink;
}

static struct sc_automation_command
parse(const char *line) {
    struct sc_automation_command command;
    assert(sc_automation_parse_command(line, strlen(line), &command));
    return command;
}

static void
assert_invalid(const char *line) {
    struct sc_automation_command command;
    assert(!sc_automation_parse_command(line, strlen(line), &command));
    assert(command.type == SC_AUTOMATION_COMMAND_INVALID);
}

int
main(void) {
    struct sc_automation_command command = parse("PING");
    assert(command.type == SC_AUTOMATION_COMMAND_PING);

    command = parse("FRAME");
    assert(command.type == SC_AUTOMATION_COMMAND_FRAME);

    command = parse("TOUCH down 1 2");
    assert(command.type == SC_AUTOMATION_COMMAND_TOUCH);
    assert(command.touch.action == SC_AUTOMATION_TOUCH_DOWN);
    assert(command.touch.x == 1);
    assert(command.touch.y == 2);

    command = parse("TOUCH move -12 100");
    assert(command.touch.action == SC_AUTOMATION_TOUCH_MOVE);
    assert(command.touch.x == -12);
    assert(command.touch.y == 100);

    command = parse("TOUCH up 2147483647 -2147483648");
    assert(command.touch.action == SC_AUTOMATION_TOUCH_UP);
    assert(command.touch.x == INT32_MAX);
    assert(command.touch.y == INT32_MIN);

    struct sc_automation_command invalid;
    assert(!sc_automation_parse_command("", 0, &invalid));
    assert_invalid("PING extra");
    assert_invalid("FRAME 1");
    assert_invalid("TOUCH");
    assert_invalid("TOUCH down");
    assert_invalid("TOUCH bad 1 2");
    assert_invalid("TOUCH down x 1");
    assert_invalid("TOUCH down 1 x");
    assert_invalid("KEY down 4 0 0");
    assert_invalid("RESET_VIDEO");

    char oversized[SC_AUTOMATION_COMMAND_MAX_SIZE + 1];
    memset(oversized, 'x', sizeof(oversized));
    assert(!sc_automation_parse_command(oversized, sizeof(oversized),
                                        &invalid));
    return 0;
}

#ifndef SC_AUTOMATION_H
#define SC_AUTOMATION_H

#include "common.h"

#include <stdbool.h>
#include <stdint.h>

#include "automation_ipc.h"
#include "automation_sink.h"
#include "controller.h"
#include "trait/frame_sink.h"

enum sc_automation_env_status {
    SC_AUTOMATION_ENV_DISABLED,
    SC_AUTOMATION_ENV_ENABLED,
    SC_AUTOMATION_ENV_INVALID,
};

struct sc_automation_params {
    uint16_t port;
};

struct sc_automation {
    struct sc_automation_sink sink;
    struct sc_automation_ipc ipc;
    uint16_t port;
    bool ipc_initialized;
};

enum sc_automation_env_status
sc_automation_parse_env(struct sc_automation_params *params);

bool
sc_automation_init(struct sc_automation *automation,
                   const struct sc_automation_params *params);

struct sc_frame_sink *
sc_automation_get_frame_sink(struct sc_automation *automation);

bool
sc_automation_start(struct sc_automation *automation,
                    struct sc_controller *controller);

void
sc_automation_stop(struct sc_automation *automation);

void
sc_automation_destroy(struct sc_automation *automation);

#endif

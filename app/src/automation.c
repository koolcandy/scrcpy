#include "automation.h"

#include <assert.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "util/log.h"

enum sc_automation_env_status
sc_automation_parse_env(struct sc_automation_params *params) {
    const char *value = getenv("SCRCPY_AUTOMATION_PORT");
    if (!value || !*value) {
        return SC_AUTOMATION_ENV_DISABLED;
    }
    if (!params) {
        return SC_AUTOMATION_ENV_INVALID;
    }

    char *end;
    errno = 0;
    unsigned long parsed = strtoul(value, &end, 10);
    if (errno || *end || !parsed || parsed > UINT16_MAX) {
        LOGE("[automation] Invalid SCRCPY_AUTOMATION_PORT: %s", value);
        return SC_AUTOMATION_ENV_INVALID;
    }
    params->port = (uint16_t) parsed;
    return SC_AUTOMATION_ENV_ENABLED;
}

bool
sc_automation_init(struct sc_automation *automation,
                   const struct sc_automation_params *params) {
    memset(automation, 0, sizeof(*automation));
    automation->port = params->port;
    if (!sc_automation_sink_init(&automation->sink)) {
        return false;
    }
    return true;
}

struct sc_frame_sink *
sc_automation_get_frame_sink(struct sc_automation *automation) {
    return &automation->sink.frame_sink;
}

bool
sc_automation_start(struct sc_automation *automation,
                    struct sc_controller *controller) {
    assert(controller);
    if (!sc_automation_ipc_init(&automation->ipc, automation->port,
                                controller, &automation->sink)) {
        return false;
    }
    automation->ipc_initialized = true;
    if (!sc_automation_ipc_start(&automation->ipc)) {
        sc_automation_ipc_destroy(&automation->ipc);
        automation->ipc_initialized = false;
        return false;
    }
    return true;
}

void
sc_automation_stop(struct sc_automation *automation) {
    if (!automation->ipc_initialized) {
        return;
    }
    sc_automation_ipc_stop(&automation->ipc);
    sc_automation_ipc_join(&automation->ipc);
}

void
sc_automation_destroy(struct sc_automation *automation) {
    if (!automation) {
        return;
    }
    if (automation->ipc_initialized) {
        sc_automation_ipc_destroy(&automation->ipc);
        automation->ipc_initialized = false;
    }
    sc_automation_sink_destroy(&automation->sink);
}

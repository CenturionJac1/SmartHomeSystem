#ifndef NODE_CLIENT_H
#define NODE_CLIENT_H

#include <stdint.h>
#include <stddef.h>

#include "esp_err.h"

/* Read the current status of a remote node. */

esp_err_t NodeClient_GetStatus(
    uint8_t node_id,
    char *response,
    size_t response_size
);

/* Send a control command to a remote node. */

esp_err_t NodeClient_Control(
    uint8_t node_id,
    const char *action,
    const char *value
);

#endif
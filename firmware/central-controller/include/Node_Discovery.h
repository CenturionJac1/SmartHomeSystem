#ifndef NODE_DISCOVERY_H
#define NODE_DISCOVERY_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define DISCOVERED_NODE_IP_LENGTH 16

typedef struct {
    uint8_t node_id;
    uint8_t profile;

    char ip[DISCOVERED_NODE_IP_LENGTH];

    bool online;
    int64_t last_seen_us;

} DiscoveredNode;

/* Start background UDP discovery. */
esp_err_t NodeDiscovery_Init(void);

/* Retrieve the latest information for a node. */
bool NodeDiscovery_GetNode(
    uint8_t node_id,
    DiscoveredNode *node
);

/* Check whether a node has responded recently. */
bool NodeDiscovery_IsOnline(uint8_t node_id);

#endif
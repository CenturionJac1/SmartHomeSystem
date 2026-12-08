#ifndef NODE_WIFI_H
#define NODE_WIFI_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* Initialize Wi-Fi in station mode. */
esp_err_t NodeWiFi_Init(void);

/* Check whether the node has obtained an IP address. */
bool NodeWiFi_IsConnected(void);

/* Wait for a valid network connection. */
bool NodeWiFi_WaitConnected(uint32_t timeout_ms);

#endif
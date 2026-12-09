#ifndef NODE_CONFIG_H
#define NODE_CONFIG_H

#include "../../shared/include/nodeProtocol.h"

/* Central controller Wi-Fi configuration */
#define NODE_WIFI_SSID     "SmartHomeSystem"
#define NODE_WIFI_PASSWORD "SmartHome2026"

/* Default device for integration testing */
#ifndef DEVICE_NODE_ID
#define DEVICE_NODE_ID NODE_ID_OUTLET
#endif

/* Select the device profile based on its unique ID */

#if DEVICE_NODE_ID == NODE_ID_LIGHT

#define DEVICE_PROFILE NODE_PROFILE_LIGHT
#define DEVICE_NAME "Smart Light"

#elif DEVICE_NODE_ID == NODE_ID_OUTLET

#define DEVICE_PROFILE NODE_PROFILE_POWER_OUTLET
#define DEVICE_NAME "Smart Outlet"

#elif DEVICE_NODE_ID == NODE_ID_HUMIDIFIER_1

#define DEVICE_PROFILE NODE_PROFILE_HUMIDIFIER
#define DEVICE_NAME "Humidifier 1"

#elif DEVICE_NODE_ID == NODE_ID_HUMIDIFIER_2

/* Reserved for future expansion */
#define DEVICE_PROFILE NODE_PROFILE_HUMIDIFIER
#define DEVICE_NAME "Humidifier 2"

#elif DEVICE_NODE_ID == NODE_ID_SOIL

#define DEVICE_PROFILE NODE_PROFILE_SOIL
#define DEVICE_NAME "Soil Moisture"

#else

#error "Invalid DEVICE_NODE_ID"

#endif

#define NODE_HTTP_PORT 80

#endif

#ifndef DEVICE_MANAGER_H
#define DEVICE_MANAGER_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "Power_Sensor.h"

// Light operating states.
typedef enum {
    LIGHT_AUTO_OFF   = 0,
    LIGHT_AUTO_ON    = 1,
    LIGHT_MANUAL_ON  = 2,
    LIGHT_MANUAL_OFF = 3,
    LIGHT_ERROR      = 4
} LightState;

typedef enum {
    LIGHT_MODE_AUTO = 0,
    LIGHT_MODE_ON   = 1,
    LIGHT_MODE_OFF  = 2
} LightMode;

// Light and PIR status
typedef struct {
    bool available;
    LightState state;
    bool motion;
    bool sensor_error;
} LightStatus;

// Outlet status
typedef struct {
    bool available;
    bool on;
    uint32_t remaining_seconds;
    PowerSensorStatus power;
} OutletStatus;

// Humidifier status
typedef struct {
    bool available;
    bool busy;
    bool mist_state_known;
    bool mist_on;
} HumidifierStatus;

// Soil moisture status
typedef struct {
    bool valid;
    int raw;
    bool calibrated;
    float percent;
} SoilStatus;

// Initialize all integrated devices
esp_err_t DeviceManager_Init(void);

// Light
esp_err_t DeviceManager_SetLightMode(LightMode mode);
LightStatus DeviceManager_GetLightStatus(void);

// Outlet
esp_err_t DeviceManager_SetOutlet(bool on);
esp_err_t DeviceManager_SetOutletTimer(uint32_t seconds);
esp_err_t DeviceManager_CancelOutletTimer(void);
OutletStatus DeviceManager_GetOutletStatus(void);

// Humidifier
esp_err_t DeviceManager_ToggleHumidifier(uint8_t id);
HumidifierStatus DeviceManager_GetHumidifierStatus(uint8_t id);

// Soil moisture
SoilStatus DeviceManager_GetSoilStatus(void);

#endif

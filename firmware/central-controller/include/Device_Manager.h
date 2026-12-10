#ifndef DEVICE_MANAGER_H
#define DEVICE_MANAGER_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define HUMIDIFIER_1 0
#define HUMIDIFIER_2 1
#define HUMIDIFIER_COUNT 2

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

typedef struct {
    bool valid;
    float voltage;
    float current;
    float watts;
    float energy_kwh;
    float frequency;
    float power_factor;
    bool alarm;
} PowerSensorStatus;

typedef struct {
    bool available;
    LightState state;
    bool motion;
    bool sensor_error;
} LightStatus;

typedef struct {
    bool available;
    bool on;
    uint32_t remaining_seconds;
    PowerSensorStatus power;
} OutletStatus;

typedef struct {
    bool available;
    bool busy;
    bool mist_state_known;
    bool mist_on;
} HumidifierStatus;

typedef struct {
    bool valid;
    int raw;
    bool calibrated;
    float percent;
} SoilStatus;

/* Initialize remote device management. */

esp_err_t DeviceManager_Init(void);

/* Smart Light */

esp_err_t DeviceManager_SetLightMode(
    LightMode mode
);

LightStatus DeviceManager_GetLightStatus(void);

/* Smart Outlet */

esp_err_t DeviceManager_SetOutlet(bool on);

esp_err_t DeviceManager_SetOutletTimer(
    uint32_t seconds
);

esp_err_t DeviceManager_CancelOutletTimer(void);

OutletStatus DeviceManager_GetOutletStatus(void);

/* Humidifier */

esp_err_t DeviceManager_ToggleHumidifier(
    uint8_t id
);

esp_err_t DeviceManager_SetHumidifier(uint8_t id, bool on);

HumidifierStatus DeviceManager_GetHumidifierStatus(
    uint8_t id
);

/* Soil Moisture */

SoilStatus DeviceManager_GetSoilStatus(void);

#endif
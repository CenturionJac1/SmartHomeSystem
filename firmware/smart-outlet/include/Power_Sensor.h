#ifndef POWER_SENSOR_H
#define POWER_SENSOR_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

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

esp_err_t PowerSensor_Init(void);

PowerSensorStatus PowerSensor_GetStatus(void);

#endif
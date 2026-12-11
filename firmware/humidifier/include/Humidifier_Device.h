
#ifndef HUMIDIFIER_DEVICE_H
#define HUMIDIFIER_DEVICE_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define HUMIDIFIER_COUNT 2

#define HUMIDIFIER_1 0
#define HUMIDIFIER_2 1

esp_err_t HumidifierDevice_Init(void);

esp_err_t HumidifierDevice_Toggle(uint8_t id);

esp_err_t HumidifierDevice_SetState(uint8_t id, bool on);

bool HumidifierDevice_GetState(uint8_t id);

bool HumidifierDevice_IsStateKnown(uint8_t id);

bool HumidifierDevice_IsAvailable(uint8_t id);

bool HumidifierDevice_IsBusy(uint8_t id);

#endif

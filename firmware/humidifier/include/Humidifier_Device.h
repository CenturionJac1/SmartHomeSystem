
#ifndef HUMIDIFIER_DEVICE_H
#define HUMIDIFIER_DEVICE_H

#include <stdbool.h>
#include "esp_err.h"

esp_err_t HumidifierDevice_Init(void);

esp_err_t HumidifierDevice_Toggle(void);

bool HumidifierDevice_IsAvailable(void);

bool HumidifierDevice_IsBusy(void);

#endif

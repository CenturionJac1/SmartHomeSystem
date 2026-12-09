
#ifndef LIGHT_DEVICE_H
#define LIGHT_DEVICE_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t LightDevice_Init(void);

uint8_t LightDevice_GetState(void);

uint8_t LightDevice_SetCommand(uint8_t command);

bool LightDevice_GetMotion(void);

#endif

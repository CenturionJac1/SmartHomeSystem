
#ifndef SOIL_DEVICE_H
#define SOIL_DEVICE_H

#include <stdbool.h>
#include "esp_err.h"

esp_err_t SoilDevice_Init(void);

int SoilDevice_GetRaw(void);

bool SoilDevice_IsValid(void);

#endif

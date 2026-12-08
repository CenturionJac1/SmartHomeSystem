
#ifndef OUTLET_DEVICE_H
#define OUTLET_DEVICE_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t OutletDevice_Init(void);

esp_err_t OutletDevice_SetPower(bool on);

esp_err_t OutletDevice_SetTimer(uint32_t seconds);

esp_err_t OutletDevice_CancelTimer(void);

esp_err_t OutletDevice_GetStatus(
    bool *on,
    uint32_t *remaining_seconds
);

#endif


#include "Device_Manager.h"

#include "Light_Device.h"
#include "Outlet_Device.h"
#include "Humidifier_Device.h"
#include "Soil_Device.h"

#include "Sensor_Read.h"
#include "esp_log.h"

static const char *TAG = "Device_Manager";

static bool manager_initialized = false;

static bool light_ready = false;
static bool outlet_ready = false;
static bool humidifier_ready = false;
static bool soil_ready = false;


// Initialize all device modules
esp_err_t DeviceManager_Init(void)
{
    if (manager_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGI(TAG, "Initializing smart home devices");

    esp_err_t result;
    esp_err_t first_error = ESP_OK;

    // Smart Light
    result = LightDevice_Init();

    light_ready = (result == ESP_OK);

    if (light_ready) {
        ESP_LOGI(TAG, "Smart Light initialized");
    } else {
        ESP_LOGE(
            TAG,
            "Smart Light initialization failed: %s",
            esp_err_to_name(result)
        );

        if (first_error == ESP_OK) {
            first_error = result;
        }
    }

    // Smart Outlet
    result = OutletDevice_Init();

    outlet_ready = (result == ESP_OK);

    if (outlet_ready) {
        ESP_LOGI(TAG, "Smart Outlet initialized");
    } else {
        ESP_LOGE(
            TAG,
            "Smart Outlet initialization failed: %s",
            esp_err_to_name(result)
        );

        if (first_error == ESP_OK) {
            first_error = result;
        }
    }

    // Humidifier
    result = HumidifierDevice_Init();

    humidifier_ready = (result == ESP_OK);

    if (humidifier_ready) {
        ESP_LOGI(TAG, "Humidifier initialized");
    } else {
        ESP_LOGE(
            TAG,
            "Humidifier initialization failed: %s",
            esp_err_to_name(result)
        );

        if (first_error == ESP_OK) {
            first_error = result;
        }
    }

    // Soil Moisture Sensor
    result = SoilDevice_Init();

    soil_ready = (result == ESP_OK);

    if (soil_ready) {
        ESP_LOGI(TAG, "Soil Moisture initialized");
    } else {
        ESP_LOGE(
            TAG,
            "Soil Moisture initialization failed: %s",
            esp_err_to_name(result)
        );

        if (first_error == ESP_OK) {
            first_error = result;
        }
    }

    manager_initialized = true;

    if (first_error == ESP_OK) {
        ESP_LOGI(TAG, "All devices initialized");
    } else {
        ESP_LOGW(
            TAG,
            "One or more devices failed to initialize"
        );
    }

    return first_error;
}


// ==================================================
// Smart Light
// ==================================================

esp_err_t DeviceManager_SetLightMode(LightMode mode)
{
    if (!light_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    switch (mode) {
        case LIGHT_MODE_AUTO:
        case LIGHT_MODE_ON:
        case LIGHT_MODE_OFF:
            break;

        default:
            return ESP_ERR_INVALID_ARG;
    }

    uint8_t result =
        LightDevice_SetCommand((uint8_t)mode);

    if (result != 0) {
        ESP_LOGW(
            TAG,
            "Light command failed: %u",
            (unsigned int)result
        );

        return ESP_FAIL;
    }

    return ESP_OK;
}


LightStatus DeviceManager_GetLightStatus(void)
{
    LightStatus status = {
        .available = false,
        .state = LIGHT_ERROR,
        .motion = false,
        .sensor_error = true,
    };

    if (!light_ready) {
        return status;
    }

    status.available = true;

    uint8_t state = LightDevice_GetState();

    if (state <= LIGHT_ERROR) {
        status.state = (LightState)state;
    }

    status.motion = LightDevice_GetMotion();
    status.sensor_error = Sensor_Error();

    return status;
}



// ==================================================
// Smart Outlet
// ==================================================

esp_err_t DeviceManager_SetOutlet(bool on)
{
    if (!outlet_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    return OutletDevice_SetPower(on);
}


esp_err_t DeviceManager_SetOutletTimer(uint32_t seconds)
{
    if (!outlet_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    return OutletDevice_SetTimer(seconds);
}


esp_err_t DeviceManager_CancelOutletTimer(void)
{
    if (!outlet_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    return OutletDevice_CancelTimer();
}


OutletStatus DeviceManager_GetOutletStatus(void)
{
    OutletStatus status = {
        .available = false,
        .on = false,
        .remaining_seconds = 0,
    };

    if (!outlet_ready) {
        return status;
    }

    esp_err_t result = OutletDevice_GetStatus(
        &status.on,
        &status.remaining_seconds
    );

    if (result != ESP_OK) {
        ESP_LOGW(
            TAG,
            "Unable to read outlet status: %s",
            esp_err_to_name(result)
        );

        return status;
    }

    status.available = true;

    return status;
}



// ==================================================
// Humidifier
// ==================================================

esp_err_t DeviceManager_ToggleHumidifier(void)
{
    if (!humidifier_ready ||
        !HumidifierDevice_IsAvailable()) {

        return ESP_ERR_INVALID_STATE;
    }

    return HumidifierDevice_Toggle();
}


HumidifierStatus DeviceManager_GetHumidifierStatus(void)
{
    HumidifierStatus status = {
        .available = false,
        .busy = false,
        .mist_state_known = false,
        .mist_on = false,
    };

    if (!humidifier_ready) {
        return status;
    }

    status.available =
        HumidifierDevice_IsAvailable();

    status.busy =
        HumidifierDevice_IsBusy();

    // The servo presses the MIST button.
    // Actual mist output is not measured.
    status.mist_state_known = false;

    return status;
}


// ==================================================
// Soil Moisture Sensor
// ==================================================

SoilStatus DeviceManager_GetSoilStatus(void)
{
    SoilStatus status = {
        .valid = false,
        .raw = -1,
        .calibrated = false,
        .percent = 0.0f,
    };

    if (!soil_ready) {
        return status;
    }

    int raw = SoilDevice_GetRaw();

    if (raw < 0 || raw > 4095) {
        return status;
    }

    status.raw = raw;
    status.valid = true;

    // Calibration values must be measured
    // using the actual soil moisture sensor.
    status.calibrated = false;

    return status;
}

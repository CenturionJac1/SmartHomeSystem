#include "esp_log.h"
#include "esp_err.h"

#include "Node_Config.h"
#include "Node_WiFi.h"
#include "Node_Responder.h"
#include "Node_Server.h"

#if DEVICE_NODE_ID == NODE_ID_LIGHT

#include "Light_Device.h"

#elif DEVICE_NODE_ID == NODE_ID_OUTLET

#include "Outlet_Device.h"
#include "Power_Sensor.h"

#elif DEVICE_NODE_ID == NODE_ID_HUMIDIFIER_1

#include "Humidifier_Device.h"

#elif DEVICE_NODE_ID == NODE_ID_SOIL

#include "Soil_Device.h"

#endif

static const char *TAG = "Distributed_Node";


void app_main(void)
{
    ESP_LOGI(
        TAG,
        "Smart Home Distributed Node"
    );

    ESP_LOGI(
        TAG,
        "Device: %s",
        DEVICE_NAME
    );

    ESP_LOGI(
        TAG,
        "Node ID: %u",
        (unsigned)DEVICE_NODE_ID
    );

    ESP_LOGI(
        TAG,
        "Device profile: %u",
        (unsigned)DEVICE_PROFILE
    );

    /* Initialize local hardware. */

#if DEVICE_NODE_ID == NODE_ID_LIGHT

    ESP_ERROR_CHECK(
        LightDevice_Init()
    );

    ESP_LOGI(
        TAG,
        "Smart Light hardware initialized"
    );

#elif DEVICE_NODE_ID == NODE_ID_OUTLET

    ESP_ERROR_CHECK(
        OutletDevice_Init()
    );

    ESP_LOGI(
        TAG,
        "Smart Outlet hardware initialized"
    );

    esp_err_t power_result =
        PowerSensor_Init();

    if (power_result != ESP_OK) {

        ESP_LOGW(
            TAG,
            "Power sensor initialization failed: %s",
            esp_err_to_name(power_result)
        );

    } else {

        ESP_LOGI(
            TAG,
            "PZEM power monitoring initialized"
        );
    }

#elif DEVICE_NODE_ID == NODE_ID_HUMIDIFIER_1

    ESP_ERROR_CHECK(
        HumidifierDevice_Init()
    );

    ESP_LOGI(
        TAG,
        "Humidifier 1 hardware initialized"
    );

#elif DEVICE_NODE_ID == NODE_ID_SOIL

    ESP_ERROR_CHECK(
        SoilDevice_Init()
    );

    ESP_LOGI(
        TAG,
        "Soil moisture sensor initialized"
    );

#endif

    /* Initialize wireless communication. */

    ESP_ERROR_CHECK(
        NodeWiFi_Init()
    );

    ESP_ERROR_CHECK(
        NodeResponder_Init()
    );

    ESP_ERROR_CHECK(
        NodeServer_Start()
    );

    ESP_LOGI(
        TAG,
        "Waiting for central controller"
    );
}
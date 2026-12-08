#include "esp_log.h"
#include "esp_err.h"

#include "Node_Config.h"
#include "Node_WiFi.h"
#include "Node_Responder.h"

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

    ESP_ERROR_CHECK(
        NodeWiFi_Init()
    );

    ESP_ERROR_CHECK(
        NodeResponder_Init()
    );

    ESP_LOGI(
        TAG,
        "Waiting for central controller"
    );
}
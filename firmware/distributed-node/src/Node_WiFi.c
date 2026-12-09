#include "Node_WiFi.h"
#include "Node_Config.h"

#include <string.h>

#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "nvs_flash.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_RECONNECT_MS  2000

static const char *TAG = "Node_WiFi";

static EventGroupHandle_t wifi_events = NULL;
static TaskHandle_t reconnect_task_handle = NULL;


/* Retry connection without blocking the event loop. */
static void reconnect_task(void *arg)
{
    (void)arg;

    while (true) {

        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        while (!NodeWiFi_IsConnected()) {

            vTaskDelay(
                pdMS_TO_TICKS(WIFI_RECONNECT_MS)
            );

            if (NodeWiFi_IsConnected()) {
                break;
            }

            ESP_LOGI(
                TAG,
                "Reconnecting to central controller"
            );

            esp_err_t result = esp_wifi_connect();

            if (result != ESP_OK) {

                ESP_LOGW(
                    TAG,
                    "Reconnect attempt: %s",
                    esp_err_to_name(result)
                );
            }

            /*
             * Allow the connection attempt and DHCP
             * negotiation to complete.
             */
            if (NodeWiFi_WaitConnected(10000)) {
                break;
            }
        }
    }
}


/* Handle Wi-Fi and IP events. */
static void wifi_event_handler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data)
{
    (void)arg;

    if (event_base == WIFI_EVENT &&
        event_id == WIFI_EVENT_STA_START) {

        ESP_LOGI(TAG, "Wi-Fi station started");

        xTaskNotifyGive(reconnect_task_handle);
    }

    else if (event_base == WIFI_EVENT &&
             event_id == WIFI_EVENT_STA_DISCONNECTED) {

        xEventGroupClearBits(
            wifi_events,
            WIFI_CONNECTED_BIT
        );

        ESP_LOGW(
            TAG,
            "Disconnected from central controller"
        );

        xTaskNotifyGive(reconnect_task_handle);
    }

    else if (event_base == IP_EVENT &&
             event_id == IP_EVENT_STA_LOST_IP) {

        xEventGroupClearBits(
            wifi_events,
            WIFI_CONNECTED_BIT
        );

        xTaskNotifyGive(reconnect_task_handle);
    }

    else if (event_base == IP_EVENT &&
             event_id == IP_EVENT_STA_GOT_IP) {

        ip_event_got_ip_t *event =
            (ip_event_got_ip_t *)event_data;

        ESP_LOGI(
            TAG,
            "Connected to %s",
            NODE_WIFI_SSID
        );

        ESP_LOGI(
            TAG,
            "Node IP: " IPSTR,
            IP2STR(&event->ip_info.ip)
        );

        xEventGroupSetBits(
            wifi_events,
            WIFI_CONNECTED_BIT
        );
    }
}


/* Initialize station-mode networking. */
esp_err_t NodeWiFi_Init(void)
{
    if (wifi_events != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t result = nvs_flash_init();

    if (result == ESP_ERR_NVS_NO_FREE_PAGES ||
        result == ESP_ERR_NVS_NEW_VERSION_FOUND) {

        ESP_ERROR_CHECK(nvs_flash_erase());

        result = nvs_flash_init();
    }

    ESP_ERROR_CHECK(result);

    wifi_events = xEventGroupCreate();

    if (wifi_events == NULL) {
        return ESP_ERR_NO_MEM;
    }

    ESP_ERROR_CHECK(esp_netif_init());

    ESP_ERROR_CHECK(
        esp_event_loop_create_default()
    );

    esp_netif_t *station =
        esp_netif_create_default_wifi_sta();

    if (station == NULL) {
        return ESP_FAIL;
    }

    wifi_init_config_t init_config =
        WIFI_INIT_CONFIG_DEFAULT();

    ESP_ERROR_CHECK(
        esp_wifi_init(&init_config)
    );

    ESP_ERROR_CHECK(
        esp_wifi_set_storage(WIFI_STORAGE_RAM)
    );

    BaseType_t task_result = xTaskCreate(
        reconnect_task,
        "wifi_reconnect",
        4096,
        NULL,
        5,
        &reconnect_task_handle
    );

    if (task_result != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    ESP_ERROR_CHECK(
        esp_event_handler_register(
            WIFI_EVENT,
            ESP_EVENT_ANY_ID,
            wifi_event_handler,
            NULL
        )
    );

    ESP_ERROR_CHECK(
        esp_event_handler_register(
            IP_EVENT,
            ESP_EVENT_ANY_ID,
            wifi_event_handler,
            NULL
        )
    );

    wifi_config_t wifi_config = {0};

    memcpy(
        wifi_config.sta.ssid,
        NODE_WIFI_SSID,
        sizeof(NODE_WIFI_SSID)
    );

    memcpy(
        wifi_config.sta.password,
        NODE_WIFI_PASSWORD,
        sizeof(NODE_WIFI_PASSWORD)
    );

    wifi_config.sta.threshold.authmode =
        WIFI_AUTH_WPA2_PSK;

    ESP_ERROR_CHECK(
        esp_wifi_set_mode(WIFI_MODE_STA)
    );

    ESP_ERROR_CHECK(
        esp_wifi_set_config(
            WIFI_IF_STA,
            &wifi_config
        )
    );

    ESP_ERROR_CHECK(
        esp_wifi_start()
    );

    ESP_ERROR_CHECK(
        esp_wifi_set_ps(WIFI_PS_NONE)
    );

    ESP_LOGI(
        TAG,
        "Wi-Fi initialized for %s",
        DEVICE_NAME
    );

    return ESP_OK;
}


bool NodeWiFi_IsConnected(void)
{
    if (wifi_events == NULL) {
        return false;
    }

    return (
        xEventGroupGetBits(wifi_events) &
        WIFI_CONNECTED_BIT
    ) != 0;
}


bool NodeWiFi_WaitConnected(uint32_t timeout_ms)
{
    if (wifi_events == NULL) {
        return false;
    }

    TickType_t timeout =
        timeout_ms == UINT32_MAX
        ? portMAX_DELAY
        : pdMS_TO_TICKS(timeout_ms);

    EventBits_t bits = xEventGroupWaitBits(
        wifi_events,
        WIFI_CONNECTED_BIT,
        pdFALSE,
        pdTRUE,
        timeout
    );

    return (bits & WIFI_CONNECTED_BIT) != 0;
}
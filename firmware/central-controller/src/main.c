
#include <stdint.h>
#include <string.h>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

#include "Device_Manager.h"
#include "HTTP_Server.h"
#include "Node_Discovery.h"
#include "Soil_Device.h"

#define WIFI_AP_SSID        "SmartHomeSystem"
#define WIFI_AP_PASSWORD    "SmartHome2026"
#define WIFI_AP_CHANNEL     6
#define WIFI_AP_MAX_CONN    8

static const char *TAG = "Central_Controller";

/* Initialize non-volatile storage. */
static esp_err_t initialize_nvs(void)
{
    esp_err_t result = nvs_flash_init();

    if (result == ESP_ERR_NVS_NO_FREE_PAGES ||
        result == ESP_ERR_NVS_NEW_VERSION_FOUND) {

        result = nvs_flash_erase();

        if (result != ESP_OK) {
            return result;
        }

        result = nvs_flash_init();
    }

    return result;
}

/* Report devices joining or leaving the access point. */
static void wifi_event_handler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data)
{
    (void)arg;

    if (event_base != WIFI_EVENT) {
        return;
    }

    if (event_id == WIFI_EVENT_AP_STACONNECTED) {

        wifi_event_ap_staconnected_t *event =
            (wifi_event_ap_staconnected_t *)event_data;

        ESP_LOGI(
            TAG,
            "Wi-Fi client connected, AID=%d",
            (int)event->aid
        );

    } else if (event_id == WIFI_EVENT_AP_STADISCONNECTED) {

        wifi_event_ap_stadisconnected_t *event =
            (wifi_event_ap_stadisconnected_t *)event_data;

        ESP_LOGI(
            TAG,
            "Wi-Fi client disconnected, AID=%d",
            (int)event->aid
        );
    }
}

/* Start the ESP32-S3 as a standalone Wi-Fi access point. */
static esp_err_t initialize_network(void)
{
    esp_err_t result;

    result = esp_netif_init();

    if (result != ESP_OK) {
        return result;
    }

    result = esp_event_loop_create_default();

    if (result != ESP_OK) {
        return result;
    }

    esp_netif_t *ap_netif =
        esp_netif_create_default_wifi_ap();

    if (ap_netif == NULL) {
        return ESP_FAIL;
    }

    wifi_init_config_t init_config =
        WIFI_INIT_CONFIG_DEFAULT();

    result = esp_wifi_init(&init_config);

    if (result != ESP_OK) {
        return result;
    }

    result = esp_event_handler_register(
        WIFI_EVENT,
        ESP_EVENT_ANY_ID,
        wifi_event_handler,
        NULL
    );

    if (result != ESP_OK) {
        return result;
    }

    wifi_config_t wifi_config = {
        .ap = {
            .ssid = WIFI_AP_SSID,
            .ssid_len = sizeof(WIFI_AP_SSID) - 1,
            .password = WIFI_AP_PASSWORD,
            .channel = WIFI_AP_CHANNEL,
            .max_connection = WIFI_AP_MAX_CONN,
            .authmode = WIFI_AUTH_WPA2_PSK,
            .ssid_hidden = 0,
        },
    };

    result = esp_wifi_set_storage(WIFI_STORAGE_RAM);

    if (result != ESP_OK) {
        return result;
    }

    result = esp_wifi_set_mode(WIFI_MODE_AP);

    if (result != ESP_OK) {
        return result;
    }

    result = esp_wifi_set_config(
        WIFI_IF_AP,
        &wifi_config
    );

    if (result != ESP_OK) {
        return result;
    }

    result = esp_wifi_start();

    if (result != ESP_OK) {
        return result;
    }

    esp_netif_ip_info_t ip_info;

    result = esp_netif_get_ip_info(
        ap_netif,
        &ip_info
    );

    if (result != ESP_OK) {
        return result;
    }

    ESP_LOGI(TAG, "Wi-Fi access point started");
    ESP_LOGI(TAG, "SSID: %s", WIFI_AP_SSID);

    ESP_LOGI(
        TAG,
        "Dashboard: http://" IPSTR,
        IP2STR(&ip_info.ip)
    );

    return ESP_OK;
}

/* Main entry point for the integrated smart home system. */
void app_main(void)
{
    ESP_LOGI(TAG, "================================");

    ESP_LOGI(TAG, "Smart Home System");

    ESP_LOGI(TAG, "Distributed Central Controller");

    ESP_LOGI(TAG, "Four ESP32-S3 Architecture");

    ESP_LOGI(TAG, "Standalone Wi-Fi Access Point");

    ESP_LOGI(TAG, "================================");


    /* Initialize persistent storage. */

    ESP_ERROR_CHECK(
        initialize_nvs()
    );


    /* Start the central Wi-Fi access point. */

    ESP_ERROR_CHECK(
        initialize_network()
    );


    /* Start UDP node discovery. */

    ESP_ERROR_CHECK(
        NodeDiscovery_Init()
    );


    /* Initialize local soil ADC; keep the controller running on failure. */
    esp_err_t soil_result = SoilDevice_Init();
    if (soil_result != ESP_OK) {
        ESP_LOGW(TAG, "Local soil initialization failed: %s", esp_err_to_name(soil_result));
    }

    /* Start remote device polling. */

    ESP_ERROR_CHECK(
        DeviceManager_Init()
    );


    /* Start the browser-facing HTTP server. */

    ESP_ERROR_CHECK(
        HTTPServer_Start()
    );


    ESP_LOGI(
        TAG,
        "Distributed Smart Home Controller started"
    );

    ESP_LOGI(
        TAG,
        "Connect to Wi-Fi: %s",
        WIFI_AP_SSID
    );

    ESP_LOGI(
        TAG,
        "Dashboard: http://192.168.4.1"
    );

    ESP_LOGI(
        TAG,
        "Waiting for remote device nodes"
    );

    ESP_LOGI(TAG, "Expected nodes:");

    ESP_LOGI(TAG, "Node 1: Smart Light");

    ESP_LOGI(TAG, "Node 2: Smart Outlet + PZEM");

    ESP_LOGI(TAG, "Node 3: Humidifier 1");

    ESP_LOGI(TAG, "Local Soil Moisture: GPIO4 (ADC1 channel 3)");

    ESP_LOGI(TAG, "Available HTTP endpoints:");

    ESP_LOGI(TAG, "GET  /");

    ESP_LOGI(TAG, "GET  /ping");

    ESP_LOGI(TAG, "GET  /status");

    ESP_LOGI(TAG, "POST /control");
}

#include "Device_Manager.h"
#include "Node_Client.h"
#include "Node_Discovery.h"

#include "../../shared/include/nodeProtocol.h"

#include "esp_log.h"
#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "cJSON.h"

#include <stdio.h>
#include <string.h>
#include <math.h>
#include <float.h>


#define STATUS_RESPONSE_SIZE 1024

#define POLL_INTERVAL_MS 1000

#define STATUS_TIMEOUT_US 10000000LL


static const char *TAG = "Device_Manager";

static SemaphoreHandle_t cache_mutex = NULL;

static SemaphoreHandle_t request_mutex = NULL;

static TaskHandle_t poll_task_handle = NULL;


/* =========================================================
 * Cached device states
 * ========================================================= */

static LightStatus light_cache = {
    .available = false,
    .state = LIGHT_ERROR,
    .motion = false,
    .sensor_error = true
};

static OutletStatus outlet_cache = {0};

static HumidifierStatus humidifier_cache = {0};

static SoilStatus soil_cache = {
    .valid = false,
    .raw = -1,
    .calibrated = false,
    .percent = 0.0f
};

static int64_t light_updated_us = 0;

static int64_t outlet_updated_us = 0;

static int64_t humidifier_updated_us = 0;

static int64_t soil_updated_us = 0;


/* =========================================================
 * JSON helpers
 * ========================================================= */

static bool json_bool(
    const cJSON *root,
    const char *key)
{
    return cJSON_IsTrue(
        cJSON_GetObjectItemCaseSensitive(
            root,
            key
        )
    );
}


static bool json_number(
    const cJSON *root,
    const char *key,
    double *value)
{
    const cJSON *item =
        cJSON_GetObjectItemCaseSensitive(
            root,
            key
        );

    if (!cJSON_IsNumber(item)) {
        return false;
    }

    if (!isfinite(item->valuedouble)) {
        return false;
    }

    *value = item->valuedouble;

    return true;
}


static bool json_float(
    const cJSON *root,
    const char *key,
    float *value)
{
    double number;

    if (!json_number(root, key, &number)) {
        return false;
    }

    if (number > FLT_MAX ||
        number < -FLT_MAX) {

        return false;
    }

    *value = (float)number;

    return true;
}


static bool status_is_fresh(
    int64_t updated_us)
{
    if (updated_us == 0) {
        return false;
    }

    return
        esp_timer_get_time() - updated_us
        <= STATUS_TIMEOUT_US;
}


/* =========================================================
 * Read and validate remote JSON status
 * ========================================================= */

static cJSON *read_node_status(
    uint8_t node_id)
{
    char response[STATUS_RESPONSE_SIZE];

    esp_err_t result =
        NodeClient_GetStatus(
            node_id,
            response,
            sizeof(response)
        );

    if (result != ESP_OK) {
        return NULL;
    }

    cJSON *root =
        cJSON_Parse(response);

    if (!cJSON_IsObject(root)) {

        cJSON_Delete(root);

        ESP_LOGW(
            TAG,
            "Invalid JSON from node %u",
            (unsigned)node_id
        );

        return NULL;
    }

    double received_id;

    if (!json_number(
            root,
            "node_id",
            &received_id) ||
        received_id != node_id) {

        ESP_LOGW(
            TAG,
            "Node identity mismatch: expected %u",
            (unsigned)node_id
        );

        cJSON_Delete(root);

        return NULL;
    }

    return root;
}


/* =========================================================
 * Poll Smart Light
 * ========================================================= */

static void poll_light(void)
{
    LightStatus status = {
        .available = false,
        .state = LIGHT_ERROR,
        .motion = false,
        .sensor_error = true
    };

    cJSON *root =
        read_node_status(NODE_ID_LIGHT);

    if (root != NULL) {

        double state;

        if (json_bool(root, "available") &&
            json_number(root, "state", &state) &&
            state >= LIGHT_AUTO_OFF &&
            state <= LIGHT_ERROR &&
            floor(state) == state) {

            status.available = true;

            status.state =
                (LightState)state;

            status.motion =
                json_bool(root, "motion");

            status.sensor_error =
                json_bool(root, "sensor_error");
        }

        cJSON_Delete(root);
    }

    xSemaphoreTake(
        cache_mutex,
        portMAX_DELAY
    );

    light_cache = status;

    light_updated_us =
        esp_timer_get_time();

    xSemaphoreGive(cache_mutex);
}


/* =========================================================
 * Poll Smart Outlet + PZEM
 * ========================================================= */

static void poll_outlet(void)
{
    OutletStatus status = {0};

    cJSON *root =
        read_node_status(NODE_ID_OUTLET);

    if (root != NULL) {

        double remaining;

        if (json_bool(root, "available") &&
            json_number(
                root,
                "remaining_seconds",
                &remaining
            ) &&
            remaining >= 0 &&
            remaining <= 3600 &&
            floor(remaining) == remaining) {

            status.available = true;

            status.on =
                json_bool(root, "on");

            status.remaining_seconds =
                (uint32_t)remaining;
        }

        if (json_bool(root, "power_valid")) {

            PowerSensorStatus power = {0};

            bool valid =
                json_float(
                    root,
                    "voltage",
                    &power.voltage
                ) &&
                json_float(
                    root,
                    "current",
                    &power.current
                ) &&
                json_float(
                    root,
                    "watts",
                    &power.watts
                ) &&
                json_float(
                    root,
                    "energy_kwh",
                    &power.energy_kwh
                ) &&
                json_float(
                    root,
                    "frequency",
                    &power.frequency
                ) &&
                json_float(
                    root,
                    "power_factor",
                    &power.power_factor
                );

            if (valid) {

                power.valid = true;

                power.alarm =
                    json_bool(root, "alarm");

                status.power = power;
            }
        }

        cJSON_Delete(root);
    }

    xSemaphoreTake(
        cache_mutex,
        portMAX_DELAY
    );

    outlet_cache = status;

    outlet_updated_us =
        esp_timer_get_time();

    xSemaphoreGive(cache_mutex);
}


/* =========================================================
 * Poll Humidifier 1
 * ========================================================= */

static void poll_humidifier(void)
{
    HumidifierStatus status = {0};

    cJSON *root =
        read_node_status(
            NODE_ID_HUMIDIFIER_1
        );

    if (root != NULL) {

        status.available =
            json_bool(root, "available");

        status.busy =
            json_bool(root, "busy");
        
    /* Report commanded GPIO output, not measured mist. */

    const cJSON *mist =
        cJSON_GetObjectItemCaseSensitive(root, "mist_on");

    status.mist_state_known =
        status.available &&
        json_bool(root, "mist_state_known") &&
        cJSON_IsBool(mist);

    status.mist_on =
        status.mist_state_known &&
        cJSON_IsTrue(mist);


        cJSON_Delete(root);
    }

    xSemaphoreTake(
        cache_mutex,
        portMAX_DELAY
    );

    humidifier_cache = status;

    humidifier_updated_us =
        esp_timer_get_time();

    xSemaphoreGive(cache_mutex);
}


/* =========================================================
 * Poll Soil Moisture
 * ========================================================= */

static void poll_soil(void)
{
    SoilStatus status = {
        .valid = false,
        .raw = -1,
        .calibrated = false,
        .percent = 0.0f
    };

    cJSON *root =
        read_node_status(NODE_ID_SOIL);

    if (root != NULL) {

        double raw;

        float percent;

        if (json_bool(root, "available") &&
            json_bool(root, "valid") &&
            json_number(root, "raw", &raw) &&
            raw >= 0 &&
            raw <= 4095 &&
            floor(raw) == raw) {

            status.valid = true;

            status.raw = (int)raw;

            if (json_bool(root, "calibrated") &&
                json_float(
                    root,
                    "percent",
                    &percent
                ) &&
                percent >= 0.0f &&
                percent <= 100.0f) {

                status.calibrated = true;

                status.percent = percent;
            }
        }

        cJSON_Delete(root);
    }

    xSemaphoreTake(
        cache_mutex,
        portMAX_DELAY
    );

    soil_cache = status;

    soil_updated_us =
        esp_timer_get_time();

    xSemaphoreGive(cache_mutex);
}


/* =========================================================
 * Poll a single device
 * ========================================================= */

static void poll_node(uint8_t node_id)
{
    switch (node_id) {

        case NODE_ID_LIGHT:

            poll_light();

            break;

        case NODE_ID_OUTLET:

            poll_outlet();

            break;

        case NODE_ID_HUMIDIFIER_1:

            poll_humidifier();

            break;

        case NODE_ID_SOIL:

            poll_soil();

            break;

        default:

            break;
    }
}


/* =========================================================
 * Background polling task
 * ========================================================= */

static void device_poll_task(void *arg)
{
    (void)arg;

    const uint8_t node_ids[] = {

        NODE_ID_LIGHT,

        NODE_ID_OUTLET,

        NODE_ID_HUMIDIFIER_1,

        NODE_ID_SOIL
    };

    const size_t node_count =
        sizeof(node_ids) /
        sizeof(node_ids[0]);

    ESP_LOGI(
        TAG,
        "Remote device polling started"
    );

    while (true) {

        for (size_t i = 0;
             i < node_count;
             i++) {

            if (xSemaphoreTake(
                    request_mutex,
                    pdMS_TO_TICKS(100)
                ) == pdTRUE) {

                poll_node(node_ids[i]);

                xSemaphoreGive(
                    request_mutex
                );
            }

            vTaskDelay(
                pdMS_TO_TICKS(20)
            );
        }

        ulTaskNotifyTake(
            pdTRUE,
            pdMS_TO_TICKS(
                POLL_INTERVAL_MS
            )
        );
    }
}


/* =========================================================
 * Initialize remote device manager
 * ========================================================= */

esp_err_t DeviceManager_Init(void)
{
    if (cache_mutex != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    cache_mutex =
        xSemaphoreCreateMutex();

    if (cache_mutex == NULL) {
        return ESP_ERR_NO_MEM;
    }

    request_mutex =
        xSemaphoreCreateMutex();

    if (request_mutex == NULL) {

        vSemaphoreDelete(cache_mutex);

        cache_mutex = NULL;

        return ESP_ERR_NO_MEM;
    }

    BaseType_t result =
        xTaskCreate(
            device_poll_task,
            "device_poll",
            8192,
            NULL,
            5,
            &poll_task_handle
        );

    if (result != pdPASS) {

        vSemaphoreDelete(request_mutex);

        vSemaphoreDelete(cache_mutex);

        request_mutex = NULL;

        cache_mutex = NULL;

        poll_task_handle = NULL;

        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(
        TAG,
        "Remote Device Manager initialized"
    );

    return ESP_OK;
}


/* =========================================================
 * Send a remote control command
 * ========================================================= */

static esp_err_t send_control(
    uint8_t node_id,
    const char *action,
    const char *value)
{
    if (request_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(
            request_mutex,
            pdMS_TO_TICKS(1500)
        ) != pdTRUE) {

        return ESP_ERR_TIMEOUT;
    }

    esp_err_t result =
        NodeClient_Control(
            node_id,
            action,
            value
        );

    xSemaphoreGive(request_mutex);

    /*
     * Request a new polling cycle after a command.
     * Do not automatically resend control commands.
     */

    if (poll_task_handle != NULL) {

        xTaskNotifyGive(
            poll_task_handle
        );
    }

    return result;
}


/* =========================================================
 * Smart Light control
 * ========================================================= */

esp_err_t DeviceManager_SetLightMode(
    LightMode mode)
{
    const char *value;

    switch (mode) {

        case LIGHT_MODE_AUTO:

            value = "auto";

            break;

        case LIGHT_MODE_ON:

            value = "on";

            break;

        case LIGHT_MODE_OFF:

            value = "off";

            break;

        default:

            return ESP_ERR_INVALID_ARG;
    }

    return send_control(
        NODE_ID_LIGHT,
        "mode",
        value
    );
}


LightStatus DeviceManager_GetLightStatus(void)
{
    LightStatus status = {
        .available = false,
        .state = LIGHT_ERROR,
        .sensor_error = true
    };

    if (cache_mutex == NULL) {
        return status;
    }

    xSemaphoreTake(
        cache_mutex,
        portMAX_DELAY
    );

    if (status_is_fresh(
            light_updated_us)) {

        status = light_cache;
    }

    xSemaphoreGive(cache_mutex);

    if (!NodeDiscovery_IsOnline(
            NODE_ID_LIGHT)) {

        status = (LightStatus){
            .available = false,
            .state = LIGHT_ERROR,
            .sensor_error = true
        };
    }

    return status;
}


/* =========================================================
 * Smart Outlet control
 * ========================================================= */

esp_err_t DeviceManager_SetOutlet(bool on)
{
    return send_control(
        NODE_ID_OUTLET,
        "power",
        on ? "on" : "off"
    );
}


esp_err_t DeviceManager_SetOutletTimer(
    uint32_t seconds)
{
    if (seconds == 0 ||
        seconds > 3600) {

        return ESP_ERR_INVALID_ARG;
    }

    char value[16];

    snprintf(
        value,
        sizeof(value),
        "%lu",
        (unsigned long)seconds
    );

    return send_control(
        NODE_ID_OUTLET,
        "timer",
        value
    );
}


esp_err_t DeviceManager_CancelOutletTimer(void)
{
    return send_control(
        NODE_ID_OUTLET,
        "cancel_timer",
        NULL
    );
}


OutletStatus DeviceManager_GetOutletStatus(void)
{
    OutletStatus status = {0};

    if (cache_mutex == NULL) {
        return status;
    }

    xSemaphoreTake(
        cache_mutex,
        portMAX_DELAY
    );

    if (status_is_fresh(
            outlet_updated_us)) {

        status = outlet_cache;
    }

    xSemaphoreGive(cache_mutex);

    if (!NodeDiscovery_IsOnline(
            NODE_ID_OUTLET)) {

        status = (OutletStatus){0};
    }

    return status;
}


/* =========================================================
 * Humidifier control
 * ========================================================= */

esp_err_t DeviceManager_ToggleHumidifier(
    uint8_t id)
{
    if (id == HUMIDIFIER_2) {

        /*
         * Humidifier 2 is not deployed
         * in the final five-board system.
         */

        return ESP_ERR_INVALID_STATE;
    }

    if (id != HUMIDIFIER_1) {

        return ESP_ERR_INVALID_ARG;
    }

    return send_control(
        NODE_ID_HUMIDIFIER_1,
        "toggle_mist",
        NULL
    );
}

esp_err_t DeviceManager_SetHumidifier(
    uint8_t id,
    bool on
)
{
    if (id != HUMIDIFIER_1) {
        return ESP_ERR_INVALID_ARG;
    }

    return send_control(
        NODE_ID_HUMIDIFIER_1,
        "water",
        on ? "on" : "off"
    );
}

HumidifierStatus DeviceManager_GetHumidifierStatus(
    uint8_t id)
{
    HumidifierStatus status = {0};

    if (id != HUMIDIFIER_1 ||
        cache_mutex == NULL) {

        return status;
    }

    xSemaphoreTake(
        cache_mutex,
        portMAX_DELAY
    );

    if (status_is_fresh(
            humidifier_updated_us)) {

        status = humidifier_cache;
    }

    xSemaphoreGive(cache_mutex);

    if (!NodeDiscovery_IsOnline(
            NODE_ID_HUMIDIFIER_1)) {

        status = (HumidifierStatus){0};
    }

    return status;
}


/* =========================================================
 * Soil Moisture status
 * ========================================================= */

SoilStatus DeviceManager_GetSoilStatus(void)
{
    SoilStatus status = {
        .valid = false,
        .raw = -1,
        .calibrated = false,
        .percent = 0.0f
    };

    if (cache_mutex == NULL) {
        return status;
    }

    xSemaphoreTake(
        cache_mutex,
        portMAX_DELAY
    );

    if (status_is_fresh(
            soil_updated_us)) {

        status = soil_cache;
    }

    xSemaphoreGive(cache_mutex);

    if (!NodeDiscovery_IsOnline(
            NODE_ID_SOIL)) {

        status = (SoilStatus){
            .valid = false,
            .raw = -1,
            .calibrated = false,
            .percent = 0.0f
        };
    }

    return status;
}
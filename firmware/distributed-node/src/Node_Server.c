#include "Node_Server.h"
#include "Node_Config.h"

#include "esp_http_server.h"
#include "esp_log.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include <math.h>

/* Device-specific drivers */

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


static const char *TAG = "Node_Server";

static httpd_handle_t server = NULL;


/* Soil moisture calibration */

#define SOIL_AIR_RAW 2661
#define SOIL_WATER_RAW 2415


/* Format power measurement */

#if DEVICE_NODE_ID == NODE_ID_OUTLET

static void format_measurement(
    char *buffer,
    size_t size,
    bool valid,
    float value)
{
    if (valid && isfinite(value)) {

        snprintf(
            buffer,
            size,
            "%.3f",
            (double)value
        );

    } else {

        snprintf(
            buffer,
            size,
            "null"
        );
    }
}

#endif


/* Convert soil ADC reading to relative percentage */

#if DEVICE_NODE_ID == NODE_ID_SOIL

static float calculate_soil_percent(int raw)
{
    float percent =
        100.0f *
        (SOIL_AIR_RAW - raw) /
        (SOIL_AIR_RAW - SOIL_WATER_RAW);

    if (percent < 0.0f) {
        percent = 0.0f;
    }

    if (percent > 100.0f) {
        percent = 100.0f;
    }

    return percent;
}

#endif


/* =========================================================
 * GET /ping
 * ========================================================= */

static esp_err_t handle_ping(httpd_req_t *req)
{
    char body[160];

    snprintf(
        body,
        sizeof(body),
        "{\"online\":true,"
        "\"node_id\":%u,"
        "\"profile\":%u}",
        (unsigned)DEVICE_NODE_ID,
        (unsigned)DEVICE_PROFILE
    );

    httpd_resp_set_type(
        req,
        "application/json"
    );

    httpd_resp_set_hdr(
        req,
        "Cache-Control",
        "no-store"
    );

    return httpd_resp_sendstr(req, body);
}


/* =========================================================
 * GET /status
 * ========================================================= */

static esp_err_t handle_status(httpd_req_t *req)
{
    char body[768];


/* Smart Light */

#if DEVICE_NODE_ID == NODE_ID_LIGHT

    uint8_t state =
        LightDevice_GetState();

    bool motion =
        LightDevice_GetMotion();

    snprintf(
        body,
        sizeof(body),
        "{\"node_id\":%u,"
        "\"available\":true,"
        "\"state\":%u,"
        "\"motion\":%s,"
        "\"sensor_error\":%s}",
        (unsigned)DEVICE_NODE_ID,
        (unsigned)state,
        motion ? "true" : "false",
        state == NODE_STATE_ERROR
            ? "true" : "false"
    );


/* Smart Outlet + PZEM */

#elif DEVICE_NODE_ID == NODE_ID_OUTLET

    bool on = false;

    uint32_t remaining_seconds = 0;

    esp_err_t result =
        OutletDevice_GetStatus(
            &on,
            &remaining_seconds
        );

    PowerSensorStatus power =
        PowerSensor_GetStatus();

    char voltage[24];
    char current[24];
    char watts[24];
    char energy[24];
    char frequency[24];
    char power_factor[24];

    format_measurement(
        voltage,
        sizeof(voltage),
        power.valid,
        power.voltage
    );

    format_measurement(
        current,
        sizeof(current),
        power.valid,
        power.current
    );

    format_measurement(
        watts,
        sizeof(watts),
        power.valid,
        power.watts
    );

    format_measurement(
        energy,
        sizeof(energy),
        power.valid,
        power.energy_kwh
    );

    format_measurement(
        frequency,
        sizeof(frequency),
        power.valid,
        power.frequency
    );

    format_measurement(
        power_factor,
        sizeof(power_factor),
        power.valid,
        power.power_factor
    );

    snprintf(
        body,
        sizeof(body),
        "{\"node_id\":%u,"
        "\"available\":%s,"
        "\"on\":%s,"
        "\"remaining_seconds\":%lu,"
        "\"power_valid\":%s,"
        "\"voltage\":%s,"
        "\"current\":%s,"
        "\"watts\":%s,"
        "\"energy_kwh\":%s,"
        "\"frequency\":%s,"
        "\"power_factor\":%s,"
        "\"alarm\":%s}",
        (unsigned)DEVICE_NODE_ID,
        result == ESP_OK ? "true" : "false",
        on ? "true" : "false",
        (unsigned long)remaining_seconds,
        power.valid ? "true" : "false",
        voltage,
        current,
        watts,
        energy,
        frequency,
        power_factor,
        power.valid
            ? (power.alarm ? "true" : "false")
            : "null"
    );


/* Humidifier 1 */

#elif DEVICE_NODE_ID == NODE_ID_HUMIDIFIER_1

    bool available =
        HumidifierDevice_IsAvailable(HUMIDIFIER_1);

    bool busy =
        HumidifierDevice_IsBusy(HUMIDIFIER_1);

    bool known =
    HumidifierDevice_IsStateKnown(HUMIDIFIER_1);

    bool on =
        HumidifierDevice_GetState(HUMIDIFIER_1);

    snprintf(
        body,
        sizeof(body),
        "{\"node_id\":%u,"
        "\"available\":%s,"
        "\"busy\":%s,"
        "\"mist_state_known\":%s,"
        "\"mist_on\":%s,"
        "\"water\":%s}",
        (unsigned)DEVICE_NODE_ID,
        available ? "true" : "false",
        busy ? "true" : "false",
        known ? "true" : "false",
        known ? (on ? "true" : "false") : "null",
        known ? (on ? "true" : "false") : "null"
    );


/* Soil Moisture */

#elif DEVICE_NODE_ID == NODE_ID_SOIL

    int raw = SoilDevice_GetRaw();

    bool valid =
        raw >= 0 && raw <= 4095;

    char percent[24];

    if (valid) {

        snprintf(
            percent,
            sizeof(percent),
            "%.1f",
            (double)calculate_soil_percent(raw)
        );

    } else {

        snprintf(
            percent,
            sizeof(percent),
            "null"
        );
    }

    snprintf(
        body,
        sizeof(body),
        "{\"node_id\":%u,"
        "\"available\":true,"
        "\"valid\":%s,"
        "\"raw\":%d,"
        "\"calibrated\":%s,"
        "\"percent\":%s}",
        (unsigned)DEVICE_NODE_ID,
        valid ? "true" : "false",
        valid ? raw : -1,
        valid ? "true" : "false",
        percent
    );


/* Unsupported device */

#else

    snprintf(
        body,
        sizeof(body),
        "{\"node_id\":%u,"
        "\"available\":false}",
        (unsigned)DEVICE_NODE_ID
    );

#endif

    httpd_resp_set_type(
        req,
        "application/json"
    );

    httpd_resp_set_hdr(
        req,
        "Cache-Control",
        "no-store"
    );

    return httpd_resp_sendstr(req, body);
}


/* =========================================================
 * POST /control
 * ========================================================= */

static esp_err_t handle_control(httpd_req_t *req)
{
    char body[128];

    if (req->content_len == 0 ||
        req->content_len >= sizeof(body)) {

        return httpd_resp_send_err(
            req,
            HTTPD_400_BAD_REQUEST,
            "Invalid request body"
        );
    }

    size_t received = 0;

    while (received < req->content_len) {

        int result = httpd_req_recv(
            req,
            body + received,
            req->content_len - received
        );

        if (result == HTTPD_SOCK_ERR_TIMEOUT) {

            return httpd_resp_send_err(
                req,
                HTTPD_408_REQ_TIMEOUT,
                "Request timeout"
            );
        }

        if (result <= 0) {
            return ESP_FAIL;
        }

        received += result;
    }

    body[received] = '\0';

    char action[24] = {0};
    char value[24] = {0};

    if (httpd_query_key_value(
            body,
            "action",
            action,
            sizeof(action)) != ESP_OK) {

        return httpd_resp_send_err(
            req,
            HTTPD_400_BAD_REQUEST,
            "Missing action"
        );
    }

    esp_err_t value_result =
        httpd_query_key_value(
            body,
            "value",
            value,
            sizeof(value)
        );

    esp_err_t control_result =
        ESP_ERR_NOT_SUPPORTED;


/* =========================================================
 * Smart Light control
 * ========================================================= */

#if DEVICE_NODE_ID == NODE_ID_LIGHT

    if (strcmp(action, "mode") != 0 ||
        value_result != ESP_OK) {

        return httpd_resp_send_err(
            req,
            HTTPD_400_BAD_REQUEST,
            "Invalid light action"
        );
    }

    uint8_t command;

    if (strcmp(value, "on") == 0) {

        command = CMD_ON;

    } else if (strcmp(value, "off") == 0) {

        command = CMD_OFF;

    } else if (strcmp(value, "auto") == 0) {

        command = CMD_AUTO;

    } else {

        return httpd_resp_send_err(
            req,
            HTTPD_400_BAD_REQUEST,
            "Invalid light mode"
        );
    }

    uint8_t result =
        LightDevice_SetCommand(command);

    control_result =
        result == RESULT_OK
        ? ESP_OK
        : ESP_FAIL;


/* =========================================================
 * Smart Outlet control
 * ========================================================= */

#elif DEVICE_NODE_ID == NODE_ID_OUTLET

    if (strcmp(action, "power") == 0) {

        if (value_result != ESP_OK) {

            return httpd_resp_send_err(
                req,
                HTTPD_400_BAD_REQUEST,
                "Missing power value"
            );
        }

        if (strcmp(value, "on") == 0) {

            control_result =
                OutletDevice_SetPower(true);

        } else if (strcmp(value, "off") == 0) {

            control_result =
                OutletDevice_SetPower(false);

        } else {

            return httpd_resp_send_err(
                req,
                HTTPD_400_BAD_REQUEST,
                "Invalid power value"
            );
        }

    } else if (strcmp(action, "timer") == 0) {

        if (value_result != ESP_OK ||
            value[0] < '0' ||
            value[0] > '9') {

            return httpd_resp_send_err(
                req,
                HTTPD_400_BAD_REQUEST,
                "Invalid timer value"
            );
        }

        char *end = NULL;

        errno = 0;

        unsigned long seconds =
            strtoul(value, &end, 10);

        if (errno != 0 ||
            end == value ||
            *end != '\0' ||
            seconds == 0 ||
            seconds > 3600) {

            return httpd_resp_send_err(
                req,
                HTTPD_400_BAD_REQUEST,
                "Timer must be 1 to 3600 seconds"
            );
        }

        control_result =
            OutletDevice_SetTimer(
                (uint32_t)seconds
            );

    } else if (
        strcmp(action, "cancel_timer") == 0) {

        control_result =
            OutletDevice_CancelTimer();

    } else {

        return httpd_resp_send_err(
            req,
            HTTPD_400_BAD_REQUEST,
            "Unsupported outlet action"
        );
    }


/* =========================================================
 * Humidifier 1 control
 * ========================================================= */

#elif DEVICE_NODE_ID == NODE_ID_HUMIDIFIER_1

    if (strcmp(action, "water") == 0) {

        if (value_result != ESP_OK) {

            return httpd_resp_send_err(
                req,
                HTTPD_400_BAD_REQUEST,
                "Missing humidifier value"
            );
        }

        if (strcmp(value, "on") == 0) {

            control_result =
                HumidifierDevice_SetState(
                    HUMIDIFIER_1,
                    true
                );

        } else if (strcmp(value, "off") == 0) {

            control_result =
                HumidifierDevice_SetState(
                    HUMIDIFIER_1,
                    false
                );

        } else {

            return httpd_resp_send_err(
                req,
                HTTPD_400_BAD_REQUEST,
                "Invalid humidifier value"
            );
        }

    } else if (strcmp(action, "toggle_mist") == 0) {

        control_result =
            HumidifierDevice_Toggle(HUMIDIFIER_1);

    } else {

        return httpd_resp_send_err(
            req,
            HTTPD_400_BAD_REQUEST,
            "Unsupported humidifier action"
        );
    }


/* =========================================================
 * Soil Moisture: read-only device
 * ========================================================= */

#elif DEVICE_NODE_ID == NODE_ID_SOIL

    (void)value_result;

    httpd_resp_set_status(
        req,
        "405 Method Not Allowed"
    );

    httpd_resp_set_hdr(
        req,
        "Allow",
        "GET"
    );

    httpd_resp_set_type(
        req,
        "application/json"
    );

    return httpd_resp_sendstr(
        req,
        "{\"success\":false,"
        "\"error\":\"Soil sensor is read-only\"}"
    );


/* Unsupported device */

#else

    (void)value_result;

    httpd_resp_set_status(
        req,
        "503 Service Unavailable"
    );

    httpd_resp_set_type(
        req,
        "application/json"
    );

    return httpd_resp_sendstr(
        req,
        "{\"success\":false,"
        "\"error\":\"Device not initialized\"}"
    );

#endif


/* =========================================================
 * Handle control result
 * ========================================================= */

    if (control_result != ESP_OK) {

        ESP_LOGW(
            TAG,
            "Control failed: %s",
            esp_err_to_name(control_result)
        );

        if (control_result == ESP_ERR_INVALID_ARG) {

            return httpd_resp_send_err(
                req,
                HTTPD_400_BAD_REQUEST,
                "Invalid control argument"
            );
        }

        if (control_result == ESP_ERR_INVALID_STATE) {

            httpd_resp_set_status(
                req,
                "409 Conflict"
            );

            httpd_resp_set_type(
                req,
                "application/json"
            );

            return httpd_resp_sendstr(
                req,
                "{\"success\":false,"
                "\"error\":\"Device unavailable or busy\"}"
            );
        }

        return httpd_resp_send_err(
            req,
            HTTPD_500_INTERNAL_SERVER_ERROR,
            "Device control failed"
        );
    }

    ESP_LOGI(
        TAG,
        "Control successful: %s %s",
        action,
        value
    );

    httpd_resp_set_type(
        req,
        "application/json"
    );

    return httpd_resp_sendstr(
        req,
        "{\"success\":true}"
    );
}


/* =========================================================
 * Start HTTP server
 * ========================================================= */

esp_err_t NodeServer_Start(void)
{
    if (server != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    httpd_config_t config =
        HTTPD_DEFAULT_CONFIG();

    config.server_port = NODE_HTTP_PORT;

    config.stack_size = 6144;

    config.max_uri_handlers = 6;

    config.lru_purge_enable = true;

    config.recv_wait_timeout = 3;

    config.send_wait_timeout = 3;

    esp_err_t result =
        httpd_start(&server, &config);

    if (result != ESP_OK) {

        ESP_LOGE(
            TAG,
            "Failed to start HTTP server: %s",
            esp_err_to_name(result)
        );

        server = NULL;

        return result;
    }

    httpd_uri_t ping_uri = {
        .uri = "/ping",
        .method = HTTP_GET,
        .handler = handle_ping,
        .user_ctx = NULL
    };

    httpd_uri_t status_uri = {
        .uri = "/status",
        .method = HTTP_GET,
        .handler = handle_status,
        .user_ctx = NULL
    };

    httpd_uri_t control_uri = {
        .uri = "/control",
        .method = HTTP_POST,
        .handler = handle_control,
        .user_ctx = NULL
    };

    result = httpd_register_uri_handler(
        server,
        &ping_uri
    );

    if (result == ESP_OK) {

        result = httpd_register_uri_handler(
            server,
            &status_uri
        );
    }

    if (result == ESP_OK) {

        result = httpd_register_uri_handler(
            server,
            &control_uri
        );
    }

    if (result != ESP_OK) {

        ESP_LOGE(
            TAG,
            "Failed to register HTTP endpoints: %s",
            esp_err_to_name(result)
        );

        httpd_stop(server);

        server = NULL;

        return result;
    }

    ESP_LOGI(
        TAG,
        "HTTP server started on port %d",
        NODE_HTTP_PORT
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

    ESP_LOGI(TAG, "GET  /ping");

    ESP_LOGI(TAG, "GET  /status");

    ESP_LOGI(TAG, "POST /control");

    return ESP_OK;
}
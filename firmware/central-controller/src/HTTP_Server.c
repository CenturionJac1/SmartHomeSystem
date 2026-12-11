
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#include "esp_http_server.h"
#include "esp_log.h"

#include "HTTP_Server.h"
#include "Device_Manager.h"

static const char *TAG = "HTTP_Server";

static httpd_handle_t server = NULL;

// Website embedded by CMake
extern const unsigned char index_html_start[]
    asm("_binary_index_html_start");

extern const unsigned char index_html_end[]
    asm("_binary_index_html_end");


// ==================================================
// JSON helpers
// ==================================================

static const char *json_bool(bool value)
{
    return value ? "true" : "false";
}


static esp_err_t send_json(
    httpd_req_t *req,
    const char *status,
    const char *body
)
{
    httpd_resp_set_status(req, status);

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


static esp_err_t send_error(
    httpd_req_t *req,
    const char *status,
    const char *message
)
{
    char body[256];

    snprintf(
        body,
        sizeof(body),
        "{\"success\":false,\"error\":\"%s\"}",
        message
    );

    return send_json(req, status, body);
}


static esp_err_t send_command_result(
    httpd_req_t *req,
    esp_err_t result
)
{
    if (result == ESP_OK) {
        return send_json(
            req,
            "200 OK",
            "{\"success\":true}"
        );
    }

    if (result == ESP_ERR_INVALID_ARG) {
        return send_error(
            req,
            "400 Bad Request",
            "Invalid command or value"
        );
    }

    if (result == ESP_ERR_INVALID_STATE) {
        return send_error(
            req,
            "409 Conflict",
            "Device unavailable or busy"
        );
    }

    ESP_LOGW(
        TAG,
        "Command failed: %s",
        esp_err_to_name(result)
    );

    return send_error(
        req,
        "500 Internal Server Error",
        "Device command failed"
    );
}


// ==================================================
// GET /
// ==================================================

static esp_err_t handle_index(httpd_req_t *req)
{
    httpd_resp_set_type(
        req,
        "text/html; charset=utf-8"
    );

    httpd_resp_set_hdr(
        req,
        "Cache-Control",
        "no-cache"
    );

    size_t length =
        (size_t)(index_html_end - index_html_start);

    if (length > 0 &&
        index_html_start[length - 1] == '\0') {
        length--;
    }

    return httpd_resp_send(
        req,
        (const char *)index_html_start,
        length
    );
}


// ==================================================
// GET /ping
// ==================================================

static esp_err_t handle_ping(httpd_req_t *req)
{
    return send_json(
        req,
        "200 OK",
        "{\"online\":true,\"controller\":\"ESP32-S3\"}"
    );
}


// ==================================================
// GET /status
// ==================================================

static esp_err_t handle_status(httpd_req_t *req)
{
    LightStatus light =
        DeviceManager_GetLightStatus();

    OutletStatus outlet =
        DeviceManager_GetOutletStatus();

    HumidifierStatus humidifier1 =
        DeviceManager_GetHumidifierStatus(HUMIDIFIER_1);

    HumidifierStatus humidifier2 =
        DeviceManager_GetHumidifierStatus(HUMIDIFIER_2);

    SoilStatus soil =
        DeviceManager_GetSoilStatus();

    char soil_raw[24];
    char soil_percent[24];

    if (soil.valid) {
        snprintf(
            soil_raw,
            sizeof(soil_raw),
            "%d",
            soil.raw
        );
    } else {
        strcpy(soil_raw, "null");
    }

    if (soil.valid && soil.calibrated) {
        snprintf(
            soil_percent,
            sizeof(soil_percent),
            "%.1f",
            (double)soil.percent
        );
    } else {
        strcpy(soil_percent, "null");
    }

    const char *mist_state1 = "null";
    const char *mist_state2 = "null";

    if (humidifier1.mist_state_known) {
        mist_state1 = json_bool(humidifier1.mist_on);
    }

    if (humidifier2.mist_state_known) {
        mist_state2 = json_bool(humidifier2.mist_on);
    }

    char voltage[24] = "null";
    char current[24] = "null";
    char watts[24] = "null";
    char energy_kwh[24] = "null";
    char frequency[24] = "null";
    char power_factor[24] = "null";

    if (outlet.power.valid) {
        snprintf(voltage, sizeof(voltage),
                "%.1f", (double)outlet.power.voltage);

        snprintf(current, sizeof(current),
                "%.3f", (double)outlet.power.current);

        snprintf(watts, sizeof(watts),
                "%.1f", (double)outlet.power.watts);

        snprintf(energy_kwh, sizeof(energy_kwh),
                "%.3f", (double)outlet.power.energy_kwh);

        snprintf(frequency, sizeof(frequency),
                "%.1f", (double)outlet.power.frequency);

        snprintf(power_factor, sizeof(power_factor),
                "%.2f", (double)outlet.power.power_factor);
    }

    char body[1024];

    int length = snprintf(
        body,
        sizeof(body),

        "{"
          "\"light\":{"
            "\"available\":%s,"
            "\"state\":%d,"
            "\"motion\":%s,"
            "\"sensor_error\":%s"
          "},"

          "\"outlet\":{"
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
            "\"alarm\":%s"
          "},"

          "\"humidifier\":{"
            "\"available\":%s,"
            "\"busy\":%s,"
            "\"mist_state_known\":%s,"
            "\"mist_on\":%s"
          "},"

          "\"humidifier2\":{"
            "\"available\":%s,"
            "\"busy\":%s,"
            "\"mist_state_known\":%s,"
            "\"mist_on\":%s"
          "},"

          "\"soil\":{"
            "\"valid\":%s,"
            "\"raw\":%s,"
            "\"calibrated\":%s,"
            "\"percent\":%s"
          "}"
        "}",

        json_bool(light.available),
        (int)light.state,
        json_bool(light.motion),
        json_bool(light.sensor_error),

        json_bool(outlet.available),
        json_bool(outlet.on),
        (unsigned long)outlet.remaining_seconds,
        json_bool(outlet.power.valid),
        voltage,
        current,
        watts,
        energy_kwh,
        frequency,
        power_factor,
        outlet.power.valid
            ? json_bool(outlet.power.alarm)
            : "null",

        json_bool(humidifier1.available),
        json_bool(humidifier1.busy),
        json_bool(humidifier1.mist_state_known),
        mist_state1,

        json_bool(humidifier2.available),
        json_bool(humidifier2.busy),
        json_bool(humidifier2.mist_state_known),
        mist_state2,

        json_bool(soil.valid),
        soil_raw,
        json_bool(soil.calibrated),
        soil_percent
    );

    if (length < 0 ||
        length >= (int)sizeof(body)) {

        return send_error(
            req,
            "500 Internal Server Error",
            "Status response too large"
        );
    }

    return send_json(
        req,
        "200 OK",
        body
    );
}



// ==================================================
// Light command
// ==================================================

static esp_err_t control_light(
    const char *action,
    const char *value
)
{
    if (strcmp(action, "mode") != 0) {
        return ESP_ERR_INVALID_ARG;
    }

    if (strcmp(value, "auto") == 0) {
        return DeviceManager_SetLightMode(
            LIGHT_MODE_AUTO
        );
    }

    if (strcmp(value, "on") == 0) {
        return DeviceManager_SetLightMode(
            LIGHT_MODE_ON
        );
    }

    if (strcmp(value, "off") == 0) {
        return DeviceManager_SetLightMode(
            LIGHT_MODE_OFF
        );
    }

    return ESP_ERR_INVALID_ARG;
}


// ==================================================
// Outlet command
// ==================================================

static esp_err_t control_outlet(
    const char *action,
    const char *value
)
{
    if (strcmp(action, "power") == 0) {

        if (strcmp(value, "on") == 0) {
            return DeviceManager_SetOutlet(true);
        }

        if (strcmp(value, "off") == 0) {
            return DeviceManager_SetOutlet(false);
        }

        return ESP_ERR_INVALID_ARG;
    }

    if (strcmp(action, "timer") == 0) {

        if (value[0] == '\0') {
            return ESP_ERR_INVALID_ARG;
        }

        for (const char *p = value; *p; ++p) {
            if (*p < '0' || *p > '9') {
                return ESP_ERR_INVALID_ARG;
            }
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

            return ESP_ERR_INVALID_ARG;
        }

        return DeviceManager_SetOutletTimer(
            (uint32_t)seconds
        );
    }

    if (strcmp(action, "cancel_timer") == 0) {
        return DeviceManager_CancelOutletTimer();
    }

    return ESP_ERR_INVALID_ARG;
}


// ==================================================
// Humidifier command
// ==================================================

static esp_err_t control_humidifier(
    uint8_t id,
    const char *action,
    const char *value
)
{
    if (id >= HUMIDIFIER_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }

    if (strcmp(action, "toggle_mist") == 0) {
        return DeviceManager_ToggleHumidifier(id);
    }

    if (strcmp(action, "water") == 0 &&
        value != NULL &&
        (strcmp(value, "on") == 0 ||
         strcmp(value, "off") == 0)) {

        return DeviceManager_SetHumidifier(
            id,
            strcmp(value, "on") == 0
        );
    }

    return ESP_ERR_INVALID_ARG;
}


// ==================================================
// POST /control
// ==================================================

static esp_err_t handle_control(httpd_req_t *req)
{
    char body[256];

    if (req->content_len == 0 ||
        req->content_len >= sizeof(body)) {

        return send_error(
            req,
            "400 Bad Request",
            "Invalid request length"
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
            return send_error(
                req,
                "408 Request Timeout",
                "Request timed out"
            );
        }

        if (result <= 0) {
            return ESP_FAIL;
        }

        received += (size_t)result;
    }

    body[received] = '\0';

    char device[32] = {0};
    char action[32] = {0};
    char value[32] = {0};
    char cmd[16] = {0};

    esp_err_t device_result =
        httpd_query_key_value(
            body,
            "device",
            device,
            sizeof(device)
        );

    // Compatibility with the existing V5 light API:
    // POST /control
    // cmd=on / cmd=off / cmd=auto
    if (device_result == ESP_ERR_NOT_FOUND) {

        if (httpd_query_key_value(
                body,
                "cmd",
                cmd,
                sizeof(cmd)
            ) == ESP_OK) {

            return send_command_result(
                req,
                control_light("mode", cmd)
            );
        }
    }

    if (device_result != ESP_OK) {
        return send_error(
            req,
            "400 Bad Request",
            "Missing or invalid device"
        );
    }

    if (httpd_query_key_value(
            body,
            "action",
            action,
            sizeof(action)
        ) != ESP_OK) {

        return send_error(
            req,
            "400 Bad Request",
            "Missing or invalid action"
        );
    }

    esp_err_t value_result =
        httpd_query_key_value(
            body,
            "value",
            value,
            sizeof(value)
        );

    if (value_result != ESP_OK &&
        value_result != ESP_ERR_NOT_FOUND) {

        return send_error(
            req,
            "400 Bad Request",
            "Invalid value"
        );
    }

    esp_err_t result;

    if (strcmp(device, "light_01") == 0) {

        result = control_light(
            action,
            value
        );

    } else if (strcmp(device, "outlet_01") == 0) {

        result = control_outlet(
            action,
            value
        );

        } else if (
        strcmp(device, "humidifier_01") == 0
    ) {

        result = control_humidifier(
            HUMIDIFIER_1,
            action,
            value
        );

    } else if (
        strcmp(device, "humidifier_02") == 0
    ) {

        result = control_humidifier(
            HUMIDIFIER_2,
            action,
            value
        );

    } else {

        return send_error(
            req,
            "400 Bad Request",
            "Unknown or read-only device"
        );
    }

    return send_command_result(req, result);
}


// ==================================================
// HTTP routes
// ==================================================

static const httpd_uri_t routes[] = {
    {
        .uri = "/",
        .method = HTTP_GET,
        .handler = handle_index,
    },
    {
        .uri = "/ping",
        .method = HTTP_GET,
        .handler = handle_ping,
    },
    {
        .uri = "/status",
        .method = HTTP_GET,
        .handler = handle_status,
    },
    {
        .uri = "/control",
        .method = HTTP_POST,
        .handler = handle_control,
    },
};


// ==================================================
// Start / Stop HTTP server
// ==================================================

esp_err_t HTTPServer_Start(void)
{
    if (server != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    httpd_config_t config =
        HTTPD_DEFAULT_CONFIG();

    config.server_port = 80;
    config.stack_size = 8192;
    config.max_uri_handlers = 8;
    config.lru_purge_enable = true;

    esp_err_t result =
        httpd_start(&server, &config);

    if (result != ESP_OK) {
        server = NULL;
        return result;
    }

    size_t route_count =
        sizeof(routes) / sizeof(routes[0]);

    for (size_t i = 0; i < route_count; ++i) {

        result = httpd_register_uri_handler(
            server,
            &routes[i]
        );

        if (result != ESP_OK) {

            httpd_stop(server);
            server = NULL;

            return result;
        }
    }

    ESP_LOGI(TAG, "HTTP server started on port 80");

    ESP_LOGI(TAG, "GET  /");
    ESP_LOGI(TAG, "GET  /ping");
    ESP_LOGI(TAG, "GET  /status");
    ESP_LOGI(TAG, "POST /control");

    return ESP_OK;
}


esp_err_t HTTPServer_Stop(void)
{
    if (server == NULL) {
        return ESP_OK;
    }

    esp_err_t result = httpd_stop(server);

    if (result == ESP_OK) {
        server = NULL;
    }

    return result;
}

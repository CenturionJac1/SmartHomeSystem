#include "Web_Server.h"
#include "FSM.h"
#include "Relay_Control.h"
#include "Timer.h"
#include "Sensor_Read.h"

#include "cJSON.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static const char *TAG = "web_server";
static FSM *fsm_ptr = NULL;

extern const unsigned char dashboard_start[]
    asm("_binary_dashboard_html_start");

extern const unsigned char dashboard_end[]
    asm("_binary_dashboard_html_end");

static esp_err_t send_json(
    httpd_req_t *req,
    const char *status,
    const char *body
) {
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, body, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t dashboard_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    // EMBED_TXTFILES adds a terminating null byte.
    size_t length = dashboard_end - dashboard_start - 1;
    return httpd_resp_send(req, (const char *)dashboard_start, length);
}

static esp_err_t status_handler(httpd_req_t *req)
{
    if (fsm_ptr == NULL) {
        return send_json(req, "503 Service Unavailable",
                         "{\"error\":\"Light not initialized\"}");
    }

    // These are the dashboard's state codes, independent of the C enum values.
    int state_code;

    switch (fsm_ptr->currentState) {
        case STATE_OFF:
            state_code = 0;
            break;
        case STATE_ON:
            state_code = 1;
            break;
        case STATE_ON_MANUAL:
            state_code = 2;
            break;
        case STATE_OFF_MANUAL:
            state_code = 3;
            break;
        case STATE_ERROR:
        default:
            state_code = 4;
            break;
    }

    char response[192];
    snprintf(
        response,
        sizeof(response),
        "{\"devices\":{\"light_01\":{\"online\":true,\"state\":%d,"
        "\"motion\":%s,\"sensorError\":%s}}}",
        state_code,
        Sensor_IsMotionDetected() ? "true" : "false",
        Sensor_Error() ? "true" : "false"
    );

    return send_json(req, "200 OK", response);
}

typedef enum {
    LIGHT_COMMAND_INVALID,
    LIGHT_COMMAND_ON,
    LIGHT_COMMAND_OFF,
    LIGHT_COMMAND_AUTO
} LightCommand;

static LightCommand parse_mode(const char *mode)
{
    if (strcmp(mode, "on") == 0) {
        return LIGHT_COMMAND_ON;
    }
    if (strcmp(mode, "off") == 0) {
        return LIGHT_COMMAND_OFF;
    }
    if (strcmp(mode, "auto") == 0) {
        return LIGHT_COMMAND_AUTO;
    }
    return LIGHT_COMMAND_INVALID;
}

static LightCommand parse_command(const char *body)
{
    if (strncmp(body, "cmd=", 4) == 0) {
        return parse_mode(body + 4);
    }

    cJSON *json = cJSON_ParseWithOpts(body, NULL, true);
    if (!cJSON_IsObject(json)) {
        cJSON_Delete(json);
        return LIGHT_COMMAND_INVALID;
    }

    const cJSON *device = cJSON_GetObjectItemCaseSensitive(json, "device");
    const cJSON *action = cJSON_GetObjectItemCaseSensitive(json, "action");
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(json, "value");

    LightCommand command = LIGHT_COMMAND_INVALID;

    if (cJSON_IsString(device) && strcmp(device->valuestring, "light_01") == 0 &&
        cJSON_IsString(action) && strcmp(action->valuestring, "mode") == 0 &&
        cJSON_IsString(value)) {
        command = parse_mode(value->valuestring);
    }

    cJSON_Delete(json);
    return command;
}

static esp_err_t control_handler(httpd_req_t *req)
{
    char body[128];
    size_t received = 0;

    if (req->content_len == 0 || req->content_len >= sizeof(body)) {
        send_json(req, "400 Bad Request",
                  "{\"error\":\"Invalid request length\"}");
        return ESP_FAIL;
    }

    while (received < req->content_len) {
        int bytes = httpd_req_recv(
            req, body + received, req->content_len - received
        );

        if (bytes == HTTPD_SOCK_ERR_TIMEOUT) {
            send_json(req, "408 Request Timeout",
                      "{\"error\":\"Request timed out\"}");
            return ESP_FAIL;
        }

        if (bytes <= 0) {
            return ESP_FAIL;
        }

        received += (size_t)bytes;
    }

    if (memchr(body, '\0', received) != NULL) {
        return send_json(req, "400 Bad Request",
                         "{\"error\":\"Invalid command body\"}");
    }
    body[received] = '\0';

    if (fsm_ptr == NULL) {
        return send_json(req, "503 Service Unavailable",
                         "{\"error\":\"Light not initialized\"}");
    }

    switch (parse_command(body)) {
        case LIGHT_COMMAND_ON:
            fsm_ptr->currentState = STATE_ON_MANUAL;
            Timer_Stop();
            Turn_On();
            break;

        case LIGHT_COMMAND_OFF:
            fsm_ptr->currentState = STATE_OFF_MANUAL;
            Timer_Stop();
            Turn_Off();
            break;

        case LIGHT_COMMAND_AUTO:
            fsm_ptr->currentState = STATE_OFF_MANUAL;
            Timer_Stop();
            Turn_Off();
            fsm_ptr->currentState = STATE_OFF;
            break;

        default:
            return send_json(req, "400 Bad Request",
                             "{\"error\":\"Unsupported light command\"}");
    }

    ESP_LOGI(TAG, "Light mode command accepted");
    return send_json(req, "200 OK", "{\"success\":true}");
}

static const httpd_uri_t dashboard_uri = {
    .uri = "/",
    .method = HTTP_GET,
    .handler = dashboard_handler
};

static const httpd_uri_t status_uri = {
    .uri = "/status",
    .method = HTTP_GET,
    .handler = status_handler
};

static const httpd_uri_t control_uri = {
    .uri = "/control",
    .method = HTTP_POST,
    .handler = control_handler
};

httpd_handle_t start_webserver(void)
{
    if (fsm_ptr == NULL) {
        ESP_LOGE(TAG, "Initialize FSM reference before starting server");
        return NULL;
    }

    httpd_handle_t server = NULL;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;

    esp_err_t ret = httpd_start(&server, &config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "HTTP server start failed: %s", esp_err_to_name(ret));
        return NULL;
    }

    ret = httpd_register_uri_handler(server, &dashboard_uri);
    if (ret == ESP_OK) {
        ret = httpd_register_uri_handler(server, &status_uri);
    }
    if (ret == ESP_OK) {
        ret = httpd_register_uri_handler(server, &control_uri);
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "HTTP route registration failed: %s", esp_err_to_name(ret));
        httpd_stop(server);
        return NULL;
    }

    ESP_LOGI(TAG, "Dashboard started on port %u",
             (unsigned)config.server_port);
    return server;
}

esp_err_t stop_webserver(httpd_handle_t server)
{
    return httpd_stop(server);
}

void connect_handler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data
) {
    httpd_handle_t *server = arg;
    if (*server == NULL) {
        *server = start_webserver();
    }
}

void disconnect_handler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data
) {
    httpd_handle_t *server = arg;
    if (*server != NULL && stop_webserver(*server) == ESP_OK) {
        *server = NULL;
    }
}

void WebServer_Init(FSM *fsm)
{
    fsm_ptr = fsm;
}